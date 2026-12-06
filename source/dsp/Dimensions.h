#pragma once

// Fiverb — the five dimensions and how they translate into technical reverb settings.
//
// This is the heart of the "describe the space, not the signal chain" idea:
// the user only ever sets the five Dimensions (each 0..1, between two opposite extremes).
// mapDimensions() is the single place that turns those words into engine numbers.
// No JUCE dependency, so it can be unit-tested offline.

#include <algorithm>
#include <cmath>

namespace fiverb
{

struct Dimensions
{
    float space    = 0.5f; // 0 = Closet      ... 1 = Cathedral
    float surface  = 0.5f; // 0 = Velvet      ... 1 = Glass
    float distance = 0.5f; // 0 = Near        ... 1 = Far
    float texture  = 0.3f; // 0 = Mist        ... 1 = Gravel
    float motion   = 0.3f; // 0 = Frozen      ... 1 = Breathing
};

// Technical settings derived from the Dimensions. Engine-internal; never shown to the user.
struct EngineSettings
{
    // Space
    float sizeScale;      // multiplier on the FDN / diffuser delay lengths
    float rt60LowSec;     // decay time at low/mid frequencies
    float erWindowMs;     // time span of the early reflections

    // Surface
    float hfRatio;        // RT60(high) / RT60(low)
    float dampFreqHz;     // corner of the in-loop high-frequency absorption
    float erToneHz;       // low-pass on early reflections
    float wetLowCutHz;    // high-pass on the reverb output
    float wetLowShelfDb;  // warmth (+) or leanness (-): low shelf on the reverb output
    float wetHighShelfDb; // sparkle: high shelf on the reverb output
    float wetTiltTrimDb;  // keeps the Glass tilt from also making the reverb louder

    // Distance
    float preDelayMs;     // gap between the dry sound and the room's answer
    float dryGain;        // linear
    float wetGain;        // linear (before loudness normalisation)
    float erGain;         // early reflections relative to the tail
    float dryAirAmount;   // 0..1 blend of a gentle low-pass on the dry signal (air loss)

    // Texture
    float diffusion;      // allpass gain of the input diffuser (0 = sparse)
    float erDiffusion;    // allpass gain smearing the early reflections
    float mixAngle;       // FDN butterfly rotation: pi/4 = fully dense, smaller = sparser
    float erSparsity;     // 0 = many soft taps, 1 = few strong taps
    float mistSmear;      // 0..1: extra smearing stages towards Mist (their length and strength)

    // Motion
    float modDepthSamples48k; // delay modulation depth, in samples at 48 kHz (moves pitch)
    float modRateHz;          // how often the smooth random modulators pick a new course
    float swirlRad;           // in-loop mixing rotation, in radians (moves level, not pitch)
    float swirlRateHz;        // how often the swirl picks a new course

    // Loudness
    float tailNorm;       // keeps big rooms from being overwhelmingly louder than small ones
};

namespace detail
{
    inline float lerp (float a, float b, float t) { return a + (b - a) * t; }
    inline float expMap (float lo, float hi, float t) { return lo * std::pow (hi / lo, t); }
    inline float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }
    inline float clamp01 (float x) { return std::clamp (x, 0.0f, 1.0f); }
}

inline EngineSettings mapDimensions (Dimensions in)
{
    using namespace detail;
    const float s = clamp01 (in.space);
    const float u = clamp01 (in.surface);
    const float d = clamp01 (in.distance);
    const float t = clamp01 (in.texture);
    const float m = clamp01 (in.motion);

    EngineSettings e {};

    // ---- SPACE: Closet -> Cathedral -------------------------------------------------
    // The lower half (closet .. hall) follows one exponential curve. Above the middle,
    // `vast` (0 -> 1) gently takes over and carries the top of the range past a classic
    // cathedral into an enormous stone space: bigger, longer, with reflections spread wider.
    // It starts with zero slope, so the curve stays smooth and nothing below the middle moves.
    const float vast = std::pow (std::max (0.0f, 2.0f * s - 1.0f), 3.0f);
    e.sizeScale  = expMap (0.12f, 1.7f, s) * (1.0f + 0.45f * vast);
    e.rt60LowSec = expMap (0.22f, 10.0f, std::pow (s, 1.15f)) * (1.0f + 0.9f * vast);
    e.erWindowMs = 6.0f + 110.0f * std::pow (s, 1.2f) + 40.0f * vast;

    // ---- SURFACE: Velvet -> Glass -----------------------------------------------------
    // "Honest coupling": big spaces lose a little more top end through air absorption.
    const float airLoss = 1.0f - 0.28f * s;
    e.hfRatio       = (0.12f + 0.83f * u) * airLoss;
    e.dampFreqHz    = expMap (1200.0f, 9000.0f, u);
    e.erToneHz      = expMap (2500.0f, 16000.0f, u);
    e.wetLowCutHz   = 25.0f + 125.0f * u * u;
    // Past the middle, hard surfaces tilt the whole tail: the lows thin out and the top opens
    // up. `glassy` is 0 up to the middle, so Velvet .. neutral sound exactly as before.
    const float glassy = std::pow (std::max (0.0f, 2.0f * u - 1.0f), 2.0f);
    // The ear weighs highs more than lows, so the tilt alone would make Glass ~2.4 dB louder
    // (measured, K-weighted). The trim takes that back: Surface changes colour, not level.
    e.wetLowShelfDb  = 2.5f * (1.0f - u) - 4.0f * glassy;
    e.wetHighShelfDb = 3.5f * glassy;
    e.wetTiltTrimDb  = -2.4f * glassy;

    // ---- DISTANCE: Near -> Far -----------------------------------------------------------
    // Coupling: in a big space you are a little farther away by default.
    const float dEff = d + 0.10f * s * (1.0f - d);
    const float preDelayBaseMs = 1.0f + 44.0f * s + 12.0f * vast;
    e.preDelayMs   = 0.5f + preDelayBaseMs * (1.0f - 0.85f * dEff);
    e.dryGain      = dbToGain (-10.0f * std::pow (d, 1.3f));
    e.wetGain      = dbToGain (-15.0f + 15.0f * std::pow (dEff, 0.8f));
    e.erGain       = lerp (0.9f, 0.45f, dEff);
    e.dryAirAmount = std::pow (d, 1.5f);

    // ---- TEXTURE: Mist -> Gravel ---------------------------------------------------------
    e.diffusion   = 0.72f * std::pow (1.0f - t, 0.7f);
    e.erDiffusion = 0.55f * (1.0f - t);
    e.mixAngle    = 0.78539816f * (1.0f - 0.62f * t);
    e.erSparsity  = t;
    // Towards Mist, extra diffusion stages smear the individual early reflections and the
    // first echoes of the delay network into one smooth swell, so no single reflection
    // stands out as a click. Squared, so the effect is concentrated at the Mist end; at
    // Gravel the stages shrink to nothing and change nothing.
    e.mistSmear   = (1.0f - t) * (1.0f - t);

    // ---- MOTION: Frozen -> Breathing -----------------------------------------------------
    // Two kinds of movement, both smooth random (never a regular LFO, which reads as vibrato):
    //  * delay modulation: slow and fairly deep, so each line drifts gently out of tune
    //    rather than wobbling. The engine balances the drifts across the 16 lines, so the
    //    tail as a whole never goes sharp or flat; it spreads into a chorus around the pitch.
    //  * swirl: a rotation inside the mixing network that keeps changing which lines feed
    //    which. It changes level, not pitch, so it can move much faster and carry most of
    //    the motion at the Breathing end without any vibrato at all.
    // A tiny floor of delay movement even at "Frozen" keeps the tail from ringing
    // metallically; at 0.2 samples it is far below anything you can hear as pitch movement.
    e.modDepthSamples48k = 0.2f + 90.0f * std::pow (m, 1.6f);
    e.modRateHz          = 0.08f + 0.5f * m;
    e.swirlRad           = 2.0f * std::pow (m, 1.3f);
    e.swirlRateHz        = 3.0f + 9.0f * m;

    // ---- Loudness normalisation ------------------------------------------------------------
    // Measured so that the steady-state wet level rises only ~1-2 dB from Closet to
    // Cathedral: a big room feels bigger, but turning Space never jumps out in level.
    e.tailNorm = std::pow (e.rt60LowSec / 1.2f, -0.06f);

    return e;
}

} // namespace fiverb
