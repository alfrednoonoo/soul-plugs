#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

namespace fancy::dsp
{

// Stereo lookahead brickwall limiter with a fixed ceiling of 1.0. See docs/comp.md, and
// docs/limit.md for the settings Fancy Limit adds. With default Settings it is Fancy Comp's and
// Fancy MultiComp's limiter, sample for sample.
class TruePeakLimiter
{
public:
    // How the gain moves down over the lookahead window.
    enum class Shape
    {
        box,      // one moving average over the window (Comp, MultiComp)
        smooth,   // three cascaded averages, each a third of the window (Limit: Clean, Dense)
        punchy    // two cascaded averages over the last 60 % of the window (Limit: Punchy)
    };

    struct Settings
    {
        // Attack window in samples. 0 means Comp's: max (8, 2 ms).
        int window = 0;

        // The longest window prepare() allows for. It fixes the latency, so a shorter window
        // delays the gain instead of the audio. 0 means the same as the window.
        int maxWindow = 0;

        // The shortest window. Comp keeps 8 samples; Limit allows 1.
        int minWindow = 8;

        double releaseMs = 50.0;

        // A second, slower release with a 30 ms hold, used as the reduction becomes sustained.
        bool autoRelease = false;
        double slowReleaseMs = 400.0;

        // Fancy Limit's release curve (docs/limit.md, Phase 4 Wave 1): the gain recovers at a
        // constant rate in dB, one neper per release time, as Comp's Linear does. Off is the
        // exponential release every limiter had before.
        bool linearRelease = false;

        // 1 is fully linked; 0 is two independent channels.
        double link = 1.0;

        Shape shape = Shape::box;

        // Off: sample peaks only.
        bool truePeak = true;

        // Also checks the sample the interpolator centres on. Comp's v1.2.0 limiter doesn't, and
        // leaves a sharp sample peak to its final clamp; Limit does, so the gain catches it.
        bool alignedSamplePeak = false;

        // The true-peak interpolator: taps (16 or 32) and phases between samples (3 is 4x, 7 is
        // 8x). Comp's is 16 and 3. Fixed by prepare(): it sets the latency.
        int interpolatorTaps = 16;
        int interpolatorPhases = 3;

        // Phase 6 (P6-LIMIT-1, Limit's revision 1): a new window or shape keeps the reduction
        // still pending. The gain-delay line is always written, and for maxWindow samples after
        // the change the gain stays at or under the smallest gain still pending (every gain
        // computed in the last maxWindow + 1 samples, and the releasing gains, which are at or
        // under every peak still in the hold). Off is v1.7.4's, where a pending peak could reach
        // the final clamp (docs/research/phase6/limit-model.py).
        bool holdPendingOnReshape = false;

        // Phase 6 round 2 (docs/phase6-design/limit.md, Limit only). LIMIT-S3: the short minimum
        // spans the window plus holdMs, so the gain holds that long before any release; the
        // latency doesn't change. maxHoldMs is the longest prepare() allows for. 0 is as before.
        double holdMs = 0.0, maxHoldMs = 0.0;

        // LIMIT-S1: Auto release's weight is judged only while the reduction is there and not
        // falling, and kept through the release, with no floor. LIMIT-S2: the weight comes from the
        // input's crest factor (peak envelope over its 300 ms RMS): 6 dB or less is sustained,
        // 14 dB or more a transient. Off is the weight as before.
        bool latchedWeight = false;
        bool crestWeight = false;
    };

    // LIMIT-S2's crest factor to weight: (14 - crest) / 8, clamped.
    static constexpr double crestSustainedDb = 6.0, crestTransientDb = 14.0;

    void prepare (double sampleRate)
    {
        prepare (sampleRate, Settings {});
    }

    // Allocates for settings.maxWindow. Not for the audio thread.
    void prepare (double sampleRate, const Settings& settings)
    {
        rate = sampleRate;
        current = settings;

        historySize = settings.interpolatorTaps >= maxTaps ? maxTaps : 16;
        interpolatorDelay = historySize / 2;
        phases = std::clamp (settings.interpolatorPhases, 1, maxPhases);

        window = resolveWindow (settings);
        maxWindow = std::max (window, settings.maxWindow);
        lookahead = maxWindow + interpolatorDelay;
        releaseCoefficient = 1.0 - std::exp (-1.0 / (settings.releaseMs / 1000.0 * sampleRate));
        slowReleaseCoefficient = 1.0 - std::exp (-1.0 / (settings.slowReleaseMs / 1000.0 * sampleRate));
        linearStep = std::exp (1.0 / std::max (1.0, settings.releaseMs / 1000.0 * sampleRate));
        slowLinearStep = std::exp (1.0 / std::max (1.0, settings.slowReleaseMs / 1000.0 * sampleRate));
        sustainCoefficients[0] = 1.0 - std::exp (-1.0 / (0.3 * sampleRate));
        sustainCoefficients[1] = 1.0 - std::exp (-1.0 / (0.02 * sampleRate));
        longHold = std::max (maxWindow, (int) std::lround (0.03 * sampleRate));
        maxHold = holdSamplesFor (std::max (settings.holdMs, settings.maxHoldMs));
        hold = std::min (holdSamplesFor (settings.holdMs), maxHold);

        for (auto& line : delayLines)
            line.assign ((size_t) lookahead + 1, 0.0);

        for (auto& line : gainDelays)
            line.assign ((size_t) maxWindow + 1, 1.0);

        for (auto& pipeline : pipelines)
        {
            pipeline.shortMinimum.allocate (maxWindow + maxHold + 2);
            pipeline.longMinimum.allocate (longHold + 2);

            for (auto& stage : pipeline.stages)
                stage.allocate (maxWindow);
        }

        buildInterpolator();
        reset();
    }

    void reset()
    {
        for (auto& line : delayLines)
            std::fill (line.begin(), line.end(), 0.0);

        for (auto& line : gainDelays)
            std::fill (line.begin(), line.end(), 1.0);

        for (auto& channel : history)
            channel.fill (0.0);

        // The cleared history is silence: quiet.
        quietRun.fill (maxTaps);

        for (auto& pipeline : pipelines)
        {
            pipeline.shortMinimum.clear();
            pipeline.longMinimum.clear();
            pipeline.releasing = pipeline.slow = 1.0;
            pipeline.sustained = pipeline.recent = 0.0;
            pipeline.weight = 0.0;
            pipeline.meanSquare = 1.0e-12;
            pipeline.peakEnvelope = 1.0e-6;
        }

        requiredHistory.fill (1.0);

        configureStages (1.0);

        delayPosition = 0;
        gainDelayPosition = 0;
        historyPosition = 0;
        sampleIndex = 0;
        lastGain = { 1.0, 1.0 };
        holdValue = 1.0;
        holdThrough = -1;
    }

    // Changes the settings without allocating. The window is limited to the prepared maximum.
    // A new window or shape restarts the smoothing at the current gain.
    void setSettings (const Settings& settings) noexcept
    {
        const auto newWindow = std::min (resolveWindow (settings), maxWindow);
        const auto reshape = newWindow != window || settings.shape != current.shape;

        if (settings.releaseMs != current.releaseMs)
        {
            releaseCoefficient = 1.0 - std::exp (-1.0 / (settings.releaseMs / 1000.0 * rate));
            linearStep = std::exp (1.0 / std::max (1.0, settings.releaseMs / 1000.0 * rate));
        }

        if (settings.slowReleaseMs != current.slowReleaseMs)
        {
            slowReleaseCoefficient = 1.0 - std::exp (-1.0 / (settings.slowReleaseMs / 1000.0 * rate));
            slowLinearStep = std::exp (1.0 / std::max (1.0, settings.slowReleaseMs / 1000.0 * rate));
        }

        if (settings.holdMs != current.holdMs)
            hold = std::min (holdSamplesFor (settings.holdMs), maxHold);

        const auto wasLinked = current.link >= 1.0;

        // P6-LIMIT-1: what is still pending, found before the change. The line is written every
        // sample in this mode, so it holds the last maxWindow + 1 computed gains.
        if (reshape && settings.holdPendingOnReshape)
        {
            auto pending = std::min (pipelines[0].releasing, wasLinked ? 1.0 : pipelines[1].releasing);

            for (const auto& line : gainDelays)
                for (const auto value : line)
                    pending = std::min (pending, value);

            holdValue = sampleIndex <= holdThrough ? std::min (holdValue, pending) : pending;
            holdThrough = sampleIndex + maxWindow;
        }

        current = settings;
        window = newWindow;

        // Switching between one linked pipeline and two starts both from the linked state.
        if (wasLinked != (settings.link >= 1.0))
            pipelines[1] = pipelines[0];

        if (reshape)
            configureStages (std::min (lastGain[0], lastGain[1]));
    }

    const Settings& getSettings() const noexcept { return current; }

    int getLatencySamples() const noexcept { return lookahead; }

    // The gain applied to the last sample, per channel, before the final clamp.
    double getLastGain (int channel) const noexcept { return lastGain[(size_t) channel]; }

    // Replaces left and right with the limited, delayed signal. While amount is 0 the
    // signal is only delayed. delayed, if given, receives the delayed input before the gain.
    // Phase 6 round 2 (LIMIT-10): a required gain of 0 to 1 given from outside replaces the one
    // from the peaks, for both channels, timed as the peaks are; below 0, the peaks'.
    void process (double& left, double& right, double amount, double* delayed = nullptr, double externalRequired = -1.0) noexcept
    {
        auto peakLeft = peakOf (0, left);
        auto peakRight = peakOf (1, right);

        if (externalRequired >= 0.0)
        {
            // Written where the samples are, and read where the peak's sample is (with True peak
            // off, the one the interpolator centres on), so it meets the sample it belongs to.
            requiredHistory[(size_t) historyPosition] = requiredHistory[(size_t) (historyPosition + historySize)] = externalRequired;
            const auto required = requiredHistory[(size_t) (historyPosition + historySize - (current.truePeak ? 0 : interpolatorDelay))];
            peakLeft = peakRight = required < 1.0 ? 1.0 / std::max (required, 1.0e-9) : 1.0;
        }

        // LIMIT-S2: the input's peak envelope and mean square, linked as the gain is.
        if (current.crestWeight)
        {
            const auto follow = [this] (Pipeline& pipeline, double x)
            {
                const auto c = sustainCoefficients[0];   // 300 ms
                pipeline.peakEnvelope = std::max (x, pipeline.peakEnvelope + c * (x - pipeline.peakEnvelope));
                pipeline.meanSquare += c * (x * x - pipeline.meanSquare);
            };

            if (current.link >= 1.0)
            {
                follow (pipelines[0], std::max (std::abs (left), std::abs (right)));
            }
            else
            {
                follow (pipelines[0], std::abs (left));
                follow (pipelines[1], std::abs (right));
            }
        }

        // Phase 6 (P6-CORE-5): every ring buffer wraps on a compare, not an integer %.
        if (++historyPosition == historySize)
            historyPosition = 0;

        std::array<double, 2> gains;

        if (current.link >= 1.0)
        {
            const auto peak = std::max (peakLeft, peakRight);
            const auto required = peak > 1.0 ? 1.0 / peak : 1.0;
            const auto releasing = pipelines[0].step (required, *this);
            gains[0] = gains[1] = pipelines[0].smooth (releasing, current.shape);
        }
        else
        {
            const auto releasingLeft = pipelines[0].step (peakLeft > 1.0 ? 1.0 / peakLeft : 1.0, *this);
            const auto releasingRight = pipelines[1].step (peakRight > 1.0 ? 1.0 / peakRight : 1.0, *this);
            const auto linked = std::min (releasingLeft, releasingRight);

            // In dB: each channel moves the given fraction of the way to the linked gain. The
            // result never rises above the channel's own gain, so its peaks stay held.
            // pow (1, link) is exactly 1, so a channel already at the linked gain skips it (a gain
            // of 0 still takes the old path, whose 0 / 0 gives NaN).
            const auto blend = [this, linked] (double own)
            {
                return current.link <= 0.0 || (linked == own && own > 0.0) ? own : own * std::pow (linked / own, current.link);
            };

            gains[0] = pipelines[0].smooth (blend (releasingLeft), current.shape);
            gains[1] = pipelines[1].smooth (blend (releasingRight), current.shape);
        }

        ++sampleIndex;

        // A window shorter than the maximum: the audio keeps the maximum's delay, so the gain
        // waits for the difference. P6-LIMIT-1 writes the line at a wait of 0 too (it then reads
        // back the gain just written).
        if (const auto wait = maxWindow - window; wait > 0 || current.holdPendingOnReshape)
        {
            const auto size = maxWindow + 1;

            auto read = gainDelayPosition + size - wait;

            if (read >= size)
                read -= size;

            for (size_t ch = 0; ch < 2; ++ch)
            {
                gainDelays[ch][(size_t) gainDelayPosition] = gains[ch];
                gains[ch] = gainDelays[ch][(size_t) read];
            }

            if (++gainDelayPosition >= size)
                gainDelayPosition = 0;
        }

        // P6-LIMIT-1: after a reshape, until every pending sample is out.
        if (sampleIndex - 1 <= holdThrough && current.holdPendingOnReshape)
            for (auto& gain : gains)
                gain = std::min (gain, holdValue);

        lastGain = gains;

        auto next = delayPosition + 1;

        if (next > lookahead)
            next = 0;

        const auto delayedLeft = applyDelay (0, left, next);
        const auto delayedRight = applyDelay (1, right, next);

        if (delayed != nullptr)
        {
            delayed[0] = delayedLeft;
            delayed[1] = delayedRight;
        }

        left = delayedLeft * (1.0 + (gains[0] - 1.0) * amount);
        right = delayedRight * (1.0 + (gains[1] - 1.0) * amount);

        if (amount > 0.0)
        {
            left = std::clamp (left, -1.0, 1.0);
            right = std::clamp (right, -1.0, 1.0);
        }

        delayPosition = next;
    }

private:
    static constexpr int maxTaps = 32, maxPhases = 7;

    int historySize = 16, interpolatorDelay = 8, phases = 3;

    // Minimum of the last length + 1 values, using a monotonic queue.
    struct SlidingMinimum
    {
        void allocate (int capacityToUse)
        {
            capacity = capacityToUse;
            values.assign ((size_t) capacity, 1.0);
            indices.assign ((size_t) capacity, 0);
            clear();
        }

        void clear() noexcept { head = tail = 0; }

        double push (double value, long long index, int length) noexcept
        {
            while (head != tail)
            {
                const auto last = (tail == 0 ? capacity : tail) - 1;

                if (values[(size_t) last] < value)
                    break;

                tail = last;
            }

            values[(size_t) tail] = value;
            indices[(size_t) tail] = index;

            if (++tail == capacity)
                tail = 0;

            // A window that shrank can leave more than one stale entry.
            while (index - indices[(size_t) head] > length)
                if (++head == capacity)
                    head = 0;

            return values[(size_t) head];
        }

        std::vector<double> values;
        std::vector<long long> indices;
        int capacity = 2, head = 0, tail = 0;
    };

    // A moving average, written as Comp's original one so the box shape is bit-identical.
    struct MovingAverage
    {
        void allocate (int maximum) { line.assign ((size_t) std::max (1, maximum), 1.0); }

        void start (int newLength, double value) noexcept
        {
            if (line.empty())
                return;

            length = std::max (1, std::min (newLength, (int) line.size()));
            std::fill (line.begin(), line.begin() + length, value);
            sum = value * (double) length;
            position = 0;
        }

        double push (double value) noexcept
        {
            sum += value - line[(size_t) position];
            line[(size_t) position] = value;

            if (++position >= length)
                position = 0;
            return sum / (double) length;
        }

        std::vector<double> line;
        double sum = 1.0;
        int length = 1, position = 0;
    };

    struct Pipeline
    {
        // Required gain in, released gain out: still at or below every required gain within the window.
        double step (double required, TruePeakLimiter& owner) noexcept
        {
            const auto held = shortMinimum.push (required, owner.sampleIndex, owner.window + owner.hold);

            if (owner.current.linearRelease)
                releasing = std::min ({ held, releasing * owner.linearStep, 1.0 });
            else
                releasing = std::min (held, releasing + owner.releaseCoefficient * (1.0 - releasing));

            if (! owner.current.autoRelease)
                return releasing;

            // A long hold and a slow release, weighted by how sustained the reduction is: its
            // 300 ms average against its 20 ms average.
            const auto longHeld = longMinimum.push (required, owner.sampleIndex, owner.longHold);
            if (owner.current.linearRelease)
                slow = std::min ({ longHeld, slow * owner.slowLinearStep, 1.0 });
            else
                slow = std::min (longHeld, slow + owner.slowReleaseCoefficient * (1.0 - slow));

            const auto depth = 1.0 - held;
            sustained += (depth - sustained) * owner.sustainCoefficients[0];
            recent += (depth - recent) * owner.sustainCoefficients[1];

            // Phase 6 round 2 (LIMIT-S1, S2): judged while the reduction is there and not falling,
            // and kept through the release.
            if (owner.current.latchedWeight || owner.current.crestWeight)
            {
                if (depth > 0.0 && depth >= recent)
                {
                    if (owner.current.crestWeight)
                    {
                        const auto crestDb = 20.0 * std::log10 (peakEnvelope / std::sqrt (std::max (meanSquare, 1.0e-30)));
                        weight = std::clamp ((crestTransientDb - crestDb) / (crestTransientDb - crestSustainedDb), 0.0, 1.0);
                    }
                    else
                    {
                        weight = std::clamp (sustained / recent, 0.0, 1.0);
                    }
                }

                return releasing + (slow - releasing) * weight;
            }

            const auto ratio = recent > 1.0e-9 ? std::clamp (sustained / recent, 0.0, 1.0) : 0.0;
            return releasing + (slow - releasing) * ratio;
        }

        double smooth (double value, Shape shape) noexcept
        {
            switch (shape)
            {
                case Shape::box:    return stages[0].push (value);
                case Shape::punchy: return stages[1].push (stages[0].push (value));
                case Shape::smooth: break;
            }

            return stages[2].push (stages[1].push (stages[0].push (value)));
        }

        SlidingMinimum shortMinimum, longMinimum;
        std::array<MovingAverage, 3> stages;
        double releasing = 1.0, slow = 1.0, sustained = 0.0, recent = 0.0;
        double weight = 0.0, meanSquare = 1.0e-12, peakEnvelope = 1.0e-6;   // Phase 6 round 2
    };

    int holdSamplesFor (double ms) const noexcept { return ms > 0.0 ? (int) std::lround (ms * 0.001 * rate) : 0; }

    int resolveWindow (const Settings& settings) const noexcept
    {
        const auto requested = settings.window > 0 ? settings.window : (int) std::lround (0.002 * rate);
        return std::max (settings.minWindow, requested);
    }

    void configureStages (double value) noexcept
    {
        for (auto& pipeline : pipelines)
        {
            switch (current.shape)
            {
                case Shape::box:
                    pipeline.stages[0].start (window, value);
                    break;

                case Shape::punchy:
                {
                    // The two stages' support is a + b - 1 samples, the last 60 % of the window.
                    const auto span = std::max (2, (int) std::lround (0.6 * window) + 1);
                    pipeline.stages[0].start (span / 2, value);
                    pipeline.stages[1].start (span - span / 2, value);
                    break;
                }

                case Shape::smooth:
                {
                    // Support a + b + c - 2 samples: at most the window, so the hold covers it.
                    const auto span = window + 2;
                    pipeline.stages[0].start (span / 3, value);
                    pipeline.stages[1].start (span / 3, value);
                    pipeline.stages[2].start (span - 2 * (span / 3), value);
                    break;
                }
            }
        }
    }

    void buildInterpolator()
    {
        for (int phase = 0; phase < phases; ++phase)
        {
            const auto fraction = (double) (phase + 1) / (double) (phases + 1);

            for (int tap = 0; tap < historySize; ++tap)
            {
                const auto x = (double) tap - (double) (historySize / 2 - 1) - fraction;
                const auto sinc = std::sin (std::numbers::pi * x) / (std::numbers::pi * x);
                const auto window2 = 0.5 + 0.5 * std::cos (std::numbers::pi * x / (double) (historySize / 2));

                taps[(size_t) phase][(size_t) tap] = sinc * window2;
            }
        }

        // The same taps tap-major, each tap's phases side by side and padded with zeros, so one
        // pass over the window computes every phase (P6-CORE-5).
        for (auto& row : tapsByTap)
            row.fill (0.0);

        for (int phase = 0; phase < phases; ++phase)
            for (int tap = 0; tap < historySize; ++tap)
                tapsByTap[(size_t) tap][(size_t) phase] = taps[(size_t) phase][(size_t) tap];

        largestGain = 1.0;

        for (int phase = 0; phase < phases; ++phase)
        {
            auto sum = 0.0;

            for (int tap = 0; tap < historySize; ++tap)
                sum += std::abs (taps[(size_t) phase][(size_t) tap]);

            largestGain = std::max (largestGain, sum);
        }
    }

    double peakOf (int channel, double in) noexcept
    {
        // Each sample is stored twice, historySize apart, so a window reads in one straight run,
        // and the sample the interpolator centres on is at historyPosition + historySize -
        // interpolatorDelay with no wrap.
        auto& samples = history[(size_t) channel];
        samples[(size_t) historyPosition] = samples[(size_t) (historyPosition + historySize)] = in;

        // How many of the latest samples, this one included, are quiet: under 1 - 1e-9 once
        // multiplied by the interpolator's largest gain. Rounded multiplication by a positive
        // number keeps order, so a run as long as the window is the old scan's test passing.
        // Counted with True peak off too, so switching it on needs no scan.
        auto& quiet = quietRun[(size_t) channel];
        quiet = std::abs (in) * largestGain <= 1.0 - 1.0e-9 ? std::min (quiet + 1, maxTaps) : 0;

        const auto centred = std::abs (samples[(size_t) (historyPosition + historySize - interpolatorDelay)]);

        // True peak off: the sample the interpolator would centre on, so the timing matches.
        if (! current.truePeak)
            return centred;

        auto peak = std::abs (in);

        if (current.alignedSamplePeak)
            peak = std::max (peak, centred);

        // No point between these samples can reach 1 if the loudest of them, times the
        // interpolator's largest gain, doesn't. Then the required gain is 1 either way, so
        // skipping the interpolation changes nothing.
        if (quiet >= historySize)
            return peak;

        const auto* window = samples.data() + historyPosition + 1;

        switch (phases)
        {
            case 1:  return interpolate<1> (window, peak);
            case 2:  return interpolate<2> (window, peak);
            case 3:
            case 4:  return interpolate<4> (window, peak);
            default: return interpolate<8> (window, peak);
        }
    }

    // Every phase in one pass over the window, each its own sum with its taps in the same order
    // as before, so each sum is the same to the bit; the padding phases are never read.
    template <int padded>
    double interpolate (const double* window, double peak) const noexcept
    {
        double sums[padded] {};

        for (int tap = 0; tap < historySize; ++tap)
        {
            const auto* row = tapsByTap[(size_t) tap].data();
            const auto sample = window[tap];

            for (int p = 0; p < padded; ++p)
                sums[p] += row[p] * sample;
        }

        for (int p = 0; p < phases; ++p)
            peak = std::max (peak, std::abs (sums[p]));

        return peak;
    }

    double applyDelay (int channel, double in, int next) noexcept
    {
        auto& line = delayLines[(size_t) channel];
        line[(size_t) delayPosition] = in;
        return line[(size_t) next];
    }

    Settings current;
    double rate = 48000.0;
    int window = 96, maxWindow = 96, lookahead = 104, longHold = 1440;
    int hold = 0, maxHold = 0;   // Phase 6 round 2 (LIMIT-S3), in samples
    double releaseCoefficient = 0.001, slowReleaseCoefficient = 0.0001;
    double linearStep = 1.0, slowLinearStep = 1.0;
    std::array<double, 2> sustainCoefficients { 0.0001, 0.001 };

    std::array<std::vector<double>, 2> delayLines, gainDelays;
    std::array<std::array<double, 2 * maxTaps>, 2> history {};
    double largestGain = 2.0;
    std::array<std::array<double, maxTaps>, maxPhases> taps {};
    std::array<std::array<double, maxPhases + 1>, maxTaps> tapsByTap {};
    std::array<int, 2> quietRun { maxTaps, maxTaps };
    std::array<double, 2 * maxTaps> requiredHistory {};   // LIMIT-10, as history
    std::array<Pipeline, 2> pipelines;
    std::array<double, 2> lastGain { 1.0, 1.0 };

    // P6-LIMIT-1: the gain's ceiling after a reshape, through this sample index.
    double holdValue = 1.0;
    long long holdThrough = -1;

    int delayPosition = 0, gainDelayPosition = 0, historyPosition = 0;
    long long sampleIndex = 0;
};

} // namespace fancy::dsp
