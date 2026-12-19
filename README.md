# Basser

A bass processor for finished basses (808s, reese, neuro, wave, grime, Serum patches with FX on). It splits the bass
into sub, body and top, and works on each in the right order:

- **Sub:** follows the pitch, rebuilds the sub as a clean phase-locked sine *only where it is muddy*, tops up
  harmonics toward a reference profile *only where they are missing*, Steady, Gate, kick Duck (sidechain), mono/width.
- **Body:** Drive (Warm, Tube, Clip, Fold, Fuzz, Rectify; the sub stays clean), OTT-style Squash, width.
- **Top:** Fizz (tame or excite).
- **Output:** Glue, Clip (CLPN's curve) to a ceiling.
- **Listen + Fix:** records about 8 s of your bass, measures it against one of the reference tracks and sets Basser
  to match it, checking the result by rendering the recording through Basser.

Harmonic profiles and Listen targets were measured from the user's reference tracks (Imaabs, B E N N, the Dirty K
remix of LJC, Intersecta, Noah B).

## Layout
- `engine/` portable DSP (no JUCE): `BasserEngine.h`, `ParamTable.h`, `Presets.h`, `Listen.h`
- `Source/` the JUCE plugin; `Tests/` headless tests; `tools/check.cpp` engine checks; `tools/render.cpp` offline
  renderer (`levels`, `change`, `fix`, `one`)

## Install
Download the artifact from the latest Actions run, close FL Studio, and copy `Basser.vst3` to
`C:\Program Files\Common Files\VST3\`.
