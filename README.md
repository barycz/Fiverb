# fiverb — reverb in five dimensions

![The Fiverb interface: five sliders, each between two extremes, with the "Late Chapel" preset loaded](docs/screenshot.png)

Fiverb is an attempt at a new, more artistic way to design reverb. Instead of setting technical
parameters (filter frequencies, pre-delays, diffusion amounts) you **describe the space around
you**. Each of the five controls sits between two opposite extremes a listener would recognise:

| Dimension | From → To            | What you hear                                              |
|-----------|----------------------|------------------------------------------------------------|
| Space     | Closet → Cathedral   | How big the room is and how long the sound hangs in the air |
| Surface   | Velvet → Glass       | What the walls are made of: dark and warm, or bright and cold |
| Distance  | Near → Far           | Where you stand: whispered in your ear, or the back row     |
| Texture   | Mist → Gravel        | A seamless cloud, or a grainy tail with echoes you can pick out |
| Motion    | Frozen → Breathing   | Perfectly still, or a tail that slowly drifts and swirls    |

Two rules for the whole project:

1. **Every setting sounds good.** Any combination of the five should be usable on a real mix.
2. **Controls keep their promise.** Each slider does what its words say, and nothing else.
   This is checked by measurement, not by ear alone (see *Tests*).

## Build (Windows, Visual Studio)

Requirements: Visual Studio 2022 or newer (tested with 2022 and 2026) with *Desktop development
with C++*, CMake ≥ 3.22 (bundled with VS), Git. JUCE 8 is downloaded automatically on the first
configure.

```powershell
cd D:\Projects\Fiverb
cmake -B build -A x64
cmake --build build --config Release --target Fiverb_VST3 Fiverb_Standalone
```

CMake uses the newest Visual Studio it finds. To pick a specific one, add `-G` to the first
command, e.g. `-G "Visual Studio 17 2022"` or `-G "Visual Studio 18 2026"` (the 2026 generator
needs a CMake recent enough to know it, such as the one bundled with VS 2026).

Outputs:

- VST3: `build\Fiverb_artefacts\Release\VST3\Fiverb.vst3` — copy it to
  `C:\Program Files\Common Files\VST3\` and rescan in your DAW.
- Standalone app: `build\Fiverb_artefacts\Release\Standalone\Fiverb.exe`

The window shows which build you are running under the tagline: the version from
`CMakeLists.txt` and the git commit it was built from, e.g. `v0.1.0 · f4c1e30`. A build with
uncommitted changes adds `-dirty`. The commit is read again on every build.

You can also just open the folder in Visual Studio (*File → Open → Folder*) and let it pick up
`CMakeLists.txt`.

## Project layout

```
source/
  dsp/Dimensions.h      the five dimensions → technical engine settings (the creative core)
  dsp/FiverbEngine.*    the reverb: pre-delay, early reflections, diffuser, 16-line FDN
  dsp/DspBlocks.h       delay lines, allpasses, filters
  PluginProcessor.*     JUCE wrapper: parameters, presets, bypass, state
  PluginEditor.*        the interface: five sliders with icons, presets, the room in words
  Presets.h             factory presets (places, not settings)
  ui/Icons.h            the ten extreme icons (SVG)
tests/
  render.cpp            offline renderer (no host needed)
  measure.py            checks that every control does what it promises
cmake/
  GitInfo.cmake         writes the git commit into the build, for the interface
docs/
  screenshot.png        the interface, as shown above
```

The engine has no JUCE dependency. All the "what does Velvet mean in Hz" decisions live in one
function, `mapDimensions()` in `source/dsp/Dimensions.h` — that is the file to tune.

## How the engine works

- **Space** scales the delay network (room size), the decay time (0.2 s → 19 s), the spread of the
  early reflections and the base pre-delay. The upper half of the range keeps growing past a
  classic cathedral into an enormous stone space; the lower half is one plain exponential curve.
  Loudness is normalised so a bigger room feels bigger without jumping out in level.
- **Surface** sets frequency-dependent absorption inside the feedback loop (high frequencies die
  faster on velvet), plus a warm low shelf on the reverb towards Velvet. Past the middle towards
  Glass, the whole tail tilts: a low-cut and a low shelf thin out the lows, a high shelf opens the
  top, and a matching trim keeps the brighter tail from also getting louder. The mid-range decay
  time is held constant, so Surface changes colour, not length.
- **Distance** balances dry against reverb, shortens the pre-delay as you move away, shifts the
  early/late balance and adds a little air loss to the dry sound.
- **Texture** controls diffusion and, uniquely, the mixing angle of the feedback network: a fully
  dense Hadamard mix for Mist, a sparse rotation for Gravel. Every angle is orthogonal, so the
  reverb is stable at any setting. Towards Mist, extra diffusion stages smear the individual
  early reflections and the first echoes into one smooth swell, so no single reflection clicks
  out of the onset; they fade away towards Gravel, which keeps its distinct echoes.
- **Motion** moves the tail in two ways, both smooth random curves (a regular LFO reads as
  vibrato). The delay lines drift slowly out of tune, balanced across all 16 so the tail as a whole
  never goes sharp or flat: it blooms into a chorus around the true pitch. And *swirl*, a rotation
  inside the mixing network, keeps changing which lines feed which; it moves level rather than
  pitch, so it carries most of the motion towards Breathing without any wobble. A tiny floor of
  movement at Frozen prevents metallic ringing without being audible as pitch movement.

Honest coupling: a bigger space is a little darker (air absorption) and puts you a little farther
away, as real halls do.

## Tests

```powershell
cmake --build build --config Release --target fiverb_render
python tests\measure.py build\Release\fiverb_render.exe
```

(`pip install numpy scipy` first.) The script renders impulse responses and test signals and
checks, for each dimension, that the property it promises changes monotonically and audibly:
RT60 for Space, spectral centroid and HF/LF decay ratio for Surface, direct-to-reverb ratio and
pre-delay for Distance, echo density for Texture (and that Mist is smooth from the very first
reflection: no single click sticks out of the onset), movement (frequency spread of a steady tone) for
Motion, and that Motion moves without vibrato: tracked over half-second windows, the tone's pitch
must not sway by more than 35% of its spread (a plain vibrato scores about 100%). It also checks
all 16 extreme corners (at maximum distance) for stability, full-automation stress for clicks, and
sample-rate independence.

Current results (48 kHz):

| Check | Closet/Velvet/Near/Mist/Frozen → … → Cathedral/Glass/Far/Gravel/Breathing |
|---|---|
| RT60 (s) | 0.17 · 0.36 · 0.94 · 2.9 · 14.8 |
| Tail brightness (Hz) | 942 · 3450 · 4460 · 5330 · 6520 |
| Direct-to-reverb (dB) | 21 · 15.5 · 9.7 · 3.5 · −3.1 |
| Echo density | 1.01 · 0.91 · 0.78 · 0.63 · 0.42 |
| Onset grain at Mist, noise = 3 (Space 25%, 50%, 80%) | 3.01 · 3.05 · 3.08 |
| Movement (Hz on a 1 kHz tone) | 0.14 · 0.78 · 1.2 · 3.5 · 7.0 |
| Slow pitch drift ÷ movement (Motion 75%, 100%) | 0.31 · 0.14 |

## Parameters for automation

Stable IDs (never rename): `space`, `surface`, `distance`, `texture`, `motion` (0–100),
`wetOnly` (send mode: no dry signal), `bypass`. Hosts display values with words, e.g.
`78 · Cathedral`.
