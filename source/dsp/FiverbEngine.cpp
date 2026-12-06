#include "FiverbEngine.h"

#if defined(__SSE__) || defined(_M_X64) || defined(_M_IX86)
 #include <xmmintrin.h>
 #define FIVERB_HAS_SSE 1
#endif

namespace fiverb
{

namespace
{
    // FDN delay lengths at sizeScale = 1, in milliseconds. Irregular spacing avoids
    // coinciding modes; the spread (23..92 ms) gives a dense, even late tail.
    constexpr float kLineMs[Engine::kLines] = {
        23.1f, 25.9f, 28.3f, 31.7f, 34.3f, 37.9f, 41.3f, 45.1f,
        49.7f, 53.9f, 59.3f, 64.1f, 70.3f, 76.9f, 83.3f, 91.7f
    };

    constexpr float kDiffuserMs[2][Engine::kDiffusers] = {
        { 4.71f, 3.59f, 12.73f, 9.31f },
        { 4.97f, 3.83f, 13.31f, 8.87f }
    };

    constexpr float kErDiffuserMs[2][2] = { { 1.31f, 2.93f }, { 1.73f, 3.37f } };

    // Extra smearing stages towards Mist (full length at Mist, shrinking to nothing at Gravel).
    // A Schroeder allpass passes a fraction of every input click straight through, so one
    // stage can never fully hide a reflection; several in series bury it in the smear.
    constexpr float kMistDiffuserMs[2][Engine::kMistDiffusers] = {
        { 3.97f, 8.64f, 2.93f, 11.86f },
        { 4.21f, 8.33f, 3.16f, 11.47f }
    };
    constexpr float kErMistDiffuserMs[2][Engine::kErMistDiffusers] = {
        { 2.19f, 3.57f, 5.51f },
        { 2.41f, 3.33f, 5.29f }
    };
    constexpr float kErMistGain = 0.55f;

    // Walsh sign patterns (rows of a 16x16 Hadamard matrix) — mutually orthogonal.
    inline float walsh (int row, int i)
    {
        int bits = row & i, parity = 0;
        while (bits) { parity ^= (bits & 1); bits >>= 1; }
        return parity ? -1.0f : 1.0f;
    }

    struct WalshTables
    {
        float outL[Engine::kLines], outR[Engine::kLines], inR[Engine::kLines];
        WalshTables()
        {
            for (int i = 0; i < Engine::kLines; ++i)
            {
                outL[i] = walsh (2, i);
                outR[i] = walsh (5, i);
                inR[i]  = walsh (1, i);
            }
        }
    };
    const WalshTables kWalsh;

    struct DenormalGuard
    {
       #if FIVERB_HAS_SSE
        unsigned int old;
        DenormalGuard() : old (_mm_getcsr()) { _mm_setcsr (old | 0x8040); } // FTZ | DAZ
        ~DenormalGuard() { _mm_setcsr (old); }
       #endif
    };
}

void Engine::prepare (double sampleRate, int /*maxBlockSize*/)
{
    fs  = sampleRate;
    fsF = (float) sampleRate;
    smoothCoeff = 1.0f - std::exp (-(float) kSubBlock / (0.12f * fsF));

    auto ms = [this] (float m) { return (int) std::ceil (m * 0.001f * fsF); };

    // Size the buffers from the largest values the mapping can produce (Cathedral, Near,
    // Breathing), so retuning mapDimensions() can never overrun a delay line.
    Dimensions biggest; biggest.space = 1.0f; biggest.distance = 0.0f; biggest.motion = 1.0f;
    const EngineSettings maxE = mapDimensions (biggest);
    // Modulation stays within 0 .. 2 x depth (see processSubBlock).
    const int modHeadroom = (int) std::ceil (2.0f * maxE.modDepthSamples48k * fsF / 48000.0f) + 8;

    for (int c = 0; c < 2; ++c)
    {
        preDelay[c].prepare (ms (maxE.preDelayMs + 5.0f));
        erLine[c].prepare (ms (maxE.erWindowMs + 5.0f));
        for (int k = 0; k < kDiffusers; ++k) diffuser[c][k].prepare (ms (16.0f));
        for (int k = 0; k < 2; ++k)          erDiffuser[c][k].prepare (ms (5.0f));
        for (auto& d : mistDiffuser[c])      d.prepare (ms (13.0f));
        for (auto& d : erMistDiffuser[c])    d.prepare (ms (7.0f));
    }

    for (int i = 0; i < kLines; ++i)
        lines[i].prepare (ms (kLineMs[i] * maxE.sizeScale * 1.02f) + modHeadroom);

    // Deterministic early-reflection pattern, different for left and right.
    for (int c = 0; c < 2; ++c)
    {
        Rng r; r.state = c == 0 ? 0x9E3779B9u : 0x7F4A7C15u;
        for (int k = 0; k < kErTaps; ++k)
        {
            // Spread taps over the window with jitter, slightly denser towards the start.
            const float slot = ((float) k + 0.5f + 0.4f * r.next()) / (float) kErTaps;
            erFrac[c][k] = 0.04f + 0.96f * std::pow (std::clamp (slot, 0.0f, 1.0f), 1.25f);
            erSign[c][k] = r.next() >= 0.0f ? 1.0f : -1.0f;
        }
    }

    // Every modulator runs at its own, unrelated rate so nothing lines up into a pattern.
    for (int i = 0; i < kLines; ++i)
        delayModRate[i] = 0.71f + 0.58f * std::fmod (0.381966f * (float) (i * 7 + 3), 1.0f);
    for (int p = 0; p < kSwirlPairs; ++p)
        swirlRate[p] = 0.62f + 0.5f * std::fmod (0.618034f * (float) (p * 5 + 2), 1.0f);

    reset();
}

void Engine::reset()
{
    for (int c = 0; c < 2; ++c)
    {
        preDelay[c].reset(); erLine[c].reset();
        for (auto& d : diffuser[c])   d.reset();
        for (auto& d : erDiffuser[c]) d.reset();
        for (auto& d : mistDiffuser[c])   d.reset();
        for (auto& d : erMistDiffuser[c]) d.reset();
        erTone[c].reset(); wetLowCut[c].reset(); wetShelf[c].reset(); wetHighShelf[c].reset(); dryLp[c].reset();
    }
    for (int i = 0; i < kLines; ++i) { lines[i].reset(); absorb[i].reset(); }

    // Deterministic, so every instance (and every render) sounds the same.
    rng.state = 0x2545F491u;
    for (int i = 0; i < kLines; ++i)
        delayMod[i].reset (rng, std::fmod (0.618034f * (float) i, 1.0f));
    for (int p = 0; p < kSwirlPairs; ++p)
        swirlMod[p].reset (rng, std::fmod (0.381966f * (float) p, 1.0f));
    snapMotion = true;
    firstBlock = true;
}

void Engine::snapToTarget()
{
    smoothed = target;
    updateSettings (true);
}

void Engine::updateSettings (bool snap)
{
    if (! snap)
    {
        const float k = smoothCoeff;
        smoothed.space    += (target.space    - smoothed.space)    * k;
        smoothed.surface  += (target.surface  - smoothed.surface)  * k;
        smoothed.distance += (target.distance - smoothed.distance) * k;
        smoothed.texture  += (target.texture  - smoothed.texture)  * k;
        smoothed.motion   += (target.motion   - smoothed.motion)   * k;
    }

    settings = mapDimensions (smoothed);
    const auto& e = settings;
    const int n = kSubBlock;
    const float sPerMs = fsF * 0.001f;

    // Distance / timing
    preDelaySamples.setTarget (std::max (2.0f, e.preDelayMs * sPerMs), n, snap);
    erWindowSamples.setTarget (e.erWindowMs * sPerMs, n, snap);

    // Early reflection taps: blend from many soft taps (Mist) to a few strong ones (Gravel),
    // keeping the total energy constant.
    for (int c = 0; c < 2; ++c)
    {
        float g[kErTaps], energy = 0.0f;
        for (int k = 0; k < kErTaps; ++k)
        {
            const float base   = 1.0f - 0.65f * erFrac[c][k];
            const float sparse = (k % 4 == 1) ? 2.0f : 0.0f;
            const float w      = detail::lerp (1.0f, sparse, e.erSparsity);
            g[k] = erSign[c][k] * base * w;
            energy += g[k] * g[k];
        }
        const float norm = energy > 0.0f ? 1.0f / std::sqrt (energy) : 0.0f;
        for (int k = 0; k < kErTaps; ++k)
            erTapGain[c][k].setTarget (g[k] * norm, n, snap);

        erTone[c].set (e.erToneHz, fsF);
        wetLowCut[c].setHighpass (e.wetLowCutHz, 0.707f, fsF);
        wetShelf[c].setLowShelf (250.0f, e.wetLowShelfDb, fsF);
        wetHighShelf[c].setHighShelf (4500.0f, e.wetHighShelfDb, fsF);
        dryLp[c].set (7000.0f, fsF);
    }

    const float dScale = 0.35f + 0.65f * std::min (1.0f, e.sizeScale);
    diffuserScale.setTarget (dScale, n, snap);

    // The Mist stages are rounded to whole samples: a fractional read inside an allpass's
    // feedback is interpolated on every trip round it, which would dull the top end
    // (-3 dB at 16 kHz with seven stages). Only while Space or Texture is moving does a
    // length glide between two whole samples, which keeps automation smooth.
    const float mistMs = e.mistSmear * dScale * sPerMs;
    for (int c = 0; c < 2; ++c)
    {
        for (int k = 0; k < kMistDiffusers; ++k)
            mistLen[c][k].setTarget (std::round (kMistDiffuserMs[c][k] * mistMs), n, snap);
        for (int k = 0; k < kErMistDiffusers; ++k)
            erMistLen[c][k].setTarget (std::round (kErMistDiffuserMs[c][k] * mistMs), n, snap);
    }

    // FDN: loop gains from RT60, absorption shelves from the HF/LF decay ratio.
    const float depth = e.modDepthSamples48k * fsF / 48000.0f;
    modDepth.setTarget (depth, n, snap);
    const float rtHigh = e.rt60LowSec * std::max (0.02f, e.hfRatio);
    for (int i = 0; i < kLines; ++i)
    {
        const float len = kLineMs[i] * e.sizeScale * sPerMs;
        lineLength[i].setTarget (len, n, snap);
        const float effLen = len + depth;           // average delay including modulation bias
        const float gLow  = std::pow (10.0f, -3.0f * effLen / (e.rt60LowSec * fsF));
        const float gHigh = std::pow (10.0f, -3.0f * effLen / (rtHigh * fsF));
        absorb[i].set (std::min (1.0f, gHigh / gLow), e.dampFreqHz, fsF);
        // The shelf already takes a little off the mids; compensate so Surface changes the
        // colour of the tail, not its length. Clamped well below 1 to guarantee stability.
        lineGain[i].setTarget (std::min (0.9995f, gLow / absorb[i].magnitudeAt (500.0f, fsF)), n, snap);
    }

    cosA = std::cos (e.mixAngle);
    sinA = std::sin (e.mixAngle);

    // Levels
    float wet = e.wetGain;
    if (wetOnly)
    {
        // Send/aux use: no dry signal, and the return stays at a usable level.
        // Distance still shapes pre-delay and the early/late balance.
        const float dEff = smoothed.distance + 0.10f * smoothed.space * (1.0f - smoothed.distance);
        wet = detail::dbToGain (-4.0f * (1.0f - dEff));
    }
    dryGain.setTarget (wetOnly ? 0.0f : e.dryGain, n, snap);
    wetGain.setTarget (wet, n, snap);
    erGain.setTarget (e.erGain, n, snap);
    tailNorm.setTarget (e.tailNorm, n, snap);
    tiltTrim.setTarget (detail::dbToGain (e.wetTiltTrimDb), n, snap);
    dryAir.setTarget (e.dryAirAmount, n, snap);
}

void Engine::process (const float* inL, const float* inR, float* outL, float* outR, int numSamples)
{
    DenormalGuard guard;

    if (firstBlock)
    {
        smoothed = target;
        updateSettings (true);
        firstBlock = false;
    }

    int pos = 0;
    while (pos < numSamples)
    {
        const int n = std::min (kSubBlock, numSamples - pos);
        updateSettings (false);
        processSubBlock (inL + pos, inR + pos, outL + pos, outR + pos, n);
        pos += n;
    }
}

void Engine::processSubBlock (const float* inL, const float* inR, float* outL, float* outR, int n)
{
    const auto& e = settings;
    const float sPerMs = fsF * 0.001f;

    // ---- Motion modulators, advanced once per sub-block and ramped per sample ---------
    // Delay modulation: each line follows its own smooth random curve. Subtracting the mean
    // across the lines balances them: whenever some lines glide sharp, others glide flat by
    // the same amount, so the tail spreads into a chorus-like cloud around the true pitch
    // instead of the whole sound wobbling up and down like a vibrato.
    // The offset is scaled and clipped to -1..+1, so the modulation depth * (1 + offset) stays
    // within 0 .. 2 x depth. The clip is reached in fewer than 1 in 1000 sub-blocks.
    const float step = e.modRateHz * (float) n / fsF;
    float r[kLines], mean = 0.0f;
    for (int i = 0; i < kLines; ++i)
    {
        r[i] = delayMod[i].advance (step * delayModRate[i], rng);
        mean += r[i];
    }
    mean /= (float) kLines;
    for (int i = 0; i < kLines; ++i)
        lineMod[i].setTarget (std::clamp (0.8f * (r[i] - mean), -1.0f, 1.0f), n, snapMotion);

    // Swirl: rotation angle per line pair, also smooth random. Ramping cos and sin linearly
    // between sub-blocks keeps their combined length <= 1, so the rotation can only ever lose
    // a hair of energy, never add it: the loop stays stable however fast Motion moves.
    const float swirlStep = e.swirlRateHz * (float) n / fsF;
    for (int p = 0; p < kSwirlPairs; ++p)
    {
        const float a = e.swirlRad * swirlMod[p].advance (swirlStep * swirlRate[p], rng);
        swirlCos[p].setTarget (std::cos (a), n, snapMotion);
        swirlSin[p].setTarget (std::sin (a), n, snapMotion);
    }
    snapMotion = false;

    float x[kLines], y[kLines];

    for (int s = 0; s < n; ++s)
    {
        const float in[2] = { inL[s], inR[s] };

        // ---- Pre-delay -------------------------------------------------------------
        const float pd = preDelaySamples.next();
        float pre[2];
        for (int c = 0; c < 2; ++c)
        {
            preDelay[c].push (in[c]);
            pre[c] = preDelay[c].read (pd);
        }

        // ---- Early reflections -----------------------------------------------------
        const float win = erWindowSamples.next();
        const float dScale = diffuserScale.next();
        float er[2];
        for (int c = 0; c < 2; ++c)
        {
            // Slight cross-feed so each side hears the whole source.
            erLine[c].push (0.75f * pre[c] + 0.25f * pre[1 - c]);
            float acc = 0.0f;
            for (int k = 0; k < kErTaps; ++k)
                acc += erTapGain[c][k].next() * erLine[c].read (erFrac[c][k] * win);
            for (int k = 0; k < 2; ++k)
                acc = erDiffuser[c][k].process (acc, kErDiffuserMs[c][k] * sPerMs, e.erDiffusion);
            for (int k = 0; k < kErMistDiffusers; ++k)
                acc = erMistDiffuser[c][k].process (acc, erMistLen[c][k].next(), kErMistGain * e.mistSmear);
            er[c] = erTone[c].process (acc);
        }

        // ---- Input diffuser --------------------------------------------------------
        float dif[2];
        for (int c = 0; c < 2; ++c)
        {
            float v = pre[c];
            for (int k = 0; k < kDiffusers; ++k)
                v = diffuser[c][k].process (v, kDiffuserMs[c][k] * sPerMs * dScale, e.diffusion);
            for (int k = 0; k < kMistDiffusers; ++k)
                v = mistDiffuser[c][k].process (v, mistLen[c][k].next(), e.diffusion * e.mistSmear);
            dif[c] = v;
        }

        // ---- FDN -------------------------------------------------------------------
        const float depth = modDepth.next();
        for (int i = 0; i < kLines; ++i)
        {
            const float mod = depth * (1.0f + lineMod[i].next());
            x[i] = lines[i].read (lineLength[i].next() + mod);
            y[i] = absorb[i].process (x[i]) * lineGain[i].next();
        }

        float tail[2] = { 0.0f, 0.0f };
        for (int i = 0; i < kLines; ++i)
        {
            tail[0] += kWalsh.outL[i] * y[i];
            tail[1] += kWalsh.outR[i] * y[i];
        }
        tail[0] *= 0.25f;
        tail[1] *= 0.25f;

        // Swirl: rotate line i against line kLines-1-i. These pairs are not among the
        // butterfly's own pairs, so the rotation genuinely reshuffles the network.
        for (int p = 0; p < kSwirlPairs; ++p)
        {
            const float c = swirlCos[p].next(), sn = swirlSin[p].next();
            const float a = y[p], b = y[kLines - 1 - p];
            y[p]              = c * a - sn * b;
            y[kLines - 1 - p] = sn * a + c * b;
        }

        // Variable-angle butterfly network: orthogonal for every angle.
        for (int h = 1; h < kLines; h <<= 1)
            for (int j = 0; j < kLines; j += h << 1)
                for (int k = j; k < j + h; ++k)
                {
                    const float a = y[k], b = y[k + h];
                    y[k]     = cosA * a + sinA * b;
                    y[k + h] = sinA * a - cosA * b;
                }

        for (int i = 0; i < kLines; ++i)
            lines[i].push (y[i] + 0.25f * (dif[0] + kWalsh.inR[i] * dif[1]));

        // ---- Output ----------------------------------------------------------------
        const float tn = tailNorm.next(), eg = erGain.next(), wg = wetGain.next() * tiltTrim.next();
        const float dg = dryGain.next(), air = dryAir.next();
        float out[2];
        for (int c = 0; c < 2; ++c)
        {
            float wet = tail[c] * tn + er[c] * eg;
            wet = wetHighShelf[c].process (wetShelf[c].process (wetLowCut[c].process (wet))) * wg;
            const float lp = dryLp[c].process (in[c]);
            const float dry = in[c] + air * (lp - in[c]);
            out[c] = dry * dg + wet;
        }
        outL[s] = out[0];
        outR[s] = out[1];
    }
}

} // namespace fiverb
