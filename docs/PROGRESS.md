# Progress

Short status for starting a session. The full history to 13 November 2026 (run numbers, failed attempts, how each problem was solved), and the long "Now" section as it stood on 23 November 2026, are in `docs/progress-archive.md`; read it only when you need a finished item's details. Keep this file short: when an item is done, replace its working notes with one line and put the detail in its design note's "As built" section.

## Now

- **Next: Phase 6, a DSP review of all seventeen plugins** (user, 29 November 2026; no new plugin for now). Brief `docs/research/phase6/BRIEF.md`, one review per plugin plus `core.md`, the plan `docs/phase6.md` (approved 30 November 2026; its five decisions in section 4; sound changes judged by section 5's rule, decision 6, 1 December 2026). Notes first, no code before approval; a sound change reaches new instances only, through each plugin's hidden DSP revision (P6-CORE-1), and saved projects keep their sound. Start a fresh session every one or two items (user, 23 November 2026).
  - **Done and green:** steps 1 and 2 (P6-CORE-1; CORE-2, 4, 5, 7, 10), and **step 3 for all seventeen plugins** (1 December 2026), apart from "Left" below. Each item's *As built*, with its CPU figures, is in `docs/research/phase6/<plugin>.md`; each design note has a "Phase 6" section naming the fixes only new instances get (for the v1.7.5 manual). Runs: Comp 46432712957, MultiComp 46460907221, Limit 46490731468, Gate 46515685414, TS 46530982345, DS and DS-Mini 46538575964, EQ 46554131758, FIR 46561627384, and Exciter, Sature, Kicker, Delay, Room, Chorus, Verb, Harmony, CORE-6 (the ceiling at Limit's true-peak settings, revision 1 of Delay, DS, Exciter, Gate and Kicker) and CORE-9's finite tails (Chorus, Harmony) in 46568724860.
  - **P6-BENCH-1 is built** (46568724860): FancyBench's `revisions` test renders a Soul plugin's old engine (revision 0, by its state) and its newest on the user's clips, with `report.md` and the files for ABX (`docs/bench.md`, "Hearing a change"). v1.7.5 (steps 1 to 3) follows the A/B below, its manual and site saying what new instances get (standing decision below).
  - **Infinite tails** (user, 1 December 2026): infinity on VST3, a 60 s tail on AU (`FancyProcessor::unendingTailSeconds`): Delay (P6-DELAY-10), Verb (P6-VERB-4), and Room's Freeze moved onto it; green in 46613601160 (its Windows job re-run after a cache-restore failure on the runner). P6-DELAY-3 (the fast path for plain taps) is done, green in 46609509655: 16 plain taps −53 % on Windows, −62 % on the Mac runner.
  - **Step 3 is finished** (1 December 2026): its last items, DELAY-4, DELAY-12, VERB-6 (one worker per instance; the macOS workgroup half isn't built, left for a decision) and the rest of VERB-8 (the shared stage input isn't built), are green on Windows and Mac in 46702352700 (*As built* in `docs/research/phase6/delay.md` and `verb.md`). Step 4 (the shared FFT, CORE-3) and step 5 (sound-changing quality items) follow v1.7.5; step 6 items each need a design note.
  - **Next: the user's A/B.** **P6-BENCH-2** (moves in the A/B, 512-sample blocks, approved 1 December 2026) is built, green in 46702352700, and fixed P6-BENCH-1's refusal of every `revisions` file. `docs/research/phase6/ab/` has a file per plugin covering all fifteen revision-1 changes; `docs/bench.md`, "Hearing a change", says how to run them. The user needs clips in `C:/dev/fancy-plugs-private/clips` (none there yet) and the newest build from `scripts\get-latest.ps1`; each file's `report.md` and any ABX scores go into the items' *As built*, and a change that fails section 5's rule comes out of revision 1. Then v1.7.5.
  - **Round 2, the sound pass** (user, 4 December 2026): the same review again with sound first, then performance and efficiency (still important). Brief: "Round 2" in `docs/research/phase6/BRIEF.md`; files `docs/research/phase6/sound/<name>.md`; round 1's efficiency findings and list of leaders are reused, not searched again. All seventeen, the first eight first: Comp, Sature, Exciter, Verb, Room, Chorus, Delay, Harmony. One or two plugins per session; notes only. **Comp done** (`sound/comp.md`, 4 December 2026): feedback mode never passes 2:1 whatever the ratio (S1), Auto release distorts bass more than the plain release (S2), and four more items; awaiting the user's review. **Sature done** (`sound/sature.md`): Tape's HF loss is a fixed EQ that dulls quiet passages too; record and playback emphasis fixes it (S1), plus Response, dynamic Tube bias, head bump and hysteresis as options. **Exciter done** (`sound/exciter.md`): the added path's linear part passes both high-passes, so it cancels the dry near Freq (Drum Snap −4.4 dB at 2.2 kHz, up to −6.9 dB; Aphex's own null is about 1 dB); S1 sends only the harmonics through the post high-pass (and takes P6-EXCITER-5 with it); Density (level-independent harmonics), Harmonics only and Null Fill as options. **Verb done** (`sound/verb.md`): the generator has no air absorption, so 16 kHz rings 0.5-1.0x as long as 1 kHz where a real space gives 0.1-0.2x (S1, offline, no playing CPU); Freeze's random phase on 85 ms frames puts an 18 % roughness on held notes, 1.3 % with frames four times longer (S2); the shared shifter's two heads dip 3 dB at 50 Hz on a diffuse tail, four heads don't (S3, Verb and Room). **Room done** (`sound/room.md`): its top end depends on the rate, Quality and Mod, since linear reads in the loop darken more than Damping does (8 kHz 0.59 of Decay on Normal at Mod 25 %, 0.89 at Mod 0, 0.85 at 96 kHz); S1 keeps today's 48 kHz Normal tone at every setting with all-pass reads and Damping in hertz. Next: Chorus, then Delay, in a fresh session. Nothing it proposes is built before the A/B and v1.7.5.
  - The user moves installed builds to the default VST3 folder; REAPER does not scan `VST3-Dev`.
- **Latest release:** [v1.7.4](https://github.com/alfrednoonoo/soul-plugs/releases/tag/v1.7.4), 29 November 2026: Soul Harmony, and the bundle files named Soul (`Soul Comp.vst3`, `.component`; codes and IDs unchanged; `install.sh` removes the old `Fancy …` bundles, Windows users delete them by hand as README, manual and site say). REAPER checks passed (user, 29 November 2026, after publishing): `docs/harmony-checklist.md` and the user's saved projects with the Soul-named files. Manual `Soul-Plugs-Manual-1.7.4.pdf`, 190 pages (its builder now drops the manuals' "Design note: `docs/…`" sentences, which printed as "Design note: the design notes." in every chapter of 1.7.3). Open: the Mac tester's listening check in Ableton Live (of v1.7.0).
- **Repo moved** (user, 27 November 2026): `alfrednoonoo/soul-plugs` is a full copy of `fancy-plugs` (history, tags, the twelve releases with their zips unchanged), with Pages at `alfrednoonoo.github.io/soul-plugs/`. The old repo's site redirects each page to the new one; never push to it. **Soul rename: done**, released as v1.7.3 (details in this file's history in git and `docs/soul-rename-checklist.md`). Left as Fancy for now: FancyBench and its labels, the Mac tools folder, the REAPER theme's names, the content films and carousels.
- **Release plan** (user, 22 November 2026): v1.7.0 to v1.7.2 released (Phase 4 done), v1.7.3 (the Soul rename) and v1.7.4 (Phase 5, Soul Harmony).
- **Side tracks:** REAPER theme is the main theme (`python tools/theme/build.py`, `docs/reaper-theme.md`); the mixer's FX list slots are still to check in REAPER. Website (`tools/site/build.py`, `docs/website-plan.md` §12): every plugin has its demo clip since 23 November 2026; refresh a clip by copying the `.webm` and `.mp4` from `demos-<sha>`. Content (`docs/content-plan.md`): film and fifteen carousels approved. Manual: rebuild with `tools/manual/` for each release, as `docs/manual/Soul-Plugs-Manual-<version>.pdf`.
- **Open:** Verb's FancyBench head-to-head is the user's (presets to export from REAPER); FIR's one 98 % bench block wants a re-run (`docs/research/bench-2026-11-17.md`); Q3's saved-state fixtures for v1.1.0 and v1.2.0 (`tests/data/`). On hold (user, 27 November 2026): the site's before/after player (built, `SHOW_PLAYER = False`; it needs the user's level-matched before/after clips, 10 to 20 s, publishable) and a browser version of the plugins for visitors' own audio (Emscripten, a new dependency; a trial on Comp first if ever resumed).
- **Working notes:** Python edits on Windows write CRLF: run `python tools/fix_eol.py` before committing (it skips binary files). Room keeps its own ducker and gate; Verb's are `fancy::dsp::WetDucker` and `WetGate`. Limit's tests 3 and 4 are looser than its note, with the reason in its As built. The site's hotspots are checked by drawing each on its screenshot (markers sit beside their control, not on it); when a window grows, shift the old pixel positions rather than re-placing every marker.

## Releases

| Version | What it added | Run |
|---|---|---|
| v1.0.0 | Kicker, Exciter, Comp, EQ, Verb | |
| v1.0.1 | Typed values on every knob and fader | |
| v1.1.0 | Delay, MultiComp, FIR | |
| v1.2.0 | Gate; Phase 2.1 (S, H, W, D, U, A) | 42576245019, commit `a613f77` |
| v1.3.0 | Limit, DS, DS-Mini, Sature, Room, Kicker Sub mode, preset browser, free resizing, title strip, temporary Listen switches | 43436706689, commit `e2ed62c` |
| v1.4.0 | EQ: channel per band, 24 bands, Match. Comp: Character, Upward, Auto threshold, detector EQ, 8x | 43644278032, commit `82a4bbd` |
| v1.5.0 | Verb: IR library, true stereo, Modulate, Add module. MultiComp: lookahead, channel per band. Delay: Character, Motion, Ducking, Swing | 43737725969, commit `947168b` |
| v1.6.0 | FIR: Resonance mode (Depth, Sharpness, Attack, Release, Range, linked stereo, Listen) | 43742763641, commit `ff534e3` |
| v1.7.0 | Mac (VST3 and AU); Fancy TS, Fancy Chorus; Phase 4 Wave 1 and Wave 2 items 1 to 10; user zips | 45071833119, commit `c83b24a` |
| v1.7.1 | Wave 2 items 11 to 46 and Kicker's Duck (thirteen plugins) | 45602564567, commit `9196802` |
| v1.7.2 | Wave 3 (Limit, Gate, EQ, Verb, Room, Delay, Comp); AGPLv3 licence | 45963731259, commit `28e5836` |
| v1.7.3 | The Soul rename (names on screen only); manual's cover count fixed | 46089746674, commit `9b1363c` |
| v1.7.4 | Soul Harmony; bundle files named Soul | 46234531998, commit `98d877f` |

Release recipe (its push runs the full CI check, as the version changes; `[full ci]` in the message forces one): bump `project(... VERSION)` in `CMakeLists.txt` (it has CRLF line endings, so edit it byte-exact), update `README.md` (plugin table, "What's new", screenshots from the latest `screens-<sha>` @2x into `docs/images/`), push, wait for green, then `gh release create v<x.y.z>` with that run's user zips (from v1.7.0): `SoulPlugs-win64.zip` from `release-zip-win64-<sha>` renamed `SoulPlugs-<x.y.z>-win64.zip`, and `SoulPlugs-macos.zip` from `release-zip-macos-<sha>` renamed `SoulPlugs-<x.y.z>-macos.zip` (`FancyPlugs-*` up to 1.7.2), both uploaded as they are (never re-zipped: the Mac one keeps permissions only as `ditto` made it). Notes follow v1.2.0's: what's new, install, build (run, commit, test count). Then the website: update `site-src/data/release.json` (version, files, sizes, dates, test count); What's new comes from the README. Then update `site-src/data/plugins.json` for every changed plugin (views, markers checked on the new screenshots, "What you can do", details, window size; each new screenshot into `docs/images/`): v1.7.1 missed this at first (user, 25 November 2026). Also copy that run's `demos-<sha>` clips (`.webm` and `.mp4`, not the posters) into `site-src/video/`, since the home hero and tiles lay them over the screenshots: v1.7.2 missed this at first, leaving the old Comp clip over the new window (user, 27 November 2026).

## Done

Every item below is built, green in CI and passed by the user in REAPER. Each has a design note, a manual (`docs/<plugin>-manual.md`), a REAPER checklist (`docs/<plugin>-checklist.md`) and, from Phase 2 on, measurements in `docs/measurements/`.

- **Phase 1:** Kicker, Exciter, Comp, EQ, Verb (`docs/<plugin>.md`). Released.
- **Phase 2:** Delay, MultiComp (renamed from XComp; the mockup keeps `xcomp` file names), FIR. Released as v1.1.0.
- **Phase 2.0.1:** Gate (`docs/gate.md`).
- **Phase 2.1:** S styled pop-ups, H host compatibility (`docs/host-compat.md`), W undo/A-B/Compare, D dynamic EQ, U upward compression, A adaptive noise tracking. Design notes `docs/phase2_1-<item>.md`. Released as v1.2.0.
- **Phase 3 Q1:** FancyBench benchmark host (`docs/phase3-Q1.md`, how-to `docs/bench.md`, results `docs/research/bench-2026-11-09.md`).
- **Phase 3 Q2.1:** preset browser, free resizing, title strip (`docs/phase3-Q2.1.md`, `docs/presets-checklist.md`).
- **Phase 3 Q2.4:** Fancy EQ, channel per band, 24 bands, Match (`docs/eq.md`, section 7). **Q2.5:** Fancy Comp, Character, Upward, Auto threshold, detector EQ, 8x (`docs/comp.md`, section 10). REAPER checks passed on 14 November 2026.
- **Phase 3 Q2.8, Q2.6, Q2.3:** Verb (`docs/verb.md`), MultiComp (`docs/multicomp.md`), Delay (`docs/delay.md`). REAPER checks passed on 15 November 2026. Released as v1.5.0.
- **Phase 3 Q5 step 1:** design rules, `docs/DESIGN_SYSTEM.md` (accents: Limit red, DS green, DS-Mini blue, Sature orange, Room purple).
- **Phase 3 new plugins:** Fancy Limit (`docs/limit.md`), Fancy DS (`docs/ds.md`), Fancy DS-Mini (`docs/ds-mini.md`), Fancy Sature (`docs/sature.md`), Kicker's Sub mode (`docs/kicker-sub.md`), Fancy Room (`docs/room.md`). REAPER checks passed on 10 November (Limit) and 13 November 2026 (the rest).
- **Mac** (`docs/mac.md`): VST3 and AU, CI job, user zips; released with v1.7.0.
- **Phase 4 Wave 1** (thirteen plugins) and **Wave 2 items 1 to 10**; **Fancy TS** (`docs/ts.md`) and **Fancy Chorus** (`docs/chorus.md`). REAPER checks passed on 22 November 2026; released as v1.7.0.
- **Phase 4 Wave 2 items 11 to 46** and **Kicker's Duck** (each note's "As built"; mockups 53 to 66). REAPER checks passed on 25 November 2026; released as v1.7.1.
- **Phase 4 Wave 3:** Delay reverse and pitch taps, Verb Freeze and Shimmer, EQ spectral dynamics, Room Shimmer, Limit and Gate bands, Comp's History on the main page (each note's "As built"). REAPER checks passed on 27 November 2026; released as v1.7.2.
- **Phase 5:** Soul Harmony (`docs/harmony.md`, model `docs/research/harmony-model.py`, mockup 78). REAPER checks passed on 29 November 2026; released as v1.7.4.
- **§0.3 Listen rule:** Listen and preview switches are temporary, never parameters (`FancyProcessor::setListening`, `ListenCheckbox`), retrofitted to Comp's and Gate's Preview filter and FIR's Listen. Limit's "Listen to removed" stays a parameter, by the user's choice.

Latest green release run: 46234531998 (commit `98d877f`, release 1.7.4), 853 test cases on Windows and Mac, pluginval, Steinberg's validator, `auval`, the host harness and FancyBench.

## Still to do in Phase 3

In Q2's order (`docs/BUILD_PROMPT_PHASE3.md`), each with an approved design note first and signed off in REAPER before the next:

1. FIR (Q2.7): released as v1.6.0; REAPER check passed on 16 November 2026.
2. Kicker (Q2.2) is reduced to Sub mode, which is done.

Mac (`docs/mac.md`) is approved and in progress. Then Phase 4 (`docs/enhancements.md`).

## Standing decisions

- JUCE pinned to `8.0.17-security`; static MSVC runtime; sccache; CI builds with `-k 0`.
- Geometry in native Figma units at 100 %; Kicker is 392 × 472. Knob pointers follow the parameter value, not Figma's drawn positions.
- Header knob and the EDIT drawer's Output are the same parameter.
- Kicker's Sub mode: Divider engine only; a Spectral engine only if Divider disappoints. Q2.2's Harmonics mode is dropped and its Duck moves to Phase 4 (user, 11 November 2026).
- Limit's CPU target is under 5 % at 4x with True peak (user, 10 November 2026).
- MultiComp's Wave 2 CPU target is the cost lookahead and detector EQ on every band add beyond today's LR 48, about 20 %; everything on with 48 dB/oct measures 1.37x the defaults (user, 23 November 2026).
- EQ's Brickwall (96 dB/oct) CPU target is under 0.25 % per cut, not 1.5 % for 24 cuts: each cut is eight sections (user, 23 November 2026, option A).
- Comp's Q2.5 CPU targets are the cost added over the same oversampling: under 1.5 % at 4x, under 3 % at 8x (user, 14 November 2026).
- Delay's Wave 3 CPU target: four taps at +12 st add about 0.6 % on the Mac runner and under 2 % on the Windows runner (user, 26 November 2026, restated from < 1 %).
- Verb's Freeze CPU target: under 0.3 % added on the Windows runner, under 0.4 % on the Mac runner (user, 26 November 2026, restated from < 0.3).
- Verb's Modulate CPU target is under 2.2 times the same IR without it (user, 14 November 2026).
- Comp's main-page knobs shrink to `Knob::smallStyle` to make room for the History card (user, 27 November 2026): an exception to "never shrink existing controls", for Comp's main page only.
- The EQ's minimum width is 724 px, to fit `MATCH` in the header (user, 14 November 2026).
- The preset browser: one click loads and keeps it open; double-click or Enter loads and closes (user, 13 November 2026).
- **The manual has no "More views" section** (user, for the v1.6.0 manual; restated 23 November 2026): every screenshot sits under the heading that explains it, every button, checkbox, knob, fader and menu in it is explained, and every change to every plugin is described with what it does when switched on. `tools/manual/build.py` stops if a screenshot has no heading; before each release, check new screens and labels against the manuals.
- **v1.7.5 explains the DSP revision to users** (user, 30 November 2026): the manual and the website say that a project saved before a sound-changing Phase 6 fix keeps its old sound, that a newly inserted instance gets the newest engine and every fix, that the same-sound fixes (speed-ups, the NaN guards) reach every project, and that to give an old project the new sound you insert a fresh instance of the plugin in place of the old one. The manual says it once for the whole suite and, in each plugin's chapter, names the fixes that only new instances get. On the site it goes in What's new (from the README) and on the About or Download page. Check it before the v1.7.5 release and in every later release that adds a sound-changing fix.
- **A sound change becomes a default only by `docs/phase6.md` section 5's rule** (user, 1 December 2026): FancyBench A/B on the user's clips (P6-BENCH-1). A change measured as inaudible (difference 60 dB under the signal) ships; an audible one goes to a blind ABX, and one the user doesn't blindly prefer keeps today's sound and may become a step-6 choice. Step 3's revision-1 changes go through it before v1.7.5. The user's clips and renders stay in `C:/dev/fancy-plugs-private/`. The user's earlier REAPER test projects weren't kept: reference projects for the old engine must be saved with v1.7.4 installed, before any Phase 6 build.
- **Licence: GNU AGPL v3** (user, 27 November 2026, option B): the user has no JUCE account, so JUCE is used under the AGPL; `LICENSE` holds the text, and the README, the site's footer, Download and About pages and each release's notes say so. This replaces the site plan's "no licence named" (16 November 2026).
- Phase 1 reference images live outside the public repo, in `C:/dev/fancy-plugs-private/reference/`. Never commit them.
- Never store a Figma token in the repo. The Figma data is committed, so a token is only needed to export again.
- Before pushing a new plugin, model its tests in Python and run a pre-push check (as `docs/research/room-model.py` and `room-prepush.py` did), to aim for one green run.

## Known warnings

- Run 45632577034's Mac job failed FancyBench's CPU ratios for Comp, EQ, MultiComp and Delay at once: Catch2's figures had Comp at 0.40 x itself, so the runner stalled while timing the reference. Its re-run passed; no DSP had changed.

- Run 45509105696's Windows job failed only at the demo clips: the new `windows-2025-vs2026` runner image has no ffmpeg, and the step's `choco install` hid its output. The step now shows Chocolatey's output, checks it, and puts its shims on the PATH; green from run 45514445844.

- Run 45485209546's Mac job failed one test under Rosetta (the Intel half), seed 3589446228: DS-Mini's "six earlier profiles render exactly as on the v1.7.0 engine", Bowed strings at Amount 2 only. The native Apple silicon pass and Windows passed it; DS and DS-Mini are unchanged since run 45451969543, where it passed; its input is fixed (seed 17) and the profile has no linear-phase worker, so the likely cause is state left by an earlier test (a thread or freed memory), not the engine. If it fails again, rerun that seed under Rosetta to find the test before it.

- Run 45200635372's Mac job was cancelled twice by GitHub before any step, then failed once on FancyBench's Delay CPU ratio check (bench 0.40x against Catch2 0.25x; Delay unchanged) and passed on its next re-run. If that check fails again, ask the user before widening its 50 % allowance.

- Run 45175938464's first Windows attempt crashed the test program with heap corruption (`0xc0000374`, no test named); its re-run passed with the same commit, so its cause is unknown. The later crashes (runs 45301827449 to 45368115988) were FIR W2b's Mid/Side switch test writing past its buffers, fixed in `2e9d505`. `tests/TestStartListener.cpp` now prints `START: <name>` before each test, so a crash names its test.

- `hendrikmuhs/ccache-action` and `ilammy/msvc-dev-cmd` target Node.js 20 and run on Node.js 24. Both work today.
- The runner image changes about weekly, which adds about 4 minutes of configure time to the next run.
