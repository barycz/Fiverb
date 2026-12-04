#pragma once

// Small, allocation-free DSP building blocks used by the Fiverb engine.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace fiverb
{

constexpr float kPi = 3.14159265358979f;

// Power-of-two circular delay line with cubic (Hermite) fractional read.
class DelayLine
{
public:
    void prepare (int maxDelaySamples)
    {
        size_t size = 1;
        while (size < (size_t) maxDelaySamples + 8)
            size <<= 1;
        buffer.assign (size, 0.0f);
        mask = size - 1;
        writePos = 0;
    }

    void reset() { std::fill (buffer.begin(), buffer.end(), 0.0f); writePos = 0; }

    void push (float x)
    {
        buffer[writePos] = x;
        writePos = (writePos + 1) & mask;
    }

    // delay in samples (clamped to >= 2). Delay 1 = the most recently pushed sample.
    float read (float delay) const
    {
        const float maxD = (float) (buffer.size() - 4);
        delay = std::clamp (delay, 2.0f, maxD);
        const int   di   = (int) delay;
        const float frac = delay - (float) di;
        const size_t base = writePos + buffer.size() - (size_t) di;
        const float y0 = buffer[(base + 1) & mask];
        const float y1 = buffer[(base)     & mask];
        const float y2 = buffer[(base - 1) & mask];
        const float y3 = buffer[(base - 2) & mask];
        // 4-point, 3rd-order Hermite
        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * frac + c2) * frac + c1) * frac + c0;
    }

    float readInt (int delay) const
    {
        return buffer[(writePos + buffer.size() - (size_t) delay) & mask];
    }

private:
    std::vector<float> buffer;
    size_t mask = 0;
    size_t writePos = 0;
};

// Schroeder allpass with a fractional (smoothly variable) delay.
class Allpass
{
public:
    void prepare (int maxDelaySamples) { line.prepare (maxDelaySamples); }
    void reset() { line.reset(); }

    float process (float x, float delay, float g)
    {
        const float d = line.read (delay);
        const float w = x + g * d;
        line.push (w);
        return d - g * w;
    }

private:
    DelayLine line;
};

// First-order high shelf: DC gain 1, Nyquist gain A. Used as frequency-dependent absorption.
struct ShelfFilter
{
    float b0 = 1, b1 = 0, a1 = 0, s = 0;

    void set (float hfGain, float cornerHz, float sampleRate)
    {
        const float K = std::tan (kPi * std::min (cornerHz, 0.45f * sampleRate) / sampleRate);
        const float A = hfGain;
        const float n = 1.0f / (1.0f + K);
        b0 = (A + K) * n;
        b1 = (K - A) * n;
        a1 = (K - 1.0f) * n;
    }

    float magnitudeAt (float hz, float sampleRate) const
    {
        const float w = 2.0f * kPi * hz / sampleRate;
        const float cr = std::cos (w), ci = -std::sin (w);          // z^-1
        const float nr = b0 + b1 * cr, ni = b1 * ci;
        const float dr = 1.0f + a1 * cr, di = a1 * ci;
        return std::sqrt ((nr * nr + ni * ni) / (dr * dr + di * di));
    }

    float process (float x)
    {
        const float y = b0 * x + s;
        s = b1 * x - a1 * y;
        return y;
    }

    void reset() { s = 0; }
};

struct OnePoleLowpass
{
    float a = 0, z = 0;
    void set (float cutoffHz, float sampleRate)
    {
        a = std::exp (-2.0f * kPi * std::min (cutoffHz, 0.45f * sampleRate) / sampleRate);
    }
    float process (float x) { z = x + a * (z - x); return z; }
    void reset() { z = 0; }
};

// RBJ biquad, transposed direct form II.
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, s1 = 0, s2 = 0;

    void setHighpass (float f, float q, float fs)
    {
        const float w = 2.0f * kPi * f / fs, c = std::cos (w), al = std::sin (w) / (2.0f * q);
        const float n = 1.0f / (1.0f + al);
        b0 = (1.0f + c) * 0.5f * n; b1 = -(1.0f + c) * n; b2 = b0;
        a1 = -2.0f * c * n;         a2 = (1.0f - al) * n;
    }

    void setLowShelf (float f, float gainDb, float fs)
    {
        const float A = std::pow (10.0f, gainDb / 40.0f);
        const float w = 2.0f * kPi * f / fs, c = std::cos (w), sn = std::sin (w);
        const float al = sn / 2.0f * std::sqrt (2.0f); // shelf slope S = 1
        const float sq = 2.0f * std::sqrt (A) * al;
        const float a0 = (A + 1) + (A - 1) * c + sq;
        b0 = A * ((A + 1) - (A - 1) * c + sq) / a0;
        b1 = 2 * A * ((A - 1) - (A + 1) * c) / a0;
        b2 = A * ((A + 1) - (A - 1) * c - sq) / a0;
        a1 = -2 * ((A - 1) + (A + 1) * c) / a0;
        a2 = ((A + 1) + (A - 1) * c - sq) / a0;
    }

    void setHighShelf (float f, float gainDb, float fs)
    {
        const float A = std::pow (10.0f, gainDb / 40.0f);
        const float w = 2.0f * kPi * f / fs, c = std::cos (w), sn = std::sin (w);
        const float al = sn / 2.0f * std::sqrt (2.0f); // shelf slope S = 1
        const float sq = 2.0f * std::sqrt (A) * al;
        const float a0 = (A + 1) - (A - 1) * c + sq;
        b0 = A * ((A + 1) + (A - 1) * c + sq) / a0;
        b1 = -2 * A * ((A - 1) + (A + 1) * c) / a0;
        b2 = A * ((A + 1) + (A - 1) * c - sq) / a0;
        a1 = 2 * ((A - 1) - (A + 1) * c) / a0;
        a2 = ((A + 1) - (A - 1) * c - sq) / a0;
    }

    float process (float x)
    {
        const float y = b0 * x + s1;
        s1 = b1 * x - a1 * y + s2;
        s2 = b2 * x - a2 * y;
        return y;
    }

    void reset() { s1 = s2 = 0; }
};

// Deterministic, cheap pseudo-random generator (so every instance sounds identical).
struct Rng
{
    unsigned int state = 0x12345678u;
    float next() // -1..1
    {
        state ^= state << 13; state ^= state >> 17; state ^= state << 5;
        return (float) (state & 0xFFFFFF) / 8388607.5f - 1.0f;
    }
};

// Smooth random curve for modulation: a Catmull-Rom spline through random points in -1..1,
// one new point per unit of `t`. Continuous in value and in slope, so a delay it modulates
// glides in pitch and never jumps; and it never repeats, so it never settles into a vibrato.
// Overshoots the points slightly (|value| stays below ~1.25).
struct SmoothRandom
{
    float p[4] {};
    float t = 0;

    void reset (Rng& r, float phase)
    {
        for (auto& v : p) v = r.next();
        t = phase;
    }

    // Advance by dt (in points) and return the new value.
    float advance (float dt, Rng& r)
    {
        t += dt;
        while (t >= 1.0f)
        {
            t -= 1.0f;
            p[0] = p[1]; p[1] = p[2]; p[2] = p[3]; p[3] = r.next();
        }
        return value();
    }

    float value() const
    {
        const float c1 = 0.5f * (p[2] - p[0]);
        const float c2 = p[0] - 2.5f * p[1] + 2.0f * p[2] - 0.5f * p[3];
        const float c3 = 0.5f * (p[3] - p[0]) + 1.5f * (p[1] - p[2]);
        return ((c3 * t + c2) * t + c1) * t + p[1];
    }
};

} // namespace fiverb
