# FancyBench: measuring plugins head to head

FancyBench measures our plugins and any other VST3 the same way, at the same settings, in the same session on your PC. You get a report with tables and plots. The design is `docs/phase3-Q1.md`.

## Where it is

`install.ps1` (and `scripts\get-latest.ps1`) puts it in `%USERPROFILE%\VST3-Dev-Tools`:

```
VST3-Dev-Tools\FancyBench.exe
VST3-Dev-Tools\examples\compressor.json, eq.json, delay.json, delay-echo.json, kicker.json,
                        multiband.json, multiband-kolin.json, reverb.json, room.json, spectral.json
```

Install copies the example files only when they aren't already there, so your edits are kept. To get a fresh copy, delete the file and install again.

Run it from PowerShell in that folder:

```powershell
cd $env:USERPROFILE\VST3-Dev-Tools
.\FancyBench.exe run examples\compressor.json
```

The report goes to `bench-results\<date>-<time>-<name>\report.md` in the folder you run it from. Open it in VS Code or any Markdown viewer to see the plots.

## Step by step

1. **Install the competitors.** The examples compare with the free leaders from the market report:
   - TDR Kotelnikov and TDR Nova, from tokyodawn.net;
   - TAL-Dub-X, from tal-software.com;
   - Valhalla Freq Echo, from valhalladsp.com;
   - Convergence Free, from cutthroughrecordings.itch.io/convergence (`multiband.json`, like for like), and KolinMB, from Analog Obsession (`multiband-kolin.json`, matched at 1 kHz only, see its notes);
   - MConvolutionEZ, from meldaproduction.com (`reverb.json`; it installs to `VST3\MeldaProduction\Reverb\`);
   - Bertom Denoiser Classic, from bertomaudio.com (`spectral.json`; its names are already checked).
   - ToneBoosters TB Compressor v4, TB Equalizer v4 and TB MBC (`compressor.json`, `eq.json`, `multiband.json`), from toneboosters.com. They replaced FabFilter Pro-C 3, Pro-Q 4 and Pro-MB on 24 December 2026, when the trials ended. Their names and level offsets were checked that day (see each file's notes).
   - TB Reverb v4, also from toneboosters.com, and DReverb2, from Stone Voices (`room.json`, against Soul Room; names and levels checked on 24 December 2026).
   - bx_boom V3, from Plugin Alliance, Slam2, from Beatskillz, and Fire Boy Bass Enhancer, from Vox Samples (`kicker.json`; names and levels checked on 25 December 2026).

   Their installers put them in `C:\Program Files\Common Files\VST3` (ToneBoosters in its own subfolder there), which the examples point at.
2. **Find their parameter names.** Each plugin names its parameters its own way:

   ```powershell
   .\FancyBench.exe params "C:\Program Files\Common Files\VST3\TDR Kotelnikov.vst3"
   ```

   This lists every parameter with its index, its name in quotes and its current value as text.
3. **Edit the example.** The competitors' `params` in the examples are guesses, marked with a `todo`. Put in the names from step 2, and values that match ours. Then delete the `todo` line. While a `todo` is there, a name that doesn't resolve skips that plugin with the note, instead of failing.
   A plugin's `.vst3` path can be the bundle folder (`<Plugin>.vst3`, with the binary in `Contents\x86_64-win`) or a single file: give the outer `.vst3` either way.
4. **Reverbs:** In `reverb.json`, Fancy Verb's IR isn't a host parameter, so it loads a preset saved from REAPER (FX window `+` menu > Export VST preset) into `examples\presets\`; MConvolutionEZ picks its IR by parameter. A relative `preset` path is read from the folder you run FancyBench in, so the file gives it with `%USERPROFILE%`.
5. **Run it**, and read `report.md`.
6. **Other paid plugins:** `delay.json` also lists FabFilter Timeless 3, Soundtoys and Valhalla's paid plugins with `"disabled": true`. If you own or trial one, set it to `false`, check its path and names, and run again.

A plugin that isn't installed is skipped and listed as such. A plugin that crashes or stops responding for 2 minutes is reported as failed, and the others still run. Each plugin runs in its own process.

## Test files

```json
{
  "name": "Compressor, 4:1 at -20 dB",
  "sampleRate": 48000,
  "blockSizes": [128],
  "tempo": 120,
  "plugins": [
    { "label": "Soul Comp", "path": "%FANCY_VST3%/Soul Comp.vst3",
      "params": { "Threshold": "-20", "Ratio": "4" } },
    { "label": "TDR Kotelnikov", "path": "%COMMONPROGRAMFILES%/VST3/TDR Kotelnikov.vst3",
      "params": { "Threshold": "-20", "Ratio": "4" } }
  ],
  "tests": { "cpu": {}, "latency": {}, "response": {}, "thd": {}, "aliasing": {}, "null": {}, "clicks": { "param": "Threshold", "from": "-40", "to": "0" } }
}
```

- **Paths** can use environment variables. `%FANCY_VST3%` is `%USERPROFILE%\VST3-Dev` unless you set it.
- **`params`**: a parameter by its name (any case) or by `#index`, with its value as the plugin displays it:
  - `"4"` for 4:1, `"-20"` for -20 dB, `"2.5k"` or `"2500"` for 2.5 kHz, or `"Warm"` for a choice.
  - `"=0.5"` sets the raw 0-1 value instead.

  If the plugin can't parse the text, FancyBench searches the parameter's range for the value whose display matches. Some plugins, such as Valhalla's, display their current value whatever they're asked about; FancyBench detects that and applies each value it tries, then reads the display back. The report shows what each plugin displayed, and notes "found by search" or "read back" where it had to.
- **`clicks`** in a plugin's entry: its own `param`, `from` and `to` for the clicks test, since plugins name the same control differently ("Tap 1 Length", "delay", "Time Ms").
- **`preset`**: a `.vstpreset` file to load before `params`, for settings that are easier to save from REAPER (the FX window's `+` menu > Export VST preset).
- **`name`**: picks one plugin from a bundle that holds several.
- **`disabled`** leaves an entry out. **`todo`** is a note, shown if the entry is skipped.
- **`blockSizes`**: CPU runs at each. The other tests use the first.
- **`settle`** (2 s): silence rendered after the settings are applied and before any measurement, so a plugin that glides to a new delay time, or smooths its parameters, has finished.

## The tests

Every test starts each plugin fresh, in stereo with no sidechain, after a settling run. The left output channel is analysed.

| Test | Options (defaults) | What it reports |
|---|---|---|
| `cpu` | `seconds` (20), `repeats` (5), `pace` (true) | Mean, 99th percentile and worst block, as % of one core, and the whole process's CPU over the run, which includes background threads. With `pace`, blocks come at the audio rate, as in a DAW. If Fancy Comp is installed, every figure is also a ratio to it at its defaults, which compares across PCs and with CI |
| `latency` | | The latency the plugin reports, and the delay measured on noise. Through minimum-phase filtering, the measured peak can be a few samples later. A large difference means the host misaligns the plugin |
| `response` | `level` (-20 dBFS) | Magnitude and phase from 20 Hz to 20 kHz, from a 10 s sweep, with the latency removed |
| `thd` | `frequencies` (100, 1000, 5000), `levels` (-20, -6, 0) | THD (harmonics 2-10) and THD+N, in % and dB |
| `aliasing` | `frequencies` (5000, 10000, 15000), `level` (0) | The loudest non-harmonic component, the number of them, and their total, against the fundamental. Plots the spectrum |
| `null` | | Output minus input, on pink noise and on a sine. For plugins set to be neutral; below -120 dBFS is a null |
| `clicks` | `param`, `from`, `to` (here or per plugin), `period` (0.05 s), `seconds` (2) | A 1 kHz sine while the parameter jumps between two values. Counts bursts over the plugin's own static figure; a click-free plugin reads close to it |
| `revisions` | `clips` (a folder), `settings` (`["preset"]`), `params`, `output`, `old` (0) | Soul plugins only: the old engine against the new on your clips. See "Hearing a change" below |

## Reading the results

- **CPU:** compare the ratio column, or plugins from the same session. Absolute figures change with the PC and its load. Close other programs first.
- **Response and THD** are level-dependent for dynamics plugins: set the levels to match how you use them.
- **"Not steady"** beside a THD or aliasing reading means the output level changed by more than 0.1 dB during the analysis, so the figure doesn't measure distortion. A delay with feedback is the usual cause, since its echoes keep arriving: measure delays with `delay-echo.json`, which has no feedback and no dry signal.
- **The report measures; it doesn't rank.** It doesn't say which plugin sounds better.

After a session, send me the `bench-results` folder, or paste `report.md`. The results go into `docs/research/bench-<date>.md` and the market summary.

## Hearing a change (Phase 6)

A Phase 6 fix that changes the sound reaches new instances only; a project saved before it keeps the old engine (docs/phase6.md). Whether a change is heard is decided by section 5 of `docs/phase6.md`: measure first, then a blind test if needed. The `revisions` test does the measuring and makes the files for listening.

1. **Clips.** Put a few of your own recordings that suit the plugin (drums for Gate, a vocal for DS, a mix for Limit) in a folder in `C:/dev/fancy-plugs-private/`, for example `C:/dev/fancy-plugs-private/clips`. Mono or stereo WAV or AIFF, 5 to 60 s each. They stay on your PC.
2. **Test file.** One plugin per file, with the setting to judge as its preset or `params`:

```json
{
  "name": "Gate revision 1 on my drums",
  "sampleRate": 48000,
  "plugins": [ { "label": "Soul Gate", "path": "%FANCY_VST3%/Soul Gate.vst3", "params": { "Threshold": "-30" } } ],
  "tests": { "revisions": { "clips": "C:/dev/fancy-plugs-private/clips",
                            "settings": { "preset": {}, "extreme": { "Threshold": "-20", "Hold": "0" } } } }
}
```

   `old` (P6-BENCH-3) is the old engine's revision: 0, the default, as a project from before Phase 6; a later one as a project saved at it (round 2's files use the revision the last release saves, so only round 2's changes differ). `output` is the folder the setting folders and `report.md` go in, so give each plugin its own.

   `settings` names each setting to compare: `preset` is the plugin entry as written; any other name adds its own `params` on top (an exaggerated `extreme` makes the change easy to hear first). A list of names works too, with the extra params under `"params": { "extreme": { … } }`.
3. **Run** `tools\FancyBench.exe run <file>`. It loads the plugins from `%FANCY_VST3%`, which is `VST3-Dev`, not the folder FancyBench is in, unless you set it: to render a downloaded build (a variant, or one not installed), set `$env:FANCY_VST3` to its folder first. Check each report's `Revisions:` line: `new` must be the plugin's newest revision, or the wrong build ran (12 December 2026: a round 2 pass rendered the 1 December build this way, and DS, FIR and Kicker came out bit-identical). For each setting and clip it renders the plugin twice from fresh instances: once as a project saved before Phase 6 loads it (FancyBench takes the revision out of the plugin's state, or sets it to `old`, and loads it back, and stops if the plugin then doesn't say that revision), once as a new instance. Renders go to `<clips>/renders/<label>/<setting>/<clip>/` (or `output`): `old.wav`, `new.wav`, `difference.wav` (new minus old) and `new-matched.wav` (new at old's loudness), 32-bit float, each aligned for its own latency. `report.md` beside them gives the levels, the difference against the signal over the clip and in its worst 400 ms window, the difference per octave, and step 1's verdict.
4. **Step 1.** If the report says **inaudible** for every clip (the difference at least 60 dB under the signal in every 400 ms window, and under -90 dBFS where the signal is under -70 dBFS), the change ships with no listening.
5. **Otherwise, listen.** First to `difference.wav`, to learn what changed. Then ABX `old.wav` against `new-matched.wav` blind in Lacinato ABX (Windows and Mac) or foobar2000's ABX comparator, 16 trials. 12 or more right counts as heard; then a second blind round, "which do you prefer", 16 trials.
6. **Send back** `report.md` and the ABX scores (not the audio). They go in the item's *As built*.

**Moves** (P6-BENCH-2). Some changes are only heard while a control moves, a switch flips or the plugin is bypassed; at still settings both engines render the same. A setting can list `moves`, run identically on both engines at the start of each 512-sample block, as a host's automation arrives:

```json
"settings": {
  "harmonics-on-off": { "moves": [ { "param": "Harmonics", "kind": "jump", "from": "0", "to": "60", "period": 2 } ] },
  "threshold-ride":   { "moves": [ { "param": "Threshold", "kind": "glide", "from": "-40", "to": "-10", "period": 4 } ] }
}
```

- `jump` switches between `from` and `to` every `period` seconds (default 2): ten switches in a 20 s clip.
- `glide` travels from `from` to `to` and back, `period` seconds each way (default 4), in a straight line on the control.
- `start` (default 1 s): until then the control holds `from`.
- `param` is a name as in `params`; `Bypass` is the host's bypass. Every other key of the setting is a parameter, as before.

The report lists each setting's moves, and says if they changed the latency. The worst 400 ms window is usually one with a switch in it: that's the moment to listen to in `difference.wav`.

**Ready-made files for v1.7.5's revision-1 changes** are in `docs/research/phase6/ab/`, one per plugin (Gate, Comp, MultiComp, Limit, Delay, DS, DS-Mini, Exciter, Kicker, TS, Chorus; Harmony's was removed with HARMONY-4, 6 December 2026), with a setting per change and an `-extreme` one beside most; each file's `notes` says what it tests and which clips suit it. Still settings cover GATE-2, GATE-3, COMP-5, MULTICOMP-9, LIMIT-4 and CORE-6 (the precise output ceiling); moving ones cover CORE-8 (Comp, Gate, TS), DS-11, LIMIT-1, LIMIT-7, EXCITER-1, DELAY-1, DELAY-6 and CHORUS-3. Each setting changes only its own item where it can (Gate's ceiling settings at Range 0 dB, its CORE-8 ones in Transient mode). Install the newest build first (`scripts\get-latest.ps1`, into `VST3-Dev`): v1.7.4 has no revision 1.

## In CI

Every build runs `FancyBench smoke` on our nine plugins:
- each plugin's reported latency against its measured delay;
- Fancy EQ's measured bell against its own design, within 0.1 dB;
- nulls at neutral settings;
- CPU ratios against the Catch2 measurements;
- the three examples, with the competitors skipped.
- Phase 6's A/B: Soul Gate's revisions 0 and 1 differ on a bass tone around Threshold, and Soul EQ's (no sound-changing revision) null exactly.
- Phase 6's moves (P6-BENCH-2): Soul Exciter nulls still and differs with Harmonics jumping (the moves reach both renders), and Soul EQ with Gain gliding nulls exactly (both renders get the same moves).

The output is `bench.txt` in the measurements artifact.
