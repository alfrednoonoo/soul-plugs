#pragma once

#include <fancy/dsp/RealFft.h>
#include <fancy/dsp/SpectralMath.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <climits>
#include <cmath>
#include <cstring>
#include <vector>

namespace fancy::dsp
{

// A uniformly partitioned overlap-save convolver with a frequency-domain delay line (Phase 6 step 4,
// P6-CORE-3, docs/phase6-design/core.md section 2.3): what LinearCrossover and EQ's LinearPhase
// each carried a copy of, written once, on RealFft's split transforms.
//
// It has some inputs and some kernels; each output is the sum of up to maxPairs (input, kernel)
// pairs. setRouting() sets the pairs every slot starts with; a design can change them for its own
// slot (setSlotRouting), so a crossfade can go between two routings (EQ's same, L/R, M/S and
// matrix). The latency is one partition, which can be any of `sizes` halvings of the largest,
// chosen with setPartitionSize() without allocating (EQ's FIR lengths).
//
// A kernel is cut into partitions of `partition` samples; its empty partitions (all zero) are
// never multiplied, so a short kernel centred in a long one costs only the partitions it covers
// (MULTICOMP-S2).
//
// Kernels: four slots, handed over through an atomic index. beginDesign() claims a free slot,
// setKernel() fills it (the 1 / N inverse scale folded in), publish() offers it; the audio thread
// takes it at the next partition boundary and crossfades from the old kernels over one partition.
// Design on one thread at a time (a worker, or the audio thread in an offline render).
//
// Distributed sums (MULTICOMP-7). At a boundary, partition 0's product needs the newest input, but
// partitions 1 and up only need inputs already in the delay line, so they're worked out during the
// callbacks before the boundary, ceil (left / callbacks left) products per callback, and whatever
// is left is finished at the boundary. Each output's products are summed in one fixed order
// (pair by pair, oldest partition first, then partition 0 pair by pair), so the result has the
// same bits however the work falls across callbacks or block sizes.
//
// An input or output given as nullptr to process() doesn't run: its state stays as it was. An
// output must only run when its inputs do. No allocation, lock or system call after prepare().
class UniformConvolver
{
public:
    static constexpr int numSlots = 4;
    static constexpr int maxPairs = 2;

    struct Pair
    {
        int input = 0, kernel = 0;
    };

    static constexpr int maxSizes = 6;   // EQ's six FIR lengths (Phase 6 round 2, EQ-6)

    // Message thread. partitionSize: the largest partition, a power of two, at least 4, and
    // sizes - 1 halvings of it (at least 4 each). partitions: the most a kernel has.
    void prepare (int partitionSize, int inputs, int kernels, int partitions, int outputs, int sizes = 1)
    {
        maxPartition = partitionSize;
        stride = maxPartition + 1;
        numSizes = std::clamp (sizes, 1, maxSizes);
        numInputs = inputs;
        numKernels = kernels;
        depth = partitions;
        numOutputs = outputs;

        auto order = 0;

        while ((1 << order) < 2 * maxPartition)
            ++order;

        for (int i = 0; i < numSizes; ++i)
        {
            audioFfts[(size_t) i].prepare (order - i);
            designFfts[(size_t) i].prepare (order - i);
        }

        const auto kernelValues = (size_t) (numKernels * depth * stride);

        for (auto& slot : slots)
        {
            slot.re.assign (kernelValues, 0.0f);
            slot.im.assign (kernelValues, 0.0f);
            slot.first.assign ((size_t) numKernels, -1);
            slot.last.assign ((size_t) numKernels, -1);
            slot.routes.assign ((size_t) numOutputs, {});
            slot.tag = 0;
            slot.partition = maxPartition;
        }

        defaultRoutes.assign ((size_t) numOutputs, {});

        for (auto& busy : slotBusy)
            busy.store (false);

        readySlot.store (-1);

        inputState.resize ((size_t) numInputs);

        for (auto& in : inputState)
        {
            in.window.assign ((size_t) (2 * maxPartition), 0.0f);
            in.re.assign ((size_t) (depth * stride), 0.0f);
            in.im.assign ((size_t) (depth * stride), 0.0f);
        }

        outputState.resize ((size_t) numOutputs);

        for (auto& out : outputState)
        {
            out.accRe.assign ((size_t) stride, 0.0f);
            out.accIm.assign ((size_t) stride, 0.0f);
            out.buffer.assign ((size_t) maxPartition, 0.0f);
            out.done = 0;
        }

        designTime.assign ((size_t) (2 * maxPartition), 0.0f);
        time.assign ((size_t) (2 * maxPartition), 0.0f);
        fadeTime.assign ((size_t) (2 * maxPartition), 0.0f);
        fullRe.assign ((size_t) stride, 0.0f);
        fullIm.assign ((size_t) stride, 0.0f);

        front = -1;
        fadingFrom = -1;
        setSize (maxPartition);
        reset (0);
    }

    // Message thread, after prepare: the pairs output `output` sums (at most maxPairs) in every
    // slot a design claims from now on.
    void setRouting (int output, const Pair* pairs, int count) noexcept
    {
        auto& route = defaultRoutes[(size_t) output];
        route.count = std::min (count, maxPairs);

        for (int j = 0; j < route.count; ++j)
            route.pairs[(size_t) j] = pairs[j];
    }

    // Design thread: the pairs output `output` sums in this claimed slot only.
    void setSlotRouting (int slotIndex, int output, const Pair* pairs, int count) noexcept
    {
        auto& route = slots[(size_t) slotIndex].routes[(size_t) output];
        route.count = std::min (count, maxPairs);

        for (int j = 0; j < route.count; ++j)
            route.pairs[(size_t) j] = pairs[j];
    }

    // Audio thread, no allocation: a new partition size (one prepare() allowed), then reset (tag).
    // Only slots designed for this size are taken.
    void setPartitionSize (int size, int expectedTag) noexcept
    {
        setSize (size);
        reset (expectedTag);
    }

    // Audio thread. Clears the inputs, outputs and delay line, lets go of the kernels in use, and
    // from now on takes only slots published with this tag. A slot already offered stays offered.
    void reset (int expectedTag) noexcept
    {
        tag = expectedTag;

        for (auto& in : inputState)
        {
            std::fill (in.window.begin(), in.window.end(), 0.0f);
            std::fill (in.re.begin(), in.re.end(), 0.0f);
            std::fill (in.im.begin(), in.im.end(), 0.0f);
        }

        for (auto& out : outputState)
        {
            std::fill (out.accRe.begin(), out.accRe.end(), 0.0f);
            std::fill (out.accIm.begin(), out.accIm.end(), 0.0f);
            std::fill (out.buffer.begin(), out.buffer.end(), 0.0f);
            out.done = 0;
        }

        if (front >= 0)
            slotBusy[(size_t) front].store (false, std::memory_order_release);

        if (fadingFrom >= 0)
            slotBusy[(size_t) fadingFrom].store (false, std::memory_order_release);

        front = -1;
        fadingFrom = -1;
        head = 0;
        position = 0;
    }

    // Audio thread: silence in, out and in the delay line; the kernels in use stay (as
    // eq::LinearPhase::clear).
    void clear() noexcept
    {
        for (auto& in : inputState)
        {
            std::fill (in.window.begin(), in.window.end(), 0.0f);
            std::fill (in.re.begin(), in.re.end(), 0.0f);
            std::fill (in.im.begin(), in.im.end(), 0.0f);
        }

        for (auto& out : outputState)
        {
            std::fill (out.accRe.begin(), out.accRe.end(), 0.0f);
            std::fill (out.accIm.begin(), out.accIm.end(), 0.0f);
            std::fill (out.buffer.begin(), out.buffer.end(), 0.0f);
            out.done = 0;
        }

        head = 0;
        position = 0;
    }

    // Design thread: a free slot for this partition size (0: the largest), with the default
    // routing, or -1 when all four are in use.
    int beginDesign (int size = 0) noexcept
    {
        for (int i = 0; i < numSlots; ++i)
        {
            auto expected = false;

            if (slotBusy[(size_t) i].compare_exchange_strong (expected, true, std::memory_order_acq_rel))
            {
                auto& slot = slots[(size_t) i];
                slot.partition = size > 0 ? size : maxPartition;
                std::copy (defaultRoutes.begin(), defaultRoutes.end(), slot.routes.begin());
                return i;
            }
        }

        return -1;
    }

    // Design thread: kernel `kernel` of a claimed slot, from `length` samples (at most
    // partitions * the slot's partition size; the rest is zero).
    void setKernel (int slotIndex, int kernel, const double* impulse, int length) noexcept
    {
        auto& slot = slots[(size_t) slotIndex];
        const auto size = slot.partition;
        const auto slotBins = size + 1;
        auto& fft = designFfts[(size_t) sizeIndex (size)];
        auto first = -1, last = -1;
        const auto gain = 1.0f / (float) (2 * size);

        for (int p = 0; p < depth; ++p)
        {
            auto* re = slot.re.data() + (size_t) ((kernel * depth + p) * stride);
            auto* im = slot.im.data() + (size_t) ((kernel * depth + p) * stride);
            auto any = false;

            std::fill (designTime.begin(), designTime.end(), 0.0f);

            for (int n = 0; n < size; ++n)
            {
                const auto index = p * size + n;

                if (index < length)
                {
                    designTime[(size_t) n] = (float) impulse[index];
                    any = any || designTime[(size_t) n] != 0.0f;
                }
            }

            if (! any)
            {
                std::fill_n (re, slotBins, 0.0f);
                std::fill_n (im, slotBins, 0.0f);
                continue;
            }

            fft.forwardSplit (designTime.data(), re, im);
            spectral::scale (re, gain, slotBins);
            spectral::scale (im, gain, slotBins);

            if (first < 0)
                first = p;

            last = p;
        }

        slot.first[(size_t) kernel] = first;
        slot.last[(size_t) kernel] = last;
    }

    // Design thread: offers a filled slot. A slot offered earlier and not yet taken is let go.
    void publish (int slotIndex, int slotTag) noexcept
    {
        slots[(size_t) slotIndex].tag = slotTag;
        const auto replaced = readySlot.exchange (slotIndex, std::memory_order_acq_rel);

        if (replaced >= 0)
            slotBusy[(size_t) replaced].store (false, std::memory_order_release);
    }

    // Whether the outputs about to be read come from kernels (false before the first hand-over).
    bool hasKernels() const noexcept { return front >= 0; }
    int getLatencySamples() const noexcept { return partition; }
    int getPartitionSize() const noexcept { return partition; }
    int samplesToBoundary() const noexcept { return partition - position; }

    // The work at a boundary's callback is products for the outputs given; the callbacks before
    // it do what they can of the next boundary's.
    void process (const float* const* inputs, float* const* outputs, int numSamples) noexcept
    {
        auto boundaryHere = false;

        for (int done = 0; done < numSamples;)
        {
            const auto n = std::min (numSamples - done, partition - position);

            for (int i = 0; i < numInputs; ++i)
                if (inputs[i] != nullptr)
                    std::memcpy (inputState[(size_t) i].window.data() + partition + position, inputs[i] + done, sizeof (float) * (size_t) n);

            for (int o = 0; o < numOutputs; ++o)
                if (outputs[o] != nullptr)
                    std::memcpy (outputs[o] + done, outputState[(size_t) o].buffer.data() + position, sizeof (float) * (size_t) n);

            position += n;
            done += n;

            if (position == partition)
            {
                position = 0;
                boundary (inputs, outputs);
                boundaryHere = true;
            }
        }

        if (! boundaryHere && front >= 0)
            distribute (outputs, numSamples);
    }

    // The main right channel taking the left's state (P6-MULTICOMP-5), no allocation.
    void copyInput (int from, int to) noexcept
    {
        const auto& a = inputState[(size_t) from];
        auto& b = inputState[(size_t) to];
        std::copy (a.window.begin(), a.window.end(), b.window.begin());
        std::copy (a.re.begin(), a.re.end(), b.re.begin());
        std::copy (a.im.begin(), a.im.end(), b.im.begin());
    }

    void copyOutput (int from, int to) noexcept
    {
        const auto& a = outputState[(size_t) from];
        auto& b = outputState[(size_t) to];
        std::copy (a.accRe.begin(), a.accRe.end(), b.accRe.begin());
        std::copy (a.accIm.begin(), a.accIm.end(), b.accIm.begin());
        std::copy (a.buffer.begin(), a.buffer.end(), b.buffer.begin());
        b.done = a.done;
    }

private:
    struct Route
    {
        std::array<Pair, maxPairs> pairs {};
        int count = 0;
    };

    struct Slot
    {
        std::vector<float> re, im;          // kernel, partition, bin (stride apart)
        std::vector<int> first, last;       // each kernel's non-empty partitions, -1 if none
        std::vector<Route> routes;          // each output's pairs
        int tag = 0, partition = 0;
    };

    struct Input
    {
        std::vector<float> window;          // the last two partitions of input
        std::vector<float> re, im;          // the delay line: depth spectra
    };

    struct Output
    {
        std::vector<float> accRe, accIm;    // the next boundary's sum so far
        int done = 0;                       // its phase-one products done
        std::vector<float> buffer;          // this partition's output
    };

    // Phase one: partitions 1 and up, pair by pair, oldest first. Before the boundary's new input
    // is pushed, partition p's input is age p - 1; after, age p.
    int phaseOneCount (const Slot& slot, int output) const noexcept
    {
        const auto& route = slot.routes[(size_t) output];
        auto count = 0;

        for (int j = 0; j < route.count; ++j)
            count += phaseOnePartitions (slot, route.pairs[(size_t) j].kernel);

        return count;
    }

    static int phaseOnePartitions (const Slot& slot, int kernel) noexcept
    {
        const auto first = slot.first[(size_t) kernel], last = slot.last[(size_t) kernel];
        return first < 0 ? 0 : std::max (0, last - std::max (first, 1) + 1);
    }

    void runPhaseOne (const Slot& slot, int output, float* accRe, float* accIm, int& done,
                      int count, int ageOffset) noexcept
    {
        const auto& route = slot.routes[(size_t) output];

        for (int j = 0, base = 0; j < route.count && count > 0; ++j)
        {
            const auto& pair = route.pairs[(size_t) j];
            const auto n = phaseOnePartitions (slot, pair.kernel);
            const auto last = slot.last[(size_t) pair.kernel];

            while (count > 0 && done < base + n)
            {
                const auto p = last - (done - base);
                multiplyPartition (slot, pair, p, p - ageOffset, accRe, accIm);
                ++done;
                --count;
            }

            base += n;
        }
    }

    // Phase two: partition 0, pair by pair, on the input just pushed.
    void runPhaseTwo (const Slot& slot, int output, float* accRe, float* accIm) noexcept
    {
        const auto& route = slot.routes[(size_t) output];

        for (int j = 0; j < route.count; ++j)
        {
            const auto& pair = route.pairs[(size_t) j];

            if (slot.first[(size_t) pair.kernel] == 0)
                multiplyPartition (slot, pair, 0, 0, accRe, accIm);
        }
    }

    void multiplyPartition (const Slot& slot, const Pair& pair, int p, int age, float* accRe, float* accIm) noexcept
    {
        const auto& in = inputState[(size_t) pair.input];
        const auto line = (size_t) (((head - age) % depth + depth) % depth * stride);
        const auto kernel = (size_t) ((pair.kernel * depth + p) * stride);
        spectral::multiplyAccumulate (in.re.data() + line, in.im.data() + line,
                                      slot.re.data() + kernel, slot.im.data() + kernel, accRe, accIm, bins);
    }

    void distribute (float* const* outputs, int numSamples) noexcept
    {
        const auto& slot = slots[(size_t) front];
        auto left = 0;

        for (int o = 0; o < numOutputs; ++o)
            if (outputs[o] != nullptr)
                left += phaseOneCount (slot, o) - outputState[(size_t) o].done;

        if (left <= 0)
            return;

        const auto callbacksLeft = std::max (1, (partition - position + numSamples - 1) / numSamples);
        auto budget = (left + callbacksLeft - 1) / callbacksLeft;

        for (int o = 0; o < numOutputs && budget > 0; ++o)
        {
            if (outputs[o] == nullptr)
                continue;

            auto& out = outputState[(size_t) o];
            const auto step = std::min (budget, phaseOneCount (slot, o) - out.done);

            if (step > 0)
            {
                runPhaseOne (slot, o, out.accRe.data(), out.accIm.data(), out.done, step, 1);
                budget -= step;
            }
        }
    }

    int takeReadySlot() noexcept
    {
        const auto ready = readySlot.exchange (-1, std::memory_order_acq_rel);

        if (ready < 0)
            return -1;

        if (slots[(size_t) ready].tag != tag || slots[(size_t) ready].partition != partition)
        {
            slotBusy[(size_t) ready].store (false, std::memory_order_release);
            return -1;
        }

        return ready;
    }

    void inverseInto (const float* re, const float* im, float* result) noexcept
    {
        audioFfts[(size_t) currentSize].inverseSplit (re, im, time.data());
        std::memcpy (result, time.data() + partition, sizeof (float) * (size_t) partition);
    }

    void boundary (const float* const* inputs, float* const* outputs) noexcept
    {
        const auto ready = takeReadySlot();
        const auto old = front;

        // The sums worked out for this boundary are the old kernels': finish their phase one
        // while the delay line still ends at the previous partition.
        if (old >= 0)
            for (int o = 0; o < numOutputs; ++o)
                if (outputs[o] != nullptr)
                {
                    auto& out = outputState[(size_t) o];
                    runPhaseOne (slots[(size_t) old], o, out.accRe.data(), out.accIm.data(), out.done, INT_MAX, 1);
                }

        // The new partition into the delay line.
        head = (head + 1) % depth;

        for (int i = 0; i < numInputs; ++i)
        {
            if (inputs[i] == nullptr)
                continue;

            auto& in = inputState[(size_t) i];
            const auto line = (size_t) (head * stride);
            audioFfts[(size_t) currentSize].forwardSplit (in.window.data(), in.re.data() + line, in.im.data() + line);
            std::memcpy (in.window.data(), in.window.data() + partition, sizeof (float) * (size_t) partition);
        }

        if (ready >= 0)
        {
            fadingFrom = old;
            front = ready;
        }

        const auto fading = ready >= 0 && old >= 0;

        for (int o = 0; o < numOutputs; ++o)
        {
            if (outputs[o] == nullptr)
                continue;

            auto& out = outputState[(size_t) o];

            if (old >= 0)
                runPhaseTwo (slots[(size_t) old], o, out.accRe.data(), out.accIm.data());

            if (front < 0)
            {
                std::fill (out.buffer.begin(), out.buffer.end(), 0.0f);
                continue;
            }

            if (ready < 0)
            {
                inverseInto (out.accRe.data(), out.accIm.data(), out.buffer.data());
                continue;
            }

            // New kernels: their whole sum now, in the same order as the distributed one.
            std::fill (fullRe.begin(), fullRe.end(), 0.0f);
            std::fill (fullIm.begin(), fullIm.end(), 0.0f);
            auto done = 0;
            runPhaseOne (slots[(size_t) front], o, fullRe.data(), fullIm.data(), done, INT_MAX, 0);
            runPhaseTwo (slots[(size_t) front], o, fullRe.data(), fullIm.data());
            inverseInto (fullRe.data(), fullIm.data(), out.buffer.data());

            if (fading)
            {
                inverseInto (out.accRe.data(), out.accIm.data(), fadeTime.data());

                for (int i = 0; i < partition; ++i)
                {
                    const auto amount = ((float) i + 0.5f) / (float) partition;
                    const auto previous = fadeTime[(size_t) i];
                    out.buffer[(size_t) i] = previous + amount * (out.buffer[(size_t) i] - previous);
                }
            }
        }

        if (fadingFrom >= 0)
        {
            slotBusy[(size_t) fadingFrom].store (false, std::memory_order_release);
            fadingFrom = -1;
        }

        for (auto& out : outputState)
        {
            std::fill (out.accRe.begin(), out.accRe.end(), 0.0f);
            std::fill (out.accIm.begin(), out.accIm.end(), 0.0f);
            out.done = 0;
        }
    }

    int sizeIndex (int size) const noexcept
    {
        auto index = 0;

        while (index + 1 < numSizes && (maxPartition >> index) > size)
            ++index;

        return index;
    }

    void setSize (int size) noexcept
    {
        currentSize = sizeIndex (size);
        partition = maxPartition >> currentSize;
        bins = partition + 1;
    }

    int maxPartition = 512, stride = 513, numSizes = 1, currentSize = 0;
    int partition = 512, bins = 513;
    int numInputs = 0, numKernels = 0, depth = 1, numOutputs = 0;

    std::array<RealFft, maxSizes> audioFfts, designFfts;
    std::vector<Route> defaultRoutes;

    std::array<Slot, numSlots> slots;
    std::array<std::atomic<bool>, numSlots> slotBusy {};
    std::atomic<int> readySlot { -1 };

    std::vector<Input> inputState;
    std::vector<Output> outputState;
    std::vector<float> designTime, time, fadeTime, fullRe, fullIm;

    int tag = 0, front = -1, fadingFrom = -1, head = 0, position = 0;
};

} // namespace fancy::dsp
