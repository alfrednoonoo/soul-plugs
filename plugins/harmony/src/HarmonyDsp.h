#pragma once

#include <fancy/dsp/RealFft.h>
#include <fancy/dsp/Smoother.h>
#include <fancy/dsp/Svf.h>

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

// Fancy Harmony's signal path (docs/harmony.md), a streaming transcription of
// docs/research/harmony-model.py: the same constants and order of operations.
//
//   input -> mono sum -> decimated (Quality Normal) -> NSDF detector every 2 ms hop
//         -> voicing, octave guard, median of three -> per-hop pitch, centre, each voice's offset
//         -> pitch marks on the mono sum, one per period
//         -> per voice: pitch-synchronous overlap-add from the delayed input, Breaths in the gaps,
//            Level, Lag (+ Humanize timing), Pan -> Low cut, High cut -> Wet
//   Dry: the delayed input, or with Snap lead to scale a fourth shifter on it -> Dry
//   -> Output, with Listen to voices and the host's bypass.
//
// Everything runs on an analysis clock n (input samples since the last reset). The output at
// input sample n is the output for analysis time n - latency, so each stage may look ahead by
// up to the latency: two periods of the range's lowest note plus one hop.
class HarmonyDsp
{
public:
    enum Mode { scaleMode, midiMode, fixedMode };
    enum Range { lowRange, midRange, highRange };
    enum Voice { soprano, alto, tenor };

    static constexpr int numVoices = 3;
    static constexpr int numScales = 8;

    static constexpr double hopMs = 2.0;
    static constexpr double maxHz = 1000.0;
    static constexpr double searchMargin = 1.05;
    static constexpr double levelGateDb = -50.0;
    static constexpr double octaveGuardSemitones = 9.0;
    static constexpr int octaveGuardFrames = 3;
    static constexpr double centreMs = 200.0;
    static constexpr double hysteresisSemitones = 0.20;
    static constexpr double crossfadeMs = 10.0;
    static constexpr double snapMs = 50.0;
    static constexpr double midiFadeMs = 20.0;
    static constexpr double parameterSlideMs = 20.0;
    static constexpr double vibratoFadeInMs = 250.0;
    static constexpr double humanizeTimingMs = 10.0, humanizeCents = 12.0, humanizeHz = 0.7;
    static constexpr double vibratoCents = 50.0;
    static constexpr double maxLagMs = 50.0;

    static double rangeFloorHz (int range) noexcept;

    // The latency in samples for a rate and range: two periods of the lowest note, plus one hop.
    static int latencyFor (double sampleRate, int range) noexcept;
    static int hopFor (double sampleRate) noexcept;
    static int decimationFor (double sampleRate, bool highQuality) noexcept;

    // Scales as semitones from the key; the pentatonic ones have five notes.
    static const std::vector<int>& scaleSteps (int scale);

    struct Targets
    {
        int mode = scaleMode;
        int key = 0;                    // 0 = C
        int scale = 0;                  // Major
        std::array<bool, numVoices> on { true, true, true };
        std::array<int, numVoices> steps { 2, -2, -5 };
        std::array<int, numVoices> semis { 4, -3, -8 };
        std::array<int, numVoices> octaves { 0, 0, 0 };
        std::array<double, numVoices> levels { 0.5011872336272722, 0.5011872336272722, 0.3981071705534972 };
        std::array<double, numVoices> pans { 0.4, -0.4, 0.0 };   // -1 to 1
        double formant = 0.0;           // semitones
        double humanize = 0.3;          // 0 to 1
        double glideMs = 40.0;
        double vibrato = 0.0;           // 0 to 1
        double sensitivity = 50.0;      // %
        double breaths = 0.6;           // 0 to 1
        bool lowCutOn = true, highCutOn = true;
        double lowCutHz = 120.0, highCutHz = 12000.0;
        bool keepFormants = true, snapLead = false;
        int range = midRange;
        bool stereoInput = false;
        int midiChannel = 0;            // 0 = any
        bool highQuality = false;
        double lagMs = 15.0, vibRateHz = 5.5;
        double wetGain = 0.7079457843841379, dryGain = 1.0, outputGain = 1.0;
        bool listen = false, bypass = false;

        // Phase 6 (P6-CORE-1): the instance's DSP revision, from the processor. 0 is the v1.7.4
        // engine; P6-HARMONY-4 was taken out of revision 1 (user, 6 December 2026, the A/B's blind
        // preference). Revision 1 (Phase 6 round 2, docs/phase6-design/harmony.md) holds Humanize's
        // timing through each voiced run (P6-HARMONY-S1).
        int dspRevision = 0;

        // Phase 6 round 2: each voice's formant on top of Formant (P6-HARMONY-8, semitones, -6 to 6,
        // soprano, alto, tenor), and how much of the singer's vibrato the voices copy
        // (P6-HARMONY-S3, 0 to 1). 0 and 1 are the voices as they were, to the bit.
        std::array<double, numVoices> voiceFormants { 0.0, 0.0, 0.0 };
        double followVibrato = 1.0;
    };

    static constexpr int latestDspRevision = 1;

    // P6-HARMONY-S3: the reference the voices are pulled towards, a two-pole low-pass of the sung
    // pitch, snapped on each new note; the sung note's hysteresis in MIDI and Fixed modes.
    static constexpr double followHz = 2.0, followHysteresis = 0.6;
    static constexpr int followSnapHops = 4;

    HarmonyDsp();

    // Allocates for the worst case at this rate: Low range, Quality High, Stereo.
    void prepare (double sampleRate);
    void reset();

    void setTargets (const Targets& targets) noexcept { current = targets; }

    // Any block size, mono or stereo. MIDI note events apply at their sample positions.
    void process (float* const* channels, int numChannels, int numSamples, const juce::MidiBuffer& midi) noexcept;

    // The latency in use; it changes a moment after Lead voice range does.
    int getLatency() const noexcept { return latency; }

    // Phase 6 round 2: a voice's lag now (Lag and Humanize's timing), in samples, for tests.
    double getLagSamples (int voice) const noexcept { return lags[(size_t) voice].getCurrent(); }

    // The display: one point per hop, from the audio thread, lock-free.
    struct DisplayPoint
    {
        float sung = 0.0f;              // semitones (MIDI scale), valid when voiced
        bool voiced = false;
        std::array<float, numVoices> voices {};
        std::array<bool, numVoices> active {};
    };

    int popDisplay (DisplayPoint* destination, int maxPoints) noexcept;

    // The notes held now, as the voices take them (MIDI mode's caption), -1 for none.
    std::array<int, numVoices> getHeldAssignment() const noexcept;

    // For tests: the detector's per-hop output so far.
    struct Frame
    {
        double pitch = 0.0;             // semitones after the octave guard and median
        bool voiced = false;
        double rawPitch = 0.0, clarity = 0.0;
        bool rawVoiced = false;
        double centre = 0.0;
        std::array<double, numVoices> offsets {};   // each voice's shift in semitones
        std::array<bool, numVoices> active {};
        double snapOffset = 0.0;
    };

    long long getFramesDone() const noexcept { return framesDone; }

    // For the CPU measurement: the detector's input stage alone on a mono signal, the decimation
    // filter with or without the NSDF frames, nothing after them. Call after prepare().
    void runDetectorOnly (const float* mono, int numSamples, bool withFrames) noexcept;
    const Frame& frameAt (long long hop) const noexcept { return frames[(size_t) (hop & frameMask)]; }
    int getHop() const noexcept { return hop; }

    // Scale mode's note choice, shared by every voice (the model's ScaleChooser).
    struct ScaleChooser
    {
        void setScale (int key, int scale);
        int note (double centre);       // the index of the sung note in notes
        void reset() noexcept { index = -1; }

        std::array<double, 128> notes {};
        int count = 0;
        int index = -1;

    private:
        int nearest (double centre) const noexcept;
    };

    // Held notes to (tenor, alto, soprano), lowest first, from the three highest; -1 for none.
    static std::array<int, 3> assignNotes (const int* held, int count) noexcept;

private:
    static constexpr int frameCapacity = 1024;
    static constexpr long long frameMask = frameCapacity - 1;
    static constexpr int markCapacity = 2048;
    static constexpr int runCapacity = 128;
    static constexpr int numShifters = numVoices + 1;   // the voices, then Snap lead
    static constexpr int snapShifter = numVoices;

    struct Run
    {
        long long start = 0, end = -1;  // end: the first unvoiced sample, -1 while still voiced
        long long firstMark = 0;        // index into marks
        int count = 0;
        bool started = false, finished = false, hasCandidate = false;
        double sign = 1.0;
        long long candidate = 0, lastMark = 0;

        // Search windows, worked out once their pitch is known rather than every sample while
        // their input arrives: the first period's end, and the next mark's window from lastMark.
        bool startKnown = false, windowKnown = false;
        long long startEnd = 0, windowLow = 0, windowHigh = 0;
    };

    // The next grain's placement, kept until anything it depends on changes (the run, phi, the
    // run's marks or end, the frames, Formant or Keep formants), so it isn't redone every sample.
    struct GrainPlan
    {
        bool valid = false;
        long long run = 0, framesDone = 0;
        double phi = 0.0, formant = 0.0;
        int count = 0;
        bool finished = false, keepFormants = true;

        double ts = 0.0, half = 0.0, ratio = 1.0, timeFactor = 1.0, analysisMark = 0.0, spacing = 0.0;
        long long first = 0, lastSample = 0;
        bool extrapolated = false, provisional = false;
    };

    struct Shifter
    {
        long long run = 0;              // index into runs
        double phi = 0.0;               // synthesis position in the run's input cycles
        GrainPlan plan;
        std::array<std::vector<float>, 2> output;   // overlap-add accumulators, by analysis time
    };

    // Configuration that changes only at a reset (range, quality, stereo).
    void configure() noexcept;
    void clearState() noexcept;

    // Analysis.
    void writeInput (float left, float right) noexcept;
    void decimate() noexcept;
    void computeFrames() noexcept;
    void computeFrame (long long h) noexcept;
    void finishHop (long long h) noexcept;
    void scanVoicing() noexcept;
    void advanceMarks() noexcept;
    void placeGrains (int shifter, long long outputTime) noexcept;

    // Per-sample views of the per-hop track.
    bool frameKnown (long long h) const noexcept { return h >= 0 && h < framesDone; }
    bool voicedAt (long long sample) const noexcept;
    bool voicedKnownAt (long long sample) const noexcept;
    double pitchAt (long long sample) const noexcept;
    bool pitchKnownAt (long long sample) const noexcept;
    double periodAt (long long sample) const noexcept;
    double offsetAt (int shifter, double sample) const noexcept;
    double inputAt (int channel, double position) const noexcept;

    // P6-HARMONY-2: inputAt for a position known to lie from 0 up to the newest sample (both its
    // neighbours in range), so neither read needs its range check.
    double inputAtInRange (int channel, double position) const noexcept;
    float inputSample (int channel, long long index) const noexcept;
    double markAt (long long index) const noexcept { return marks[(size_t) (index & (markCapacity - 1))]; }

    void handleMidi (const juce::MidiMessage& message) noexcept;
    double humanizeDrift (int voice, int which, double seconds) const noexcept;

    double rate = 48000.0;
    Targets current;
    bool prepared = false;

    // The configuration in use, and its sizes.
    int activeRange = midRange;
    bool activeHighQuality = false, activeStereo = false;
    int hop = 96, latency = 1296, decimation = 2, window = 600, halfWindow = 300;
    double decimatedRate = 24000.0, tauMin = 22.9, tauMax = 315.0, hopMsActual = 2.0;
    int centreHops = 100;
    int fftOrder = 10, lagCount = 318;   // lags 0 to lagCount - 1 are all the peak search reads
    double maxGrainHalf = 4800.0;

    // Analysis clock.
    long long n = 0;                    // the next input sample's index
    long long nextHopAt = 0;            // the next multiple of hop, so n isn't divided by hop every sample
    long long decimatedCount = 0;
    long long framesDone = 0;
    long long scanPos = 0;

public:
    // P6-HARMONY-2 (H1): roundHalfEven (sample / hop) for a sample (0 or more) that mostly steps
    // by one, kept as a quotient and remainder so most samples need no division. The same integer
    // as the double expression for samples under 2^52.
    struct NearestHop
    {
        long long sample = -2, quotient = 0, remainder = 0;
        int hop = 0;

        long long at (long long s, int hopSize) noexcept
        {
            if (hopSize != hop || (s != sample && s != sample + 1))
            {
                hop = hopSize;
                quotient = s / hopSize;
                remainder = s % hopSize;
            }
            else if (s == sample + 1 && ++remainder == hopSize)
            {
                remainder = 0;
                ++quotient;
            }

            sample = s;
            const auto twice = 2 * remainder;

            if (twice != hopSize)
                return twice > hopSize ? quotient + 1 : quotient;

            return quotient % 2 == 0 ? quotient : quotient + 1;
        }
    };

private:
    NearestHop scanHop, outputHop;
    bool scanInRun = false;

    int ringSize = 1, ringMask = 0;
    std::array<std::vector<float>, 3> input;   // left, right, mono sum
    std::vector<float> decimated;
    int decimatedMask = 0;
    std::vector<float> antiAlias;           // symmetric, 32 d + 1 taps
    std::vector<float> filterScratch;       // the taps' input where it starts before 0 or wraps the ring

    std::vector<fancy::dsp::RealFft> ffts;     // by order
    std::vector<float> fftReal, fftLags;    // fftReal's tail past the window stays zero
    std::vector<juce::dsp::Complex<float>> fftBins;
    std::vector<double> segment, nsdfValues, prefix;

    std::array<Frame, frameCapacity> frames {};

    // Voicing, octave guard and median (the model's detect()).
    bool voicingState = false;
    bool hasLast = false;
    double lastPitch = 0.0;
    std::array<double, octaveGuardFrames> pending {};
    int pendingCount = 0;
    std::array<double, 3> history {};
    int historyCount = 0;
    double previousOut = 0.0;

    // The centre: a running mean over the voiced run's last centreHops hops.
    std::array<double, frameCapacity> centrePitches {};
    long long centreStart = -1;
    double centreTotal = 0.0;

    ScaleChooser chooser;
    int chooserKey = -1, chooserScale = -1;

    // Each voice's note choice, per hop.
    std::array<double, numVoices> glided {}, lastRaw {};
    std::array<bool, numVoices> glideStarted {};
    std::array<long long, numVoices> noteStartHop {};
    std::array<double, numVoices> vibratoPhase {};
    double snapState = 0.0;
    bool snapStarted = false;
    int slideHopsLeft = 0;
    Targets lastSettings;

    // MIDI: held notes, and the voices' assignment at each hop.
    std::array<bool, 128> held {};
    std::array<std::array<int, 3>, frameCapacity> hopNotes {};
    std::array<int, 3> heldNow { -1, -1, -1 };
    std::atomic<int> heldTenor { -1 }, heldAlto { -1 }, heldSoprano { -1 };

    // Pitch marks and voiced runs.
    std::vector<double> marks;
    long long markCount = 0;
    std::array<Run, runCapacity> runs {};
    long long runCount = 0, markRun = 0;

    std::array<Shifter, numShifters> shifters;

    // Per-sample output stage.
    double envelope = 0.0, envelopeStep = 0.0;
    std::array<double, numVoices> activeEnvelope {};
    double activeStep = 0.0;
    fancy::dsp::Smoother wet, dry, output, bypass, listen, formant, snapBlend;
    std::array<fancy::dsp::Smoother, numVoices> voiceFormants;   // Phase 6 round 2 (P6-HARMONY-8)
    fancy::dsp::Smoother lowCutFreq, highCutFreq, lowCutBlend, highCutBlend;
    std::array<bool, numShifters> silent {};
    std::array<fancy::dsp::Smoother, numVoices> levels, pans, lags;
    std::array<double, numVoices> panAt { 2.0, 2.0, 2.0 }, panLeft {}, panRight {};   // cos and sin, kept until Pan moves
    std::array<std::array<std::vector<float>, 2>, numVoices> lagLines;
    int lagSize = 1, lagMask = 0, lagWrite = 0;

    std::array<fancy::dsp::Svf, 2> lowCuts, highCuts;
    fancy::dsp::SvfCoefficients lowCutCoefficients, highCutCoefficients;
    double lastLowCut = -1.0, lastHighCut = -1.0;

    // Phase 6 round 2. S1: whether the output is voiced and each voice active (the last sample's),
    // and each voice's timing drift held through its run. S3: Follow vibrato's glide, the
    // reference's two one-poles, and the note it was last snapped on.
    bool outputVoiced = false;
    std::array<bool, numVoices> outputActive {}, timingHeld {};
    std::array<double, numVoices> heldTiming {};
    double followNow = 1.0, followA = 0.0, followB = 0.0;
    int followNote = 0, followIndex = 0, followSnapLeft = 0;
    bool followStarted = false;

    // A change of range, quality or input fades out, resets and fades back in.
    bool reconfiguring = false;
    double switchLevel = 1.0;

    // Display.
    static constexpr int displayCapacity = 2048;
    std::vector<DisplayPoint> display = std::vector<DisplayPoint> ((size_t) displayCapacity);
    std::atomic<int> displayWrite { 0 }, displayRead { 0 };
};
