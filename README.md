# VOX Effects (WOLLER): v1.6.6

Drop in a vocal, set its key, switch on any mix of 24 effects, press **Generate**, preview it, then drag the processed vocal straight into Ableton or save it to your User Library.

![VOX Effects](screenshot.png)

**Window size:** the plugin opens at 80% so it fits a laptop screen. Use the **SIZE** menu in the header (60–100%) or drag the bottom-right corner; everything scales together and the size is remembered with your set.

## How to use it

1. Put **VOX Effects** on an audio track (**Plug-Ins → WOLLER → VOX Effects**). The track's own audio passes through untouched.
2. Drag a vocal onto the **SOURCE** box (from Ableton or Finder), or click **BROWSE**. It accepts WAV, AIFF, FLAC, MP3 or OGG, up to 60 seconds.
   **PLAY SOURCE** plays the original sample dry, with no effects (just the highlight, if you've made one). With LOOP on it loops, so you can fine-tune the highlight while listening.
3. Pick a **LENGTH**: Original, 1/2 bar, 1 bar, 2 bars, 4 bars or 8 bars.
4. Optional: set the **KEY** (next to GENERATE) to shift the whole vocal −12 to +12 semitones. **NATURAL VOICE** (on by default) keeps the singer's character so it doesn't go chipmunk or monster. **NOTE** shows the main note the plugin hears and where it lands after the shift, for example `E3 -> G3`. On a single word that's a guide, not a guarantee.
5. **Click the light** on an effect to switch it on. **Click its name** to show its settings. Effects stack, and any mix works.
6. Press **GENERATE**. After that, the result updates by itself whenever you change something. It renders in the background, so the window never freezes, and the result box shows RENDERING... while it works. Press GENERATE again for a new variation (a new Shuffle order and new Stutter hits).
7. **PREVIEW** plays the result once. **Click anywhere on the RESULT** to jump straight to that spot (it starts playing if it was stopped); with LOOP on it plays to the end, then loops from the start as usual. Click-and-drag still drags the file out. Switch on **LOOP** and it plays round and round; every change you make swaps in at the same spot with a tiny crossfade, so you hear edits live without pressing play again. Playback goes through the track. **SAVE** writes a WAV to your User Library. Drag **DRAG TO ABLETON** (or the result waveform) onto a track.

The plugin reads Ableton's tempo, so chops and the Lead In always fit your project. If you change the tempo, the result re-renders.

## The 24 effects (they always run in this order)

**Trim → Key → Freeze Riser → Stretch → Chop → Shuffle → Speed → Reverse → Freeze → Pitch → Formant → Harmony → Stutter → Gate → Robot → Overdrive → Telephone → Shatter → Delay → Auto Pan → Pre Stutter → Lead In → Tape Stop → Lead Out → Tail Out → *OTT***

| Effect | What it does | Settings |
|---|---|---|
| **Trim** | Cuts silence from the start and end of the root sample, before anything else. On by default. | Start, End, Start Sensitivity, Fade |
| **Freeze Riser** | Turns a phrase into a build-up. **Highlight** the part to build from on the SOURCE waveform (drag across it, drag the red handles to adjust, double-click to clear; with no highlight it uses the whole vocal). With **Include Phrase** on (default), the vocal plays as sung up to the end of the highlight, then the build runs for its **full Riser Length after the phrase**, so an 8-bar phrase stays 8 bars and the build is added after it. The build is stretched by less than a bar so the whole segment ends on a bar line. The LENGTH buttons at the top don't apply. In **Smooth** mode (default), the highlighted word repeats, then every repeat gets a little shorter and a little sooner (pumpin, pumpi, pump, pum, pu, u), melting into the frozen vowel, which fades in under the last beat. The pitch glides up continuously across the whole build. **Steps** keeps hard stage changes; **Accelerating** speeds up smoothly but switches stages. **Blend** gives the repeats a short room tail so they run into each other. **Word** sets how long the full word repeats before it starts melting; **Freeze Point** sets when the freeze takes over. **Ending:** Cut (dead stop on the bar line), Fade, or Cut + Splash (a short reverb/echo burst ringing about a beat into the drop). Sound effects and OTT apply to the phrase and the build. Length/Stretch/Chop/Shuffle/Speed are greyed out while it's on. The highlight is saved with your set but not in recipes. | Riser Length (1–32 bars, default 8), Include Phrase, Word, Freeze Point, Pitch Rise (default +12), Rise Curve, Grid (Smooth / Steps / Accelerating), Blend, Build, Filter Sweep, Ending |
| **Stretch** | Makes the vocal longer (or shorter). **Fit to Length** fills the LENGTH exactly; **Amount** stretches ×1.5 to ×8. It runs before Chop, so you can stretch first and then chop the slow version. | Mode, Amount, Style (Clean / Tape / Ambient), Smoothness |
| **Chop** | Equal time slices, each repeated to fill the Length (h,h,h,h e,e,e,e …). | 1/4, 1/8, 1/16, 1/32 |
| **Shuffle** | Mixes up the slice order. Each Generate gives a new order. | Amount |
| **Speed** | Half (twice as long), or Double / Triple / Quad (the pattern plays 2 / 3 / 4 times in the same length). | Speed, Style (keep pitch / tape) |
| **Reverse** | Each slice backwards, or the whole result. | Each slice / Whole |
| **Freeze** | Holds one tiny moment of the vocal as a long drone. | Position, Smoothness, Mix |
| **Pitch** | Up or down in key, same length. Step makes each repeat climb (needs Chop). | Semitones, Step |
| **Formant** | Changes the character of the voice, never the key. **Type:** Manual (just the Shift knob, as before), **Male to Female** (formants up, brighter and a little breathier; adds an octave up only if the voice is too deep to pass as female), **Female to Male** (the opposite, an octave down only if needed), **Child**, **Giant**, **Chipmunk**, **Whisper** (keeps the words, removes the pitch), **Alien** (metallic shimmer), **Elder** (a slight shaky wobble, breathier), **Demon** (an octave down, dark and gritty). Any pitch move is a whole octave, so the key never changes. **Strength** sets how far it goes; **Fine** nudges the formants up or down. | Type, Strength (default 70%), Shift (Manual), Fine |
| **Harmony** | Adds an octave up/down, a fifth, or all three. | Layers, Mix |
| **Stutter** | Quick retriggers. Ramp adds a roll into the end. | Rate, Amount, Ramp |
| **Gate** | Rhythmic volume chops, locked to the beat. | Pattern, Depth |
| **Robot** | Metallic, vocoder-like tone. | Tone, Mix |
| **Overdrive** | Like Ableton's Overdrive: the vocal is band-pass filtered, then driven into warm distortion. Defaults: 1.96 kHz, width 3.16, Drive 41%, Tone 50%, Dynamics 21%, Dry/Wet 100%. | Freq, Width, Drive, Tone, Dynamics, Dry/Wet |
| **Telephone** | Phone, radio or PA speaker. Landline is the classic thin sound, Cell is crunchy with dropouts, Walkie-talkie is harsh with a squelch at the start and end, and Old radio is warm and muffled with crackle. **Airline PA** is a pilot's cabin announcement: a close handset mic levelled flat by heavy compression, small boxy ceiling speakers, the voice arriving from several speakers along the cabin, a tight metal-tube reflection, and engine drone plus air hiss (Noise sets how much). **Airport Terminal** is a gate announcement: the same PA in a big echoey hall with distant crowd murmur. **Chime** adds the two-tone "ding-dong": Before (ding 2 beats and dong 1 beat before the vocal; the vocal moves to a bar line) or Before + After (again once the announcement ends; the file ends on a bar line). | Type, Drive, Noise, Mix, Chime |
| **Shatter** | Distortion, bitcrush, a megaphone filter and a huge reverb/delay (the Crystal Castles–style sound). | Amount, Crush, Space, Mix |
| **Delay** | Like Ableton's Delay, with times in 16th notes. The echoes ring out past the end of the vocal; the file gets longer by however long the repeats take to die away (rounded up to whole beats, max 8 bars). Defaults: L/R 2 (1/8), Link on, Offset 0%, Feedback 50%, Filter on at 1.06 kHz with width 2.51, Ping Pong off, Dry/Wet 25%. | Left, Right, Link, L/R Offset, Feedback, Filter, Freq, Width, Ping Pong, Dry/Wet |
| **Auto Pan** | Like Auto Pan Legacy, synced to the tempo. At Phase 0° both sides move together, so it acts as a rhythmic volume pulse; set Phase to 180° for real left/right panning. Defaults: Amount 78.6%, Rate 1/4, Phase 0°, Offset 0°, Shape 36.5%, Saw Down, Invert on. | Amount, Rate, Phase, Offset, Shape, Waveform, Invert |
| **Pre Stutter** | Stutters the first piece of the word before the full word plays ("ro · rororo · rock"). The settings title shows the pattern live as you turn **Variance** (1–11, see below). The full word lands on a bar line, and a Lead In swell can rise underneath the stutters. | Variance, Rate, Piece Size (Auto finds the end of the first sound), Build, Gap Before Word, Pitch Rise |
| **Lead In** | Swell (reverse reverb), Roll, or Both into the vocal, built from the processed vocal. It always snaps to the vocal's first transient, so there's no gap. | Style, Length, Reverb Size, Rise Curve, Source Size |
| **Tape Stop** | Slows down and drops in pitch at the end. | Length, Curve |
| **Lead Out** | The mirror of Lead In, after the vocal. **Swell:** the last sound washes away into a big reverb. **Roll:** the last piece repeats slower and slower as it fades. **Both** layers them. The file always ends on a bar line, and the end fades fully to silence. With Tail Out on as well, both start together at the end of the vocal. | Style, Length, Reverb Size, Fall Curve, Source Size |
| **Tail Out** | Echo or reverb ringing out after the vocal. It adds 1 beat to 4 bars and always fades fully to silence. **Last word** throws only the final word or slice into the echo, like a DJ echo-out; **Whole vocal** puts it on everything. | Style, Tail Length, Echo Time, Feedback, Size, Darken, Feed |

**Pre Stutter Variance** (· = a one-step gap):

| | Pattern | | Pattern |
|---|---|---|---|
| 1 | ro · rock | 7 | rororo · rororo · rock |
| 2 | roro · rock | 8 | ro · rororo · rororo · rock |
| 3 | rororo · rock | 9 | roro · rororo · rorororo · rock |
| 4 | ro · rororo · rock | 10 | ro · roro · rororo · rorororo · rock |
| 5 | roro · rororo · rock | 11 | ro · roro · rororo · fast 1/32 roll · rock |
| 6 | ro · roro · rororo · rock | | |

**Lead In, Pre Stutter and bar lines:** the space in front of the vocal is always padded to whole bars, so the vocal hits exactly on a bar line. The white **VOCAL** line on the result shows where, and the file name says it too, for example `hello_VOX_shatter-leadin_vocal-at-bar3.wav`. In Ableton, drop the clip that many bars before where the vocal should land.

**Key (source row):** when you load a vocal, VOX detects its key and shows it as **ORIGINAL KEY**, with how sure it is (likely / unclear / few notes). If it's wrong, pick the right key from that menu. **NEW KEY** moves the whole vocal to another key by the shortest move (shown next to each key, e.g. *A minor (+5)*); leave it on *Same key* and nothing changes. A pitch shift keeps a vocal's mode, so a minor vocal heading for a major key goes to that key's relative minor (same notes). NEW KEY adds to the bottom KEY −/+ (which stays as a free semitone shift for effects), and NATURAL VOICE applies to both. Both menus are saved with your set, not in recipes. Example: a male vocal detected in **E minor** → NEW KEY **A minor**, then FORMANT **Male to Female** = a female vocal in A.

**Trim IN / OUT markers:** with Trim on, the source shows an **IN** and an **OUT** marker (flags along the bottom edge). Trim places them automatically, exactly as before (grey). **Drag** either one to set your own point; it turns white and stays where you put it. **Double-click** a marker to remove the trim on that side (it jumps to the edge of the sample, so nothing is cut there). **Option-click** a marker to make it automatic again. Loading a new vocal resets both to automatic. The markers are saved with your set, not in recipes.

**Start Sensitivity** goes from −70 dB to −3 dB, measured against the loudest part of the vocal. A number closer to 0 cuts more: around −45 dB removes only silence, around −20 dB removes quiet room noise, and −12 dB to −3 dB removes loud breaths or noise in front of the vocal. At those high settings, soft starts like "h" or "s" can get cut too, so watch the greyed-out area on the source waveform while you turn it. The knob only affects the start. The End trim uses its own gentle setting that removes true silence only, so the fading tail of the last word is always kept.

**OTT** (next to KEY) is "over the top" three-band upward and downward compression: it squashes the loud parts and pulls up quiet details, reverb tails and echoes, for a dense, bright, in-your-face sound. It runs last, after every effect. **Depth** (default 100%) blends it with the uncompressed sound; 20–50% is a common subtler setting.

**Resetting settings:** a small ↺ appears next to any setting you've changed; click it to put that one setting back to default (double-clicking a knob does the same). The **RESET** button on an effect's settings panel puts all of that effect's settings back to default (it stays switched on, and other effects aren't touched).

**Reset All** switches every effect off and returns every setting to its default. Your vocal stays loaded.

## Recipes

A recipe saves which effects are on, all their settings, the Length and the Key. It doesn't save audio, so a recipe works on any vocal. Use **SAVE RECIPE** to save one and the **RECIPES** menu to load one. Recipes are stored in `~/Music/WOLLER/VOX Effects/Recipes`, so they show up in every project.

Starter recipes: **Crystal Riser**, **Glitch Hello**, **Backwards Ghost**, **Tape Drop** and **Ableton Chain** (Overdrive + Delay + Auto Pan at the Ableton settings above).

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

- **v1.6.6:** Much more accurate formant engine ("true envelope"): the voice's resonances are traced precisely and moved by the right amount, the same on both channels, and the fundamental is protected so voices keep their body. Male to Female retuned on a real vocal (resonances +15–20%, stronger fundamental, gentler brightness); octave voice types shape the resonances before the octave move. Formant Manual's default Shift is now −3 (the accurate engine makes −5 very strong). Whisper keeps its level. New ↺ reset next to every changed setting, and a RESET button per effect. GitHub build now runs on Intel Macs (macos-15-intel) to avoid the Apple Silicon queue; the plugin is still universal.
- **v1.6.5:** Key detection (ORIGINAL KEY) and NEW KEY in the source row. Formant upgraded with voice types: Male to Female, Female to Male, Child, Giant, Chipmunk, Whisper, Alien, Elder, Demon (plus Manual), with Strength and Fine.
- **v1.6.4:** Click anywhere on the RESULT to jump playback there. Trim IN / OUT markers on the source: drag to set your own points, double-click to remove the trim on that side, Option-click for automatic.
- **v1.6.3:** New Telephone types Airline PA and Airport Terminal, and a Chime option (Off / Before / Before + After) with the two-tone "ding-dong".
- **v1.6.2:** Fix: the window was too tall for laptop screens (PREVIEW, LOOP, SAVE and DRAG went off screen). The interface now scales: opens at 80%, SIZE menu 60–100%, resizable corner, size saved with the set.
- **v1.6.1:** Freeze Riser: Include Phrase (the phrase plays first, then the full-length build; LENGTH no longer applies), 32-bar option, new Smooth mode (repeats shrink and speed up gradually, freeze fades in, continuous pitch glide) and Blend knob. New PLAY SOURCE button (dry, plays the highlight, loops with LOOP). Settings panel shows two rows when an effect has many controls.
- **v1.6.0:** New effect Freeze Riser (word → syllable → sound → freeze build-up with rising pitch), built from a highlight you drag on the source waveform. Endings: Cut, Fade, Cut + Splash.
- **v1.5.0:** New effect Lead Out (Swell, Roll or Both after the vocal, the mirror of Lead In). New OTT button with Depth, running last. New LOOP button: playback repeats and live changes swap in seamlessly.
- **v1.4.0:** New effects Overdrive, Delay (rings out past the end) and Auto Pan, modelled on Ableton's Overdrive, Delay and Auto Pan Legacy, with the same controls and matching defaults. New starter recipe Ableton Chain. Frequency knobs show Hz/kHz. The effects grid is now 6 × 4.
- **v1.3.1:** Fix: raising Trim sensitivity no longer shaves off the end of the vocal. The knob (now called Start Sensitivity) only moves the start, and the end only removes true silence. Original length now rounds up to the next 1/16 note and never cuts the vocal. Tail Out "Last word" now picks the last chop slice you can hear.
- **v1.3.0:** New effect Pre Stutter, with 11 Variance patterns, Rate, Auto piece detection, Build, Gap Before Word and Pitch Rise. The effects grid is now 7 × 3.
- **v1.2.0:** New effects Stretch, Telephone and Tail Out. Half/Dbl became Speed, with Triple and Quad added. A KEY control with Natural voice and note display sits next to Generate. Smoother pitch and time processing (WSOLA) for Key, Pitch, Harmony, Stretch and Speed. Rendering moved to a background thread. The effects grid is now 6 × 3.
- **v1.1.0:** Trim sensitivity now goes up to −3 dB (it was −20 dB), so loud breaths and noise before the vocal can be removed. Added the 8 bars length. The version number now shows next to WOLLER.
- **v1.0.0:** First release with 15 effects, recipes, Save and drag-out.

## Licence note

Built with JUCE (AGPLv3 or JUCE's commercial licences). It's fine for personal use; check JUCE's licence before selling it.
