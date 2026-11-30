# VOX Effects (WOLLER): v1.1.0

Drop in a vocal, switch on any mix of 15 effects, press **Generate**, preview it, then drag the processed vocal straight into Ableton or save it to your User Library.

![VOX Effects](screenshot.png)

## How to use it

1. Put **VOX Effects** on an audio track (**Plug-Ins → WOLLER → VOX Effects**). The track's own audio passes through untouched.
2. Drag a vocal onto the **SOURCE** box (from Ableton or Finder), or click **BROWSE**. It accepts WAV, AIFF, FLAC, MP3 or OGG, up to 60 seconds.
3. Pick a **LENGTH**: Original, 1/2 bar, 1 bar, 2 bars, 4 bars or 8 bars.
4. **Click the light** on an effect to switch it on. **Click its name** to show its settings. Effects stack, and any mix works.
5. Press **GENERATE**. After that, the result updates by itself whenever you change something. Press GENERATE again for a new variation (a new Shuffle order and new Stutter hits).
6. **PREVIEW** plays the result through the track. **SAVE** writes a WAV to your User Library. Drag **DRAG TO ABLETON** (or the result waveform) onto a track.

The plugin reads Ableton's tempo, so chops and the Lead In always fit your project. If you change the tempo, the result re-renders.

## The 15 effects (they always run in this order)

| # | Effect | What it does | Settings |
|---|---|---|---|
| 1 | **Trim** | Cuts silence from the start and end of the root sample, before anything else. On by default. | Start, End, Sensitivity, Fade |
| 2 | **Chop** | Equal time slices, each repeated to fill the Length (h,h,h,h e,e,e,e …). | 1/4, 1/8, 1/16, 1/32 |
| 3 | **Shuffle** | Mixes up the slice order. Each Generate gives a new order. | Amount |
| 4 | **Half/Dbl** | Half speed (doubles the length) or double speed (plays the pattern twice). | Speed, Style (keep pitch / tape) |
| 5 | **Reverse** | Each slice backwards, or the whole result. | Each slice / Whole |
| 6 | **Freeze** | Holds one tiny moment of the vocal as a long drone. | Position, Smoothness, Mix |
| 7 | **Pitch** | Up or down in key, same length. Step makes each repeat climb (needs Chop). | Semitones, Step |
| 8 | **Formant** | Deeper or squeakier voice without changing the note. | Shift |
| 9 | **Harmony** | Adds an octave up/down, a fifth, or all three. | Layers, Mix |
| 10 | **Stutter** | Quick retriggers. Ramp adds a roll into the end. | Rate, Amount, Ramp |
| 11 | **Gate** | Rhythmic volume chops, locked to the beat. | Pattern, Depth |
| 12 | **Robot** | Metallic, vocoder-like tone. | Tone, Mix |
| 13 | **Shatter** | Distortion, bitcrush, a megaphone filter and a huge reverb/delay (the Crystal Castles–style sound). | Amount, Crush, Space, Mix |
| 14 | **Lead In** | Swell (reverse reverb), Roll, or Both into the vocal, built from the processed vocal. It always snaps to the vocal's first transient, so there's no gap. | Style, Length, Reverb Size, Rise Curve, Source Size |
| 15 | **Tape Stop** | Slows down and drops in pitch at the end. | Length, Curve |

**Lead In and bar lines:** the lead-in is always padded to whole bars, so the vocal hits exactly on a bar line. The white **VOCAL** line on the result shows where, and the file name says it too, for example `hello_VOX_shatter-leadin_vocal-at-bar3.wav`. In Ableton, drop the clip that many bars before where the vocal should land.

**Trim sensitivity** goes from −70 dB to −3 dB, measured against the loudest part of the vocal. A number closer to 0 cuts more: around −45 dB removes only silence, around −20 dB removes quiet room noise, and −12 dB to −3 dB removes loud breaths or noise in front of the vocal. At those high settings, soft starts like "h" or "s" can get cut too, so watch the greyed-out area on the source waveform while you turn it. Sensitivity also applies to the End trim; switch End off if it cuts your tail.

**Reset All** switches every effect off and returns every setting to its default. Your vocal stays loaded.

## Recipes

A recipe saves which effects are on, all their settings and the Length. It doesn't save audio, so a recipe works on any vocal. Use **SAVE RECIPE** to save one and the **RECIPES** menu to load one. Recipes are stored in `~/Music/WOLLER/VOX Effects/Recipes`, so they show up in every project.

Starter recipes: **Crystal Riser**, **Glitch Hello**, **Backwards Ghost** and **Tape Drop**.

## Where files go

- **SAVE** writes to `~/Music/Ableton/User Library/Samples/VOX Effects`, so the file shows up in Ableton's browser under **Places → User Library**. If your User Library is somewhere else, the file goes to `~/Music/WOLLER/VOX Effects/Saved` instead.
- **Dragged files** are written to `~/Music/WOLLER/VOX Effects/Renders`. That's a permanent folder, so Ableton never loses the audio. Ableton's *Collect All and Save* copies them into your project.
- Saved files never overwrite each other: a second save gets `_2` added to the name, and so on.
- Your Ableton set remembers the vocal, every setting and the result.

## Get the Mac plugin (GitHub build)

1. Create a new **private** GitHub repository, for example `VoxEffects`.
2. Upload everything in this folder (`Source`, `Tools`, `CMakeLists.txt`, `README.md`, `screenshot.png`). The hidden `.github` folder often gets skipped by the browser, so add it with **Add file → Create new file**, named `.github/workflows/build.yml`, and paste in the contents of `build.yml`.
3. Open the **Actions** tab and wait for the green check (about 10 minutes).
4. Download **VoxEffects-macOS**, unzip it, then double-click **VoxEffects-VST3-mac.zip**. If the artifact download fails, the same zip is under **Code → Releases**.
5. Move **VOX Effects.vst3** into `~/Library/Audio/Plug-Ins/VST3/`, then run this in Terminal:
   ```
   xattr -cr ~/Library/Audio/Plug-Ins/VST3/"VOX Effects.vst3"
   ```
6. In Ableton, go to **Settings → Plug-Ins**, hold **Option** and click **Rescan**. It appears under **Plug-Ins → WOLLER → VOX Effects**.

The build is universal (Apple Silicon and Intel).

## Build locally

You need CMake 3.22+ and a C++17 compiler (Xcode on a Mac). JUCE downloads automatically.

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

To build the test tool, add `-DVOX_BUILD_TESTS=ON` to the first command. Running `VoxTest out` checks loading, every Length/Chop combination, Lead In landing on the bar line, preview playback, file saving, recipes, Reset All, saving and reopening the set, and sample-rate changes, then saves screenshots. `Tools/EngineTest.cpp` tests the effects engine on its own.

## Version history

- **v1.1.0:** Trim sensitivity now goes up to −3 dB (it was −20 dB), so loud breaths and noise before the vocal can be removed. Added the 8 bars length. The version number now shows next to WOLLER.
- **v1.0.0:** First release with 15 effects, recipes, Save and drag-out.

## Licence note

Built with JUCE (AGPLv3 or JUCE's commercial licences). It's fine for personal use; check JUCE's licence before selling it.
