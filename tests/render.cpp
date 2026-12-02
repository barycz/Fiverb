// Offline renderer for testing the Fiverb engine without a host.
// Usage: fiverb_render <space> <surface> <distance> <texture> <motion> <wetOnly 0|1>
//                      <seconds> <impulse|sine|noise|sweep> <sampleRate> <out.f32>
// Writes interleaved stereo float32. "sweep" renders an impulse while Space sweeps 0..1,
// to check for clicks and instability during automation.

#include "../source/dsp/FiverbEngine.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

int main (int argc, char** argv)
{
    if (argc < 11) { std::fprintf (stderr, "bad args\n"); return 1; }

    fiverb::Dimensions d;
    d.space = (float) std::atof (argv[1]);
    d.surface = (float) std::atof (argv[2]);
    d.distance = (float) std::atof (argv[3]);
    d.texture = (float) std::atof (argv[4]);
    d.motion = (float) std::atof (argv[5]);
    const bool wetOnly = std::atoi (argv[6]) != 0;
    const double seconds = std::atof (argv[7]);
    const char* sig = argv[8];
    const double fs = std::atof (argv[9]);

    const int block = 256;
    const int total = (int) (seconds * fs);
    std::vector<float> L (total, 0.0f), R (total, 0.0f);

    if (! std::strcmp (sig, "impulse") || ! std::strcmp (sig, "sweep")) { L[0] = 1.0f; R[0] = 1.0f; }
    else if (! std::strcmp (sig, "sine"))
    {
        // Continuous 1 kHz tone (steady state reveals any time-variance = modulation).
        for (int i = 0; i < total; ++i)
            L[i] = R[i] = 0.5f * (float) std::sin (2.0 * 3.14159265358979 * 1000.0 * i / fs);
    }
    else if (! std::strcmp (sig, "noise"))
    {
        fiverb::Rng r;
        const int n = (int) (1.0 * fs);
        for (int i = 0; i < n && i < total; ++i) { L[i] = 0.3f * r.next(); R[i] = 0.3f * r.next(); }
    }

    fiverb::Engine eng;
    eng.prepare (fs, block);
    eng.setWetOnly (wetOnly);
    eng.setDimensions (d);

    const bool sweep = ! std::strcmp (sig, "sweep");
    if (sweep) { L[0] = R[0] = 0.0f; }

    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min (block, total - pos);
        if (sweep)
        {
            // Low 220 Hz tone with all five dimensions moving. A clean reverb of a low tone has
            // almost no energy above 6 kHz, so any click or zipper noise stands out clearly.
            for (int i = 0; i < n; ++i)
                L[pos + i] = R[pos + i] = 0.3f * (float) std::sin (2.0 * 3.14159265358979 * 220.0 * (pos + i) / fs);
            const double t = (double) pos / total;
            fiverb::Dimensions m;
            m.space    = (float) (0.5 - 0.5 * std::cos (2 * 3.14159 * 2 * t));
            m.surface  = (float) (0.5 - 0.5 * std::cos (2 * 3.14159 * 3 * t));
            m.distance = (float) (0.5 - 0.5 * std::cos (2 * 3.14159 * 5 * t));
            m.texture  = (float) (0.5 - 0.5 * std::cos (2 * 3.14159 * 7 * t));
            m.motion   = (float) (0.5 - 0.5 * std::cos (2 * 3.14159 * 11 * t));
            eng.setDimensions (m);
        }
        eng.process (L.data() + pos, R.data() + pos, L.data() + pos, R.data() + pos, n);
    }

    FILE* f = std::fopen (argv[10], "wb");
    if (! f) return 2;
    for (int i = 0; i < total; ++i) { std::fwrite (&L[i], 4, 1, f); std::fwrite (&R[i], 4, 1, f); }
    std::fclose (f);
    return 0;
}
