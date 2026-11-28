# VOX 44

Pitch + Formant + Mix. Three knobs (plus a Link switch) for vocals. AU (Logic), VST3 (Ableton), Standalone.

| Knob | Range | What it does |
|---|---|---|
| **Pitch** | ±12 st | Moves the note. The vowel/voice character stays put (formants preserved). |
| **Formant** | ±12 st | Moves the vocal tract: up = smaller/younger/chipmunk, down = bigger/darker. Independent of pitch. |
| **Mix** | 0–100 % | Dry/wet. Dry is delay-compensated, so no comb filtering. |
| **Link** | on/off | Formant follows the pitch knob (natural "sped-up tape" voice). |

Double-click a knob to reset it. Click the number to type a value (e.g. `-3.5`).

## Build (macOS)

```bash
cd vox44
cmake -B build -G Xcode          # downloads JUCE 8.0.4 the first time
cmake --build build --config Release
```

The AU and VST3 are copied automatically to `~/Library/Audio/Plug-Ins/Components` and `~/Library/Audio/Plug-Ins/VST3`.

- Logic: if it doesn't show up, run `killall -9 AudioComponentRegistrar`, reopen Logic, and optionally validate with `auval -v aufx Vx44 Lstr`.
- Already have a JUCE checkout (e.g. from SMASH 44)? Add `-DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE` to the configure line.

## Notes

- **Latency:** 2048 samples (~46 ms @ 44.1 kHz). It is reported to the host, so Logic/Ableton compensate automatically. For live monitoring, bounce/record dry and process afterwards.
- Built for **single voices**. Stereo input is processed per channel.
- Test it on a voice, not a pure sine: a lone sine is its own "formant", so formant-preserving pitch shifts of an octave or more attenuate it.
- Extreme settings (±12 on both, loud input) are limited by a soft limiter on the wet path.

## How it works

`Source/FormantPitchShifter.h` has no JUCE dependency: 2048-pt STFT, 75 % overlap, cepstral "true envelope" to separate the voice's formants from its harmonics, peak-locked phase vocoder to shift the harmonics, and an envelope warp for the formant control. Tuning constants (`kEnvelopeIterations`, lifter limits, voiced threshold) sit at the top of that file.

`Tests/shifter_cli.cpp` runs the engine offline on raw float files:
`g++ -O2 -std=c++17 Tests/shifter_cli.cpp -o shifter_cli && ./shifter_cli in.f32 out.f32 44100 5 0`
