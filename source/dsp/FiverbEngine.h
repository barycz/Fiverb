#pragma once

// Fiverb reverb engine: stereo in, stereo out. Framework-independent.
//
// Signal flow
//   in ──┬─────────────────────────────────────────── dry (gain, "air" low-pass) ──┐
//        └─ pre-delay ─┬─ early reflections (tapped delay, diffused, toned) ──┐      │
//                      └─ input diffuser (4+4 allpasses / ch) ─ 16-line FDN ──┴─ wet EQ ─ wet gain ─┴─> out
//
// Towards Mist, extra allpass stages (the "+4", and three more on the early reflections)
// smear single reflections into a smooth swell; they shrink to nothing towards Gravel.
//
// Motion moves the FDN in two ways: smooth random modulation of the line lengths (balanced
// so the tail's overall pitch stays put), and "swirl", a smoothly varying rotation inside the
// mixing network that changes level rather than pitch.
//
// The FDN mixes its 16 lines with a fast Walsh-Hadamard-style butterfly network whose
// rotation angle is variable. Every rotation is orthogonal, so the loop stays lossless
// (and therefore stable) at any Texture setting; decay comes only from the per-line
// absorption filters, which are derived from the target RT60 at low and high frequencies.

#include "Dimensions.h"
#include "DspBlocks.h"

#include <array>

namespace fiverb
{

class Engine
{
public:
    static constexpr int kLines = 16;
    static constexpr int kErTaps = 24;
    static constexpr int kDiffusers = 4;
    static constexpr int kMistDiffusers = 4;
    static constexpr int kErMistDiffusers = 3;

    void prepare (double sampleRate, int maxBlockSize);
    void reset();

    // Target values; the engine glides towards them smoothly.
    void setDimensions (const Dimensions& d) { target = d; }
    void setWetOnly (bool w) { wetOnly = w; }

    // Process in place or out of place. Pointers may alias (inL == outL etc.).
    void process (const float* inL, const float* inR, float* outL, float* outR, int numSamples);

    // Snap smoothing to the targets (use after loading a preset while stopped, or in tests).
    void snapToTarget();

    const EngineSettings& currentSettings() const { return settings; }

private:
    void updateSettings (bool snap);
    void processSubBlock (const float* inL, const float* inR, float* outL, float* outR, int n);

    struct Ramp
    {
        float value = 0, step = 0;
        void setTarget (float t, int n, bool snap) { if (snap || n <= 0) { value = t; step = 0; } else step = (t - value) / (float) n; }
        float next() { value += step; return value; }
    };

    double fs = 48000.0;
    float fsF = 48000.0f;
    static constexpr int kSubBlock = 32;

    Dimensions target, smoothed;
    float smoothCoeff = 0.1f;
    EngineSettings settings {};
    bool wetOnly = false;
    bool firstBlock = true;

    // Pre-delay
    DelayLine preDelay[2];
    Ramp preDelaySamples;

    // Early reflections
    DelayLine erLine[2];
    std::array<float, kErTaps> erFrac[2] {};
    std::array<float, kErTaps> erSign[2] {};
    std::array<Ramp, kErTaps> erTapGain[2];
    Ramp erWindowSamples;
    Allpass erDiffuser[2][2];
    Allpass erMistDiffuser[2][kErMistDiffusers];   // extra smearing towards Mist
    OnePoleLowpass erTone[2];

    // Input diffuser
    Allpass diffuser[2][kDiffusers];
    Allpass mistDiffuser[2][kMistDiffusers];       // extra smearing towards Mist
    Ramp diffuserScale;
    // Lengths of the Mist stages, in whole samples whenever the controls are still (see updateSettings)
    std::array<Ramp, kMistDiffusers> mistLen[2];
    std::array<Ramp, kErMistDiffusers> erMistLen[2];

    // FDN
    DelayLine lines[kLines];
    std::array<Ramp, kLines> lineLength;   // samples, without modulation bias
    std::array<Ramp, kLines> lineGain;     // low-frequency loop gain (from RT60)
    std::array<ShelfFilter, kLines> absorb;
    float cosA = 0.7071f, sinA = 0.7071f;

    // Motion: smooth random delay modulation, balanced across the lines (see processSubBlock)
    Rng rng;
    Ramp modDepth;
    std::array<SmoothRandom, kLines> delayMod;
    std::array<float, kLines> delayModRate {};  // per-line rate multiplier
    std::array<Ramp, kLines> lineMod;           // balanced offset, in units of modDepth

    // Motion: swirl, a smoothly varying rotation between line pairs (i, kLines-1-i)
    static constexpr int kSwirlPairs = kLines / 2;
    std::array<SmoothRandom, kSwirlPairs> swirlMod;
    std::array<float, kSwirlPairs> swirlRate {};
    std::array<Ramp, kSwirlPairs> swirlCos, swirlSin;
    bool snapMotion = true;

    // Wet EQ + levels
    Biquad wetLowCut[2], wetShelf[2], wetHighShelf[2];
    Ramp dryGain, wetGain, erGain, dryAir, tailNorm, tiltTrim;
    OnePoleLowpass dryLp[2];
};

} // namespace fiverb
