#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace fir
{

// Resonance (Phase 3 Q2.7) is appended, so saved indices keep their meaning.
enum Mode { eq, gate, compressor, subtract, convolve, resonance };
constexpr int numModes = 6;

// Subtract's noise profile (Phase 2.1 A).
enum Source { learnedSource, adaptiveSource, bothSources };
enum EditMode { smoothPoints, flatPoints, freehand };

// EQ, Gate and Compressor, in dB; then Phase 4 Wave 2's Resonance depth curve, in percent of
// Depth (docs/fir.md), appended so saved indices keep their meaning.
//
// Phase 4 Wave 2, items 27 and 28 (docs/fir.md): Compressor mode's ratio curve (4), in octaves
// of ratio over the Ratio knob, so 0 everywhere is the knob's ratio and the knob moves the whole
// curve; then the same five again for the side in Mid/Side (5 to 9). Without Mid/Side, 0 to 4
// are the curves of both channels; with it, of the mid.
constexpr int depthCurve = 3;
constexpr int ratioCurve = 4;
constexpr int curvesPerDomain = 5;
constexpr int numCurves = 2 * curvesPerDomain;
constexpr double maxDepthPercent = 200.0;
constexpr double maxRatioOctaves = 8.0;
constexpr double minRatio = 0.5, maxRatio = 100.0;

constexpr int baseCurve (int curve) noexcept { return curve % curvesPerDomain; }
constexpr int sideCurve (int curve) noexcept { return baseCurve (curve) + curvesPerDomain; }

constexpr int numSizes = 9;
constexpr int sizes[numSizes] { 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768 };

// At and above this size, a frame's work is spread over half a hop. Revision 1 (Phase 6 step 4,
// P6-FIR-3, decision 5) spreads it from 1024, for N / 8 more latency at 1024 to 4096.
constexpr int firstStagedSize = 8192;
constexpr int firstStagedSizeRevision1 = 1024;

// Phase 6 (P6-CORE-1): Soul FIR's newest DSP revision. 1: the suite's own split transforms
// (P6-FIR-1), stereo and key as pairs (P6-FIR-2) and P6-FIR-3's staging. 2: Phase 6 round 2
// (docs/phase6-design/fir.md): Gate and Compressor read the summed main lobe (FIR-S1), Subtract's
// a priori SNR over at least 7 frames, at most 200 ms (FIR-S2), Resonance's detector rises in
// 20 ms and falls in 40 ms (FIR-S3), and EQ mode skips Reduce artifacts' smoothing (FIR-S4).
constexpr int latestDspRevision = 2;

constexpr double curveLowHz = 20.0, curveHighHz = 24000.0;
constexpr int curvePoints = 512;

constexpr double profileHighHz = 24000.0;
constexpr int profilePoints = 2049;

constexpr int displayColumns = 128;

inline double curveHz (int index) noexcept
{
    return curveLowHz * std::pow (curveHighHz / curveLowHz, (double) index / (double) (curvePoints - 1));
}

inline double curvePosition (double hz) noexcept
{
    return std::clamp (std::log (hz / curveLowHz) / std::log (curveHighHz / curveLowHz) * (double) (curvePoints - 1), 0.0, (double) (curvePoints - 1));
}

inline double profileHz (int index) noexcept
{
    return profileHighHz * (double) index / (double) (profilePoints - 1);
}

inline double displayHz (int column) noexcept
{
    return curveLowHz * std::pow (1000.0, (double) column / (double) displayColumns);
}

// What the message thread and the audio thread share, all lock-free.
struct Shared
{
    Shared()
    {
        for (auto& curve : curves)
            for (auto& value : curve)
                value.store (0.0f);

        // Phase 4 Wave 2: the depth curves start flat at 100 %, today's Resonance.
        for (const auto curve : { depthCurve, sideCurve (depthCurve) })
            for (auto& value : curves[(size_t) curve])
                value.store ((float) 100.0);

        for (auto& value : profile)
            value.store (0.0f);

        for (auto& value : sideProfile)
            value.store (0.0f);

        for (auto& value : sideAdaptive)
            value.store (0.0f);

        for (auto& value : reduction)
            value.store (0.0f);

        for (auto& value : adaptive)
            value.store (0.0f);
    }

    // The active curve of each mode, in dB at curveHz (i).
    std::array<std::array<std::atomic<float>, curvePoints>, numCurves> curves;
    std::array<std::atomic<int>, numCurves> curveVersions {};

    // Learned noise power at profileHz (i), divided by the analysis window's energy.
    std::array<std::atomic<float>, profilePoints> profile;
    std::atomic<int> profileVersion { 0 };
    std::atomic<bool> hasProfile { false };
    std::atomic<float> profileSeconds { 0.0f };

    // Learning, started by the message thread and finished by the audio thread.
    std::atomic<bool> learnRequested { false }, learning { false };
    std::atomic<int> learnedSamples { 0 }, learnTarget { 0 };

    // Gain reduction in dB, the most in each of displayColumns log-spaced bands.
    std::array<std::atomic<float>, displayColumns> reduction;

    // Phase 2.1 A: the adaptive noise estimate, on the profile's grid and in its units, written
    // by the engine that's heard. Not saved. A new engine (after an FFT size change) starts
    // from it while hasAdaptive is set.
    std::array<std::atomic<float>, profilePoints> adaptive;
    std::atomic<bool> hasAdaptive { false };
    std::atomic<int> adaptiveVersion { 0 };

    // For the card: the estimate's average from 100 Hz to 8 kHz in the graph's dB, and the share
    // of bins below 8 kHz being held as signal.
    std::atomic<float> adaptiveFloorDb { -200.0f }, heldFraction { 0.0f };

    // Phase 4 Wave 2 (item 28): in Mid/Side the side has its own learned profile and adaptive
    // estimate; profile and adaptive above are then the mid's. A Learn in Mid/Side captures
    // both. profileVersion and adaptiveVersion count changes to either.
    std::array<std::atomic<float>, profilePoints> sideProfile;
    std::atomic<bool> hasSideProfile { false };
    std::atomic<float> sideProfileSeconds { 0.0f };
    std::array<std::atomic<float>, profilePoints> sideAdaptive;
    std::atomic<bool> hasSideAdaptive { false };

    // The domain the editor shows in Mid/Side (a view, not saved): the reduction and the card's
    // figures are the side's while it's set.
    std::atomic<bool> viewSide { false };
};

} // namespace fir
