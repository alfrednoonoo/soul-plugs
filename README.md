# Soul Plugs

Seventeen effects for Windows 10 and 11 (x64, VST3) and macOS 11 or later (Intel and Apple silicon, VST3 and Audio Units), built for personal use and signed off by ear in REAPER. Version **1.7.5**.

| Plugin | What it does |
|---|---|
| Soul Kicker | Low-end enhancer: Boost (one big Freq knob, Wet and Dry) or, new in 1.3.0, Sub, which adds an octave or two below; new in 1.7.1, Duck and clip oversampling |
| Soul Exciter | Parallel high-frequency exciter with clip boost and a mix-back control; new in 1.7.1, Band 2, Punch, High cut and Width |
| Soul Comp | Compressor with a Threshold fader over the input meter, a filtered detector, a sidechain and an output limiter; new in 1.4.0, Character, upward compression, Auto threshold and a detector EQ, which has six bands from 1.7.1, with link modes; new in 1.7.2, a level history on the main page |
| Soul EQ | Up to 24 bands with draggable handles, a live analyzer, dynamic bands and, new in 1.4.0, mid/side per band and Match; new in 1.7.1, a brickwall slope, Character and a band list with groups; new in 1.7.2, spectral dynamics |
| Soul Verb | Convolution reverb built from a chain of modules: impulse file, filters, echo generator, normalize; new in 1.5.0, a built-in IR library, true stereo and Modulate; new in 1.7.1, Attack and Extra width; new in 1.7.2, Freeze and Shimmer |
| Soul Delay | Up to 16 delay taps, each with its own feedback, loop filters, bit crush, width, pan and ping-pong; new in 1.5.0, Tape and BBD character, modulation, diffusion, ducking and swing; new in 1.7.1, LFO shape and stereo phase; new in 1.7.2, reverse and pitch-shifted taps |
| Soul MultiComp | Up to 8 bands of compression behind flat-summing crossovers, with upward compression and, new in 1.5.0, lookahead and mid/side per band; new in 1.7.1, lookahead and a detector EQ in each band, a slope per crossover and a GR history |
| Soul FIR | Spectral processor: drawable EQ, Gate, Compressor, noise Subtract and Convolve, with adaptive noise tracking and, new in 1.6.0, Resonance; new in 1.7.1, a ratio curve and Mid/Side |
| Soul Gate | Gate with a filtered detector, a sidechain and a MIDI trigger output; new in 1.7.1, a Transient detector and Upward mode; new in 1.7.2, up to three bands |
| Soul Limit | New in 1.3.0: true-peak brickwall limiter with lookahead, three styles, Auto release, a loudness meter and dither; new in 1.7.2, up to four bands |
| Soul DS | New in 1.3.0: de-esser with a relative threshold, split or wide cuts, minimum- or linear-phase split filters and a history display; new in 1.7.1, Hiss mode and Reduce |
| Soul DS-Mini | New in 1.3.0: one-knob de-esser with voice and instrument profiles, on the same engine as Soul DS; new in 1.7.1, a Hiss profile |
| Soul Sature | New in 1.3.0: saturator with Tape, Tube, Transistor and Clip curves, even/odd Character, Tone, oversampling and auto gain; new in 1.7.1, Diode and Fold, cuts, Spread and Channels |
| Soul Room | New in 1.3.0: algorithmic reverb from small room to long hall, with Freeze, tempo-synced pre-delay, a send mode and ducking; new in 1.7.1, Low decay, Attack and sidechain ducking; new in 1.7.2, Shimmer |
| Soul TS | New in 1.7.0: transient shaper that turns each hit's attack and sustain up or down, whatever the level, with Pump, a sidechain and a soft clipper |
| Soul Chorus | New in 1.7.0: chorus with five modes (Classic, Ensemble, Dimension, Doubler, Flange), 1 to 6 voices, Tempo sync, Age and ducking |
| Soul Harmony | New in 1.7.4: three extra voices (Soprano, Alto, Tenor) sung from one lead vocal, in key from a scale, from MIDI notes or fixed in semitones, keeping the vowels' colour and the singer's vibrato |

## What's new in 1.7.5

Fixes from a review of every plugin's sound engine. **Projects saved before 1.7.5 keep their sound:** each one keeps the engine it was made with. **A plugin you insert from 1.7.5 on gets the newest engine** and every fix. To give a track in an old project the new sound, save its settings with **+ New**, insert a fresh instance, load the preset into it and remove the old one (copying the old plugin copies its old engine too).

- **For new instances only** (they change the sound a little; each was measured, then blind-tested by ear where it could be heard, on real recordings before it became the default):
  - **Soul Gate** decides on the loudest level of the last 25 ms, so bass notes no longer make it chatter; Hold works in expander mode, and the expander no longer distorts bass.
  - **Soul Comp** and **Soul MultiComp**: with Feedback detection, make-up gain (and Comp's Character Post) no longer moves where compression starts, so a new Comp with Auto make-up compresses less and comes out a few dB louder.
  - **Soul Limit**: moving Lookahead or Style no longer lets a peak through, moving Ceiling no longer bumps the level, and Dither comes after Output and Gain lock.
  - **Soul Delay**, **DS** and **DS-Mini**: Motion's Rate and Random, Character Amount, Ducking's threshold, Threshold, Range and Amount glide instead of stepping when moved or automated.
  - The output **Ceiling** in Soul Delay, DS, Exciter, Gate and Kicker catches true peaks as Soul Limit does, with less latency (64 samples at 48 kHz instead of 104).
  - Detector and output filters switched on after being off start from rest (Comp, Gate, TS, Chorus), and cost nothing while off; Soul Exciter at its defaults uses almost no CPU.
- **For every project** (the sound doesn't change): less CPU in almost every plugin, often 20 to 50 % (Delay's plain taps about half, TS 40 %, EQ's bells 30 to 40 %); a broken input (not a number, or infinite) is read as silence in Kicker, Room, DS and DS-Mini; Delay, Verb and Room tell the host their tail never ends while frozen, and Chorus and Harmony report their tails, so renders keep them; Harmony no longer loses a MIDI note sent in an empty block.

Each plugin's chapter in the manual ends with *New in 1.7.5*, listing its fixes.

## What was new in 1.7.4

- **A new plugin: Soul Harmony.** Three extra voices, Soprano, Alto and Tenor, sung from one lead vocal. Each follows the singer at an interval taken from a key and scale, from MIDI notes you play, or fixed in semitones, and keeps the singer's vibrato and timing; the vowels keep their colour, so a voice a fifth up doesn't sound like a cartoon. A scrolling piano roll shows the sung pitch and each voice. It's made for one voice singing one note at a time.
- **The plugin files are named Soul too:** `Soul Comp.vst3` and `Soul Comp.component` in place of `Fancy Comp.vst3` and `Fancy Comp.component`. Hosts find a plugin by its ID, which hasn't changed, so projects saved with any earlier version still find the plugins and sound exactly as before. Delete the old `Fancy …` files when you install (see "Updating from Fancy Plugs"); the Mac install script does it for you.

## What was new in 1.7.3

The suite is now called **Soul Plugs**. Your DAW lists the plugins as Soul Comp, Soul EQ and so on, by Soul Plugs, and each window's title strip says SOUL. Nothing else changed: the files kept their names (`Fancy Comp.vst3`) until 1.7.4, so this version replaced the old one, projects saved with 1.0 to 1.7.2 load and sound exactly as before, and your user presets are copied to the new `Soul Plugs` folder the first time each plugin opens (see "Updating from Fancy Plugs").

## What was new in 1.7.2

Something new in seven plugins (each plugin's manual has the details):

- **Limit:** up to four bands, each limited on its own before the final limiter, so a loud kick pumps the rest of the mix far less. Two to four bands add 5 ms of latency.
- **Gate:** up to three bands, each opened by its own band of the detector: on a tom mic, the lows open for the tom and the highs stay shut through the cymbals. Bands add no latency.
- **EQ:** spectral dynamics. A dynamic band with SPECTRAL on reacts per frequency inside its shape, so a ringing resonance in a wide band is cut on its own. Delete or Backspace deletes the selected band, and the band list grows with the window.
- **Verb:** Freeze, which holds what the reverb is playing, and Shimmer, which feeds the tail back an interval higher on each pass.
- **Room:** Shimmer, with a choice of intervals.
- **Delay:** a Reverse switch and Pitch (-12 to +12 st) for each tap; pitched repeats climb or fall on every pass.
- **Comp:** a HISTORY card on the main page, with the input, output, gain reduction and threshold in dB.

Comp, Limit and Gate are taller and Delay is wider, to fit the new controls without shrinking the old ones; Comp's knobs are smaller to make room for its history. Projects saved with 1.0 to 1.7.1 load and sound exactly as before. Every new setting defaults to the old behaviour.

## What was new in 1.7.1

Something new in thirteen plugins (each plugin's manual has the details):

- **Gate:** a Transient detector that opens on hits, not level, and an Upward mode that lifts what's above Threshold, with an output ceiling.
- **Comp:** six detector bands with types, 12, 24 or 48 dB/oct detector cuts, link modes (Stereo, Mid/Side, M>S, S>M) and a level history in dB.
- **EQ:** a Brickwall (96 dB/oct) cut slope, a Character output stage, and a band list with groups.
- **Verb:** Attack on the Reverb generator, and Extra width up to 200 %.
- **Room:** Low decay, Attack and ducking from a sidechain.
- **Delay:** a sine or triangle LFO and its stereo phase, per tap.
- **MultiComp:** a lookahead and a detector EQ (HP, LP and Tilt) for each band, a slope for each crossover, and a gain-reduction history.
- **FIR:** a ratio curve, so Compressor can be a different ratio at each frequency, and Mid/Side for every mode but Convolve. Changing engine settings no longer dips the level.
- **DS and DS-Mini:** Hiss, which turns the highs down in the gaps, and Reduce (Both, Mid or Side) in DS.
- **Sature:** Diode and Fold curves, Offset, low and high cuts, Spread, and Mid or Side only.
- **Exciter:** Band 2, Punch, High cut and Width.
- **Kicker:** Duck, from a sidechain or the host's tempo, and clip oversampling.

Gate, Delay, FIR, Kicker and Room have slightly larger windows to fit the new controls. Projects saved with 1.0 to 1.7.0 load and sound exactly as before. Every new setting defaults to the old behaviour.

## What was new in 1.7.0

- **Mac.** Every plugin now comes for macOS 11 or later as a universal VST3 and Audio Unit (Intel and Apple silicon), in its own zip. Soul Gate's Audio Unit is a music effect, so it can send MIDI.
- **Two new plugins:** **Soul TS**, a transient shaper, and **Soul Chorus**, a chorus with five modes (table above).
- **Something new in every plugin** (each plugin's manual has the details):
  - **Comp:** Hold, Range, Listen to removed, a GR history, Host sync (a tempo-synced trigger) and an Optical mode.
  - **EQ:** band solo, auto gain, dynamic reach and an analyzer freeze.
  - **Limit:** Gain Lock, Auto to Target, a DC filter, a release shape, peak statistics and a clipper before the limiter.
  - **Gate:** a MIDI trigger input, a ratio, auto threshold, Mid/Side sources, de-bleed and Host sync.
  - **DS:** Learn, a detection filter slope, an output ceiling and **dual-band detection**: a second, Low band for "sh" sounds, in yellow, beside the band for "s".
  - **DS-Mini:** Auto Amount.
  - **Verb:** equal loudness, a Post-EQ module, an IR browser, a decay module, and ducking and a level gate.
  - **Room:** mod rate, a reverb EQ, a gate and auto gain.
  - **Delay:** Freeze and an output ceiling. **MultiComp:** learned crossovers, band mute and a dynamic-phase crossover. **FIR:** resonance tilt, learned curves and Resonance depth nodes.
  - **Exciter:** listen to the added harmonics, a THD read-out, a ceiling and auto gain. **Kicker:** sub length, make-room, polarity, a sub meter, auto gain and a ceiling. **Sature:** outer-band drive.
- **Simpler installing:** unzip and drag on Windows, one double-click on a Mac (see "Installing").

Projects saved with 1.0 to 1.6 load and sound exactly as before. Every new setting defaults to the old behaviour.

## What was new in 1.6.0

- **Soul FIR: Resonance mode.** A sixth mode that finds narrow peaks standing above the spectrum around them, such as a ringing snare, a boxy vocal or a room mode, and turns each one down by up to Depth only while it's there. Broadband material, plain noise included, changes by well under 0.5 dB.
- **Depth, Sharpness, Attack, Release and Range.** Sharpness sets how narrow a peak must be to count; Range (Low and High) keeps it to part of the spectrum, and the graph dims what's outside. The cut shows in green, hanging from 0 dB.
- **Linked stereo:** both channels get the same cut, so the image never moves. **Listen to removed resonances** plays only what's taken out.
- **Two new presets:** Resonance Tamer and Harsh Vocal (Restoration).

Projects saved with 1.0 to 1.5 load and sound exactly as before.

## What was new in 1.5.0

- **Soul Verb: IR library.** 32 impulse responses built in, in Rooms, Halls, Plates, Chambers and Special, from a LIBRARY section in the File module's dropdown. A project that uses one stays small, because it stores the name, not the audio.
- **Soul Verb: true stereo.** Library IRs marked TS, four-channel WAVs and a pair of stereo files (**Pair right input…**) keep each input side's own reflections, so a source panned left still fills the room. The Reverb generator gains Low and High RT, Early reflections (Room or Hall, with Size; Plate is dense from the start), Build-up and a True stereo switch.
- **Soul Verb: Modulate.** A new module that moves a long tail gently, without pitch wobble, with Rate and Depth. Offline renders stay identical.
- **Soul Verb: Add module** is now a card in the chain with every module type.
- **Soul MultiComp: lookahead** from 0 to 10 ms, reported to the host, and **a channel per band:** Stereo, Left, Right, Mid or Side, from a chip on the band row.
- **Soul Delay: character and motion.** Each tap can be Clean, Tape or BBD, with Amount, and the Motion page adds Rate, Depth, Random and Diffusion. The EDIT drawer adds Ducking and Swing.
- **New presets:** Library Hall, Library Plate, True Stereo Room, Modulated Hall and Endless (Verb); Lookahead Glue and Mid/Side Master (MultiComp); Tape Echo, BBD Chorus Echo, Diffused Wash and Ducked Vocal Echo (Delay).

Projects saved with 1.0 to 1.4 load and sound exactly as before. Every new setting defaults to the old behaviour.

## What was new in 1.4.0

- **Soul EQ: 24 bands and a channel per band.** Up to 24 bands, and each one can work on Stereo, Left, Right, Mid or Side, from a small chip under its type. The white curve shows the total for the selected band's channel, Linear phase follows the channels in use, and the analyzer can show any one channel.
- **Soul EQ: Match.** Learn a reference and your material, from the sidechain or captured one after the other, and Match writes ordinary bands into free slots to move your track towards the reference, as one undo step. Amount, Smoothing, the number of bands and a frequency range set how far it goes.
- **Soul Comp: Character.** A Warm or Bright saturation stage, before or after the compressor, with Drive, using Soul Sature's curves.
- **Soul Comp: upward compression,** as in Soul MultiComp, with Up threshold, Up ratio, Max lift and a Floor, and a transfer curve that shows both directions.
- **Soul Comp: Auto threshold** follows the input's long-term level, so the gain reduction stays steady between quiet and loud passages. The Threshold meter shows the threshold in use.
- **Soul Comp: detector EQ and 8x.** A low shelf, a bell and a high shelf shape what the detector hears, with a curve you can drag. Oversampling now goes to 8x. The EDIT drawer has four pages: Detector, Character, Upward and Options.
- **Three new Comp presets:** Warm Bus, Upward Vocal and Level Rider.

Projects saved with 1.0 to 1.3 load and sound exactly as before. Every new setting defaults to the old behaviour.

## What was new in 1.3.0

- **Five new plugins:** Soul Limit, Soul DS, Soul DS-Mini, Soul Sature and Soul Room (table above).
- **Sub mode in Soul Kicker.** A Boost | Sub switch at the top. Sub tracks the kick's pitch and adds a clean sub an octave or two below, under Cutoff. Boost sounds exactly as before.
- **Preset browser in every plugin**, with categories, user folders, favourites and search (see "Choosing presets" below), and the ‹ › arrows on the preset name.
- **Free resizing.** Drag a window's edge or corner to resize it, from 100 % to 200 % of its size; the layout scales with it.
- **Title strip.** Every window shows the plugin's name at the top.
- **Listen switches are temporary.** Comp's and Gate's Preview filter and FIR's Listen switches now turn off when you close the window and are never saved, like the new plugins' Listen. A project saved with one of them on opens with it off; nothing else about old projects changes.

Projects saved with 1.0, 1.1 and 1.2 load and sound exactly as before.

## The plugins

The screenshots below are rendered by CI from the current build, at 2× scale.

### Soul Kicker

<img src="docs/images/kicker.png" width="432" alt="Soul Kicker in Boost mode"> <img src="docs/images/kicker-sub.png" width="432" alt="Soul Kicker in Sub mode">

### Soul Exciter

<img src="docs/images/exciter.png" width="392" alt="Soul Exciter">

### Soul Comp

<img src="docs/images/comp.png" width="934" alt="Soul Comp">

The EDIT drawer's Upward page, with the static curve and the current lift:

<img src="docs/images/comp-upward.png" width="934" alt="Soul Comp's EDIT drawer on the Upward page">

### Soul EQ

Shown with band 2 set as a dynamic cut. The dashed outline shows the most it can cut, and the filled curve shows what it's cutting right now.

<img src="docs/images/eq-dynamic.png" width="802" alt="Soul EQ with a dynamic band">

The Match card over a learned reference (purple), the current material (grey) and the target (dashed):

<img src="docs/images/eq-match.png" width="802" alt="Soul EQ's Match card">

Band 2 with SPECTRAL on, cutting one resonance inside its bell:

<img src="docs/images/eq-spectral.png" width="802" alt="Soul EQ with a spectral dynamic band">

### Soul Verb

<img src="docs/images/verb.png" width="866" alt="Soul Verb">

A true-stereo hall from the built-in library:

<img src="docs/images/verb-library.png" width="866" alt="Soul Verb with a library IR in true stereo">

### Soul Delay

<img src="docs/images/delay.png" width="884" alt="Soul Delay">

The Motion page, with a Tape tap:

<img src="docs/images/delay-motion.png" width="884" alt="Soul Delay's Motion page">

Tap 1 reversed and pitched up a fifth:

<img src="docs/images/delay-reverse.png" width="884" alt="Soul Delay with a reversed, pitched tap">

### Soul MultiComp

Shown with the Upward row for the selected band and the global Depth and Time knobs.

<img src="docs/images/multicomp.png" width="760" alt="Soul MultiComp with upward compression">

Band 2 set to Mid (the M chip and the M on its handle):

<img src="docs/images/multicomp-channel.png" width="760" alt="Soul MultiComp with a mid-only band">

### Soul FIR

Shown in Subtract mode with Adaptive tracking. The dashed line is the tracked noise profile.

<img src="docs/images/fir-adaptive.png" width="830" alt="Soul FIR with adaptive noise tracking">

Resonance mode, turning down resonances at 700 Hz and 3 kHz:

<img src="docs/images/fir-resonance.png" width="830" alt="Soul FIR in Resonance mode">

### Soul Gate

<img src="docs/images/gate.png" width="790" alt="Soul Gate">

Three bands, each gated on its own band of the detector:

<img src="docs/images/gate-bands.png" width="790" alt="Soul Gate with three bands">

### Soul Limit

<img src="docs/images/limit.png" width="760" alt="Soul Limit">

Three bands, each limited on its own before the final limiter:

<img src="docs/images/limit-bands.png" width="760" alt="Soul Limit with three bands">

### Soul DS

<img src="docs/images/ds.png" width="760" alt="Soul DS">

### Soul DS-Mini

<img src="docs/images/dsmini.png" width="392" alt="Soul DS-Mini">

### Soul Sature

<img src="docs/images/sature.png" width="760" alt="Soul Sature">

### Soul Room

<img src="docs/images/room.png" width="760" alt="Soul Room">

### Soul TS

<img src="docs/images/ts.png" width="760" alt="Soul TS">

### Soul Chorus

<img src="docs/images/chorus.png" width="760" alt="Soul Chorus">

### Soul Harmony

<img src="docs/images/harmony.png" width="760" alt="Soul Harmony">

<img src="docs/images/harmony-midi.png" width="760" alt="Soul Harmony in MIDI mode">

## Installing

Download your system's zip from the [latest release](https://github.com/alfrednoonoo/soul-plugs/releases/latest). Each has a `How to install.txt`.

### Windows

1. Close your DAW, and unzip `SoulPlugs-<version>-win64.zip`.
2. Drag the `.vst3` folders from its `VST3` folder into `C:\Program Files\Common Files\VST3`, the folder every Windows DAW looks in. Windows asks once for administrator approval: click **Continue**.
3. Open your DAW and rescan its plugins (REAPER: Options > Preferences > Plug-ins > VST > Re-scan).

To update, close the DAW first and copy the new folders over the old ones. Coming from 1.7.3 or earlier, also delete the old `Fancy ….vst3` folders (see "Updating from Fancy Plugs").

### Mac (Intel and Apple silicon)

1. Close your DAW, and double-click `SoulPlugs-<version>-macos.zip` to unzip it.
2. Double-click `Install Soul Plugs.command`. The first time, macOS blocks it, because the plugins aren't signed with an Apple Developer ID: open **System Settings > Privacy & Security**, click **Open Anyway** next to its name, and confirm with your password. A Terminal window then installs every VST3 and Audio Unit into your own Library folders (`~/Library/Audio/Plug-Ins`), clears macOS's download flag on them, and says how many it installed; press Enter to close it.
3. Open your DAW and rescan. Use the VST3s in REAPER, Live, Cubase, Bitwig and Studio One, and the Audio Units in Logic Pro and GarageBand. On a Mac, **Cmd-click** a control to type a value.

If the script can't run, `How to install.txt` explains the manual way: drag the bundles into `~/Library/Audio/Plug-Ins/VST3` and `Components`, then run one line in Terminal.

### Updating from Fancy Plugs

Up to version 1.7.2 the suite was called Fancy Plugs. Your DAW now lists the plugins as Soul Comp, Soul EQ and so on, by Soul Plugs. From 1.7.4 their files are named Soul too (`Soul Comp.vst3`, `Soul Comp.component`). Hosts find a plugin by its ID, which hasn't changed, so projects saved with an earlier version still find them and sound the same.

When you update from 1.7.3 or earlier, remove the old files so each plugin isn't installed twice: on Windows, close your DAW and delete the `Fancy ….vst3` folders from `C:\Program Files\Common Files\VST3` after copying the new ones in; on a Mac, `Install Soul Plugs.command` removes the old `Fancy …` bundles for you. Then rescan. The first time each plugin opens, it copies your user presets from the old `Fancy Plugs` folder to `Soul Plugs`, and leaves the old folder as it was.

### The newest CI build (for development)

`scripts\get-latest.ps1` on Windows, or `./scripts/get-latest.sh` on a Mac (it needs the GitHub CLI, `gh`, signed in), downloads the newest successful build of the current branch and installs it: on Windows into `%USERPROFILE%\VST3-Dev`, which you add to REAPER's VST paths once; on a Mac into your own Library folders. Neither needs admin rights.

## Choosing presets

Click the preset name in the header to open the preset browser. It works the same way in every plugin:

- **One click** on a preset loads it, and the browser **stays open**, so you can try several in a row.
- **Double-click** a preset, or press **Enter**, to load it and close the browser.
- Click outside the browser, or press **Esc**, to close it.
- The star marks a favourite without loading the preset.
- The ‹ › arrows on the preset name step to the previous or next preset without opening the browser.

**The full manual**, with every control of all seventeen plugins, quick starts and a glossary, is [`docs/manual/Soul-Plugs-Manual-1.7.4.pdf`](docs/manual/Soul-Plugs-Manual-1.7.4.pdf). Each plugin also has a manual and a REAPER checklist in `docs/`. `docs/PROGRESS.md` has the full history, test results and measurements.

## How builds work

Nothing compiles on the local PC. Each push runs `.github/workflows/build.yml` on GitHub's Windows and Mac runners. The run builds the plugins and runs the DSP tests, Steinberg's validator, pluginval and the host harness. It also renders UI screenshots, then uploads the results as artifacts. Changes that only touch `docs/`, `reference/` or Markdown files don't start a build.

To build a single plugin, run the workflow by hand and pick it:

```powershell
gh workflow run build.yml -f plugin=kicker
```

## Licence

Soul Plugs is free software under the GNU Affero General Public License, version 3 (`LICENSE`). It's built with JUCE, used under the same licence. You may use, study, change and share it; anything you share that's built from it must be under the AGPL v3 too, with its source.

## Attribution

UI design based on "ReaPlugs (vst GUI)" by Eugene Reznik, CC BY 4.0 — https://www.figma.com/community/file/967866927752067729. Modified from the original.

The Inter typeface is used under the SIL Open Font License; see `assets/fonts/Inter-LICENSE.txt`.
