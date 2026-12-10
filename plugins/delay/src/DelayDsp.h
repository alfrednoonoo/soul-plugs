#pragma once

#include <fancy/dsp/DelayTime.h>
#include <fancy/dsp/PitchShifter.h>

#include <fancy/dsp/Smoother.h>
#include <fancy/dsp/Svf.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

// See docs/delay.md.
class DelayDsp
{
public:
    enum Character { clean, tape, bbd };
    enum ModShape { sine, triangle };

    struct TapSpec
    {
        bool used = false, on = true, solo = false;
        bool noteMode = true, pingPong = false, filtersInLoop = true, saturate = false;
        double lengthMs = 375.0;
        delay::NoteLength noteLength;
        double feedback = 0.0;          // 1 is 100 %
        double lowpassHz = 22000.0, highpassHz = 20.0;
        double bits = 24.0, width = 1.0, volumeGain = 1.0, pan = 0.0;

        // Phase 3 Q2.3. The defaults leave the tap as it was, to the bit.
        int character = clean;
        double characterAmount = 0.5;   // 0 to 1
        double modRateHz = 0.8, modDepthCents = 0.0, modRandom = 0.3;
        double diffusion = 0.0;         // 0 to 1

        // Phase 4 Wave 2: the LFO's shape, and how far ahead the right channel's LFO runs.
        // Sine at 90 degrees is the modulation as it was, to the bit.
        int modShape = sine;
        double modStereoDegrees = 90.0; // 0 to 180

        // Phase 4 Wave 3: the repeats played backwards, and shifted in pitch. Off and 0 are the
        // tap as it was, to the bit.
        bool reverse = false;
        double pitchSemitones = 0.0;    // -12 to 12

        // Phase 6 round 2 (P6-DELAY-8): fast tape flutter, 0 to 1. 0 is the tap as it was, to the bit.
        double flutter = 0.0;
    };

    struct Targets
    {
        std::array<TapSpec, delay::maxTaps> taps {};
        double bpm = 120.0;
        double wetGain = 1.0, dryGain = 1.0, outputGain = 1.0;
        bool smoothTime = true, bypass = false;

        // Phase 3 Q2.3: ducking, swing, and the fast tanh (off for states saved before it).
        double duckAmountDb = 0.0, duckThresholdDb = -24.0, duckReleaseMs = 250.0;
        double swing = 0.5;
        bool fastTanh = false;

        // Phase 4 Wave 1 (docs/delay.md): the loops hold and the input stops. Off is the delay as it was.
        bool freeze = false;

        // Phase 4 Wave 3: the host's transport at the start of the block, so a Note-mode reverse
        // tap's windows start on its note grid.
        bool hostPlaying = false;
        double hostPpq = 0.0;

        // Phase 6 (P6-CORE-1): the instance's DSP revision, from the processor. 0 is the v1.7.4
        // engine (projects saved before Phase 6); 1 adds P6-DELAY-1 and P6-DELAY-6; 2 (Phase 6
        // round 2, docs/phase6-design/delay.md) Motion's random part through two one-poles (P6-DELAY-S1).
        int dspRevision = 0;

        // Phase 6 round 2 (P6-DELAY-S2): each tap's time moved to the nearest prime sample count,
        // within 1 ms. Off is the delay as it was, to the bit.
        bool offGrid = false;
    };

    static constexpr int latestDspRevision = 2;

    // P6-DELAY-S1: the walk's gain, so its peak pitch stays within 10 % of Depth (the note's 0.82
    // came from numpy's noise; with this engine's, 0.82 peaks at 1.107 x Depth and 0.81 at 1.094).
    static constexpr double walkGain = 0.81;

    // P6-DELAY-8: Flutter 100 % is 3 cents rms around 8 Hz, held under 12 cents, and each tap's read
    // sits 0.5 ms x Flutter later so the movement never reaches ahead of the tap's time.
    static constexpr double flutterRmsCents = 3.0, flutterLimitCents = 12.0, flutterHz = 8.0, flutterQ = 0.7, flutterLeadMs = 0.5;

    // P6-DELAY-S2: the prime nearest n within limit samples (n + d before n - d), else n.
    static int nearestPrime (int n, int limit) noexcept;

    // tanh within 5e-4, never above 1 in size (Phase 3 Q2.3).
    static double fastTanh (double x) noexcept;

    static constexpr double lowpassOffHz = 22000.0, highpassOffHz = 20.0;
    static constexpr double fullBits = 24.0;

    static double tapMs (const TapSpec& spec, double bpm, double swing = 0.5) noexcept;

    void prepare (double sampleRate);
    void reset();

    // Call once per block before process().
    void setTargets (const Targets& targets, bool isMono = false) noexcept;

    // Jumps to the targets with no smoothing, for prepare and offline starts.
    void snapToTargets (const Targets& targets, bool isMono = false) noexcept;

    void process (float* const* channels, int numChannels, int numSamples) noexcept;

    // The tap's current delay. Exposed for tests.
    int getDelaySamples (int tap) const noexcept { return taps[(size_t) tap].targetDelay; }

    // P6-DELAY-8: the tap's flutter displacement now, in samples (lead included), for tests.
    double getFlutterSamples (int tap) const noexcept { return taps[(size_t) tap].flutterNowSamples; }

    // P6-DELAY-S1: the left read's Motion offset now, in samples, for tests.
    double getMotionSamples (int tap) const noexcept { return taps[(size_t) tap].motionNowSamples; }

    // Phase 4 Wave 3: how far ahead of the tap time a pitched tap reads the ring, the shifter's
    // average delay; and the reverse window, for tests.
    int getPitchLeadSamples() const noexcept { return pitchLead; }
    int getReverseWindowSamples (int tap) const noexcept { return taps[(size_t) tap].reverseWindow; }
    bool isTapAsleep (int tap) const noexcept { return taps[(size_t) tap].asleep; }

    // Phase 6 (P6-DELAY-4): rings only for the taps in use. Off (the default, for tests and
    // tools), prepare() gives every tap its ring, as before. On, a tap has a ring only once
    // keepRings() has made one for it, off the audio thread, and wakes only when it has one; a
    // sleeping tap no longer in use hands its ring back, and the next keepRings() frees it. A
    // sleeping tap's ring is silent, so a new, zeroed one plays the same.
    void setRingsOnDemand (bool onDemand) noexcept { ringsOnDemand = onDemand; }
    void keepRings (const std::array<bool, delay::maxTaps>& used);   // never on the audio thread
    bool hasRing (int tap) const noexcept { return taps[(size_t) tap].ringState.load (std::memory_order_acquire) == ringReady; }
    std::size_t getRingBytes() const;   // the rings' memory now, for tests (not the audio thread)

private:
    // Who has a tap's ring: none yet (keepRings may make one), the audio thread (ready), or handed
    // back (keepRings frees it).
    enum RingState { ringNone, ringReady, ringReturned };
    using Smoother = fancy::dsp::Smoother;

    struct Tap
    {
        // P6-DELAY-12: both channels in one ring, interleaved: left at 2 n, right at 2 n + 1, so
        // a read of both lands in the same cache lines.
        std::vector<float> ring;
        std::atomic<int> ringState { ringReady };   // P6-DELAY-4

        Smoother feedback, width, volume, panLeft, panRight, inGate, outGate;
        Smoother lowpassMix, highpassMix, crushMix, loopMix, saturateMix, pingMix, startLeft;
        Smoother lowpassOctaves, highpassOctaves, bits;

        fancy::dsp::SvfCoefficients lowpassCoefficients, highpassCoefficients;
        fancy::dsp::Svf lowpass[2], highpass[2];

        double crushScale = 8388608.0;
        double dcInput[2] {}, dcOutput[2] {};

        int targetDelay = 1;
        int headA = 1, headB = 1, fadeLeft = 0;
        double glidePosition = 1.0;
        bool smoothTime = true;

        int quietSamples = 0;
        bool asleep = true;

        // Phase 3 Q2.3.
        Smoother modDepth, tapeMix, bbdMix, diffusion;
        double modRate = 0.8, modRandom = 0.3, characterAmount = 0.5, bbdCutoffHz = 15000.0;
        double modPhase = 0.0, walk = 0.0, walkTarget = 0.0;

        // The modulation sine as a rotating phasor (sin, cos), and the amplitude for the
        // depth and rate it was last worked out for.
        double modSin = 0.0, modCos = 1.0, modStepSin = 0.0, modStepCos = 1.0, modStepRate = -1.0;
        double modAmplitude = 0.0, modAmplitudeDepth = -1.0, modAmplitudeRate = -1.0;
        int walkCountdown = 0;
        std::uint32_t noiseState = 1;

        // Phase 4 Wave 2: Shape's crossfade (0 sine, 1 triangle), the stereo offset as a fraction
        // of a cycle (a quarter is 90 degrees), and its sine and cosine for the value last used.
        Smoother shapeMix, stereoOffset;
        double stereoSin = 1.0, stereoCos = 0.0, stereoFor = 0.25;

        // Phase 6, revision 1: Mod rate (in log Hz), Random (P6-DELAY-1) and Character Amount
        // (P6-DELAY-6) glide, and land exactly on the values asked for.
        Smoother logModRate, modRandomGlide, characterGlide;
        double modRateWanted = 0.8, modRandomWanted = 0.3, characterWanted = 0.5;

        struct ToneState
        {
            double bump1 = 0.0, bump2 = 0.0, loss = 0.0;
            fancy::dsp::Svf bbdA, bbdB;
            double envelope = 0.0;
        };

        ToneState tone[2];
        fancy::dsp::SvfCoefficients bbdCoefficients;
        double bumpB0 = 1.0, bumpB1 = 0.0, bumpB2 = 0.0, bumpA1 = 0.0, bumpA2 = 0.0, lossCoefficient = 1.0;
        double lastCharacterAmount = -1.0, lastCutoff = -1.0;
        bool characterActive = false, diffusionActive = false;

        std::vector<float> diffusers[2][4];
        int diffuserLength[2][4] {};
        int diffuserIndex[2][4] {};

        // Phase 4 Wave 3. Pitch in semitones, glided; the pitched path's and the reverse head's
        // crossfades. The shifter runs only while its crossfade is above 0.
        fancy::dsp::PitchShifter shifter;
        Smoother pitch, pitchMix, reverseMix;
        double ratio = 1.0, ratioFor = 0.0;
        bool shifterRunning = false, noteMode = true;

        // Pitch is wanted; the pitched path's crossfade waits until the shifter has heard
        // shifterWarmMs of the ring, so it never fades in on its own empty line.
        bool pitchWanted = false;
        int warmed = 0;

        // The reverse head: the window it is in (latched at each window's start), the sample
        // within it, its delay (growing by 1 + ratio a sample), and the fade-in after a jump to
        // the host's grid.
        int reverseWindow = 1, reverseK = 0, sinceJump = 1 << 30;
        double reverseDelay = 0.0;
        fancy::dsp::Svf reverseLowpass[2], reverseHighpass[2];

        // Phase 6 round 2. S1: the walk's second one-pole. DELAY-8: Flutter's amount, its noise
        // and two band-passes, run every flutterStep samples, and the read's displacement in
        // samples at Flutter 100 % (from, to) between those steps. S2: the time last nudged.
        double walk2 = 0.0;
        Smoother flutterAmount;
        std::uint32_t flutterNoise = 1;
        double flutterX1[2] {}, flutterX2[2] {}, flutterY1[2] {}, flutterY2[2] {};
        double flutterFrom = 0.0, flutterTo = 0.0, flutterNowSamples = 0.0, motionNowSamples = 0.0;
        int flutterCountdown = 0, index = 0;
        bool flutterRunning = false;
        int offGridFor = -1, offGridResult = 0;
    };

    void updateCoefficients (Tap&) noexcept;
    void processTap (Tap&, const float* inLeft, const float* inRight, double* wetLeft, double* wetRight, int numSamples, const double* frozen = nullptr) noexcept;

    // Phase 6 (P6-DELAY-3): a tap with every glide settled and nothing but filters, resolution,
    // saturation, ping-pong and the loop in use runs a shorter loop with the same arithmetic in
    // the same order, so its output is bit-identical. Returns whether it wrote any sound.
    bool isPlain (const Tap&) const noexcept;
    bool processPlainTap (Tap&, const float* inLeft, const float* inRight, double* wetLeft, double* wetRight, int numSamples) noexcept;
    float readHead (const Tap&, int channel, int writeAt, int head) const noexcept;
    float readGlide (const Tap&, int channel, int writeAt) const noexcept;
    float readAt (const Tap&, int channel, int writeAt, double position) const noexcept;
    double applyCharacter (Tap&, int channel, double value, double tapeMix, double bbdMix) noexcept;
    void updateCharacter (Tap&) noexcept;
    double diffuse (Tap&, int channel, double value, double coefficient) noexcept;
    void setTapTargets (Tap&, const TapSpec&, bool anySolo, double bpm, double swing, bool smoothTime, bool isMono) noexcept;
    void snapTap (Tap&) noexcept;

    // Phase 4 Wave 3.
    int reverseWindowFor (const Tap&) const noexcept;
    void restartReverse (Tap&) noexcept;
    void followHostGrid (Tap&) noexcept;

    // Phase 6 round 2 (P6-DELAY-8).
    void resetFlutter (Tap&) noexcept;
    void stepFlutter (Tap&) noexcept;

    double rate = 44100.0;
    int ringSize = 0, ringMask = 0, maxDelaySamples = 1, fadeSamples = 1;
    int writeIndex = 0;
    double dcCoefficient = 0.999, glideCoefficient = 0.001;

    // P6-DELAY-4. The mutex keeps keepRings() and prepare() apart; the audio thread never takes it.
    bool ringsOnDemand = false;
    mutable std::mutex ringMutex;

    std::array<Tap, delay::maxTaps> taps;

    Smoother wetGain, dryGain, outputGain, bypassMix;

    // Phase 3 Q2.3.
    // Phase 4 Wave 1: Freeze's crossfade, 30 ms, worked out once per chunk for every tap.
    fancy::dsp::Smoother freezeMix;
    bool freezeOn = false;
    Smoother duckAmount;
    double duckThresholdDb = -24.0, duckEnvelope = 0.0, duckAttack = 1.0, duckRelease = 1.0;

    // Phase 6 (P6-CORE-1): this instance's DSP revision; at 1, Duck's threshold glides (P6-DELAY-6).
    int dspRevision = 0;
    Smoother duckThreshold;

    // The duck gain is worked out every duckInterval samples and ramped in between.
    static constexpr int duckInterval = 8;
    double duckGain = 1.0, duckStep = 0.0;
    int duckCountdown = 0;
    bool useFastTanh = false;

    // Phase 4 Wave 3: the shifter's average delay in whole samples, the reverse windows' 5 ms
    // fades, and the host's transport for this block.
    int pitchLead = 1, reverseFade = 1, shifterWarm = 1;
    bool hostPlaying = false;
    double hostPpq = 0.0, hostBpm = 120.0;

    // Phase 6 round 2. DELAY-8: the step (samples), the band-pass at the step's rate, the noise's
    // scale to cents, the lead and the leak. S2: Nudge repeats off the grid.
    int flutterStep = 16;
    double flutterB0 = 0.0, flutterA1 = 0.0, flutterA2 = 0.0, flutterScale = 0.0, flutterLead = 0.0, flutterLeak = 1.0;
    bool offGrid = false;
};
