# Progress

Short status for starting a session. The full history to 13 November 2026 (run numbers, failed attempts, how each problem was solved), and the long "Now" section as it stood on 23 November 2026, are in `docs/progress-archive.md`; read it only when you need a finished item's details. Keep this file short: when an item is done, replace its working notes with one line and put the detail in its design note's "As built" section.

## Now

- **Next: Phase 6, a DSP review of all seventeen plugins** (user, 29 November 2026; no new plugin for now). For each plugin: is our DSP the usual and the best way (mainly CPU and efficiency); what sets the most used paid and free plugins of its category apart (up to 5 of each, third-party and DAW stock, never REAPER's own) and how ours compares; the category's rookie mistakes, checked in our code. Brief: `docs/research/phase6/BRIEF.md`; one research file per plugin there, plus `core.md` for `fancy-core`; then a plan, `docs/phase6.md`, grouped plugin by plugin. Decisions (user, 29 November 2026): notes first, no code until each item is approved; a faster or better engine that changes output becomes the default for new instances, and projects saved before it keep the old path through `stateVersion`; research run by parallel agents; leaders include DAW stock plugins. **All eighteen reviews are written** (30 November 2026: the seventeen plugins and `core.md`; the last thirteen in one session with no agents, as the user asked), and **the plan is `docs/phase6.md`**: the suite-wide patterns, an order of work (the per-plugin DSP revision P6-CORE-1 first, then the shared bit-exact items, then each plugin), every item in a table per plugin, and five decisions for the user. **The plan is approved** (user, 30 November 2026; section 4 of `docs/phase6.md`): one hidden DSP revision per plugin; steps 1 to 3 ship as **v1.7.5**; every item without *param* or *layout* is approved, those with them are deferred to step 6 for design notes; LIMIT-10 deferred; CORE-11 uses HIIR (after measuring), EXCITER-3 is our own; FIR-3's extra N/8 latency approved. **P6-CORE-1 (the DSP revision) is built and green** (30 November 2026, run 46397651319; As built in `docs/research/phase6/core.md`). **Step 2 is built and green** (CORE-2, 4, 5, 7, 10, run 46415013497; As built in `core.md`); CORE-8 moves to step 3, since it needs each plugin's revision. **Step 3, each plugin's bit-exact and correctness items**, in the order of `docs/phase6.md` section 3: **Comp done and green** (COMP-1, 2, 3 for every project; revision 1 for new instances: COMP-5 and CORE-8; run 46432712957; −14 % at defaults for saved projects, −23 % for new ones; As built in `docs/research/phase6/comp.md`; the Catch2 CPU reference now times a new instance, so "x Comp" figures divide by a faster Comp from this run on). **MultiComp done and green** (run 46460907221: MULTICOMP-1, 5, 11 and COMP-2's share for every project, revision 1 MULTICOMP-9; −21 % at Threshold 0 dB, −17 % compressing, −34 % on a mono bus; As built in `docs/research/phase6/multicomp.md`). MULTICOMP-7 moved to step 4, inside CORE-3 (user, 30 November 2026: not bit-exact after all). **Limit done and green** (run 46490731468: LIMIT-3 and the rest of 5 for every project; revision 1 LIMIT-1, 4, 7; −10 % at 4x with True peak, −14 % with oversampling off; LIMIT-1 is a hold at the smallest pending gain after a Lookahead or Style change, not the review's restart, model `docs/research/phase6/limit-model.py`; As built in `docs/research/phase6/limit.md`). LIMIT-8 goes to step 5. **Gate done** (run 46515685414: Windows green; the Mac's DSP tests and measurements passed, but its pluginval step failed twice to download pluginval (HTTP 618), so the next run's Mac pluginval covers it; GATE-1, 4, 5, 7, 13 for every project; revision 1 GATE-2, 3 and CORE-8; −24 % stereo, −31 % mono, −17 % at three bands; GATE-2 holds the level 25 ms and shortens Hold by as much, model `docs/research/phase6/gate-model.py`; GATE-9 dropped, it can't be bit-exact; As built in `docs/research/phase6/gate.md`). **GATE-12 = CORE-6** is still to do, once, for Delay, DS, Exciter, Gate and Kicker. **TS done and green** (run 46530982345: TS-2, 3, 4 for every project; revision 1 TS-5 = CORE-8; −40 % stereo, −42 % mono; As built in `docs/research/phase6/ts.md`). TS-6's measurement found Wet + Dry dipping up to 11 dB near 20 kHz with Clip oversampled: its fix changes the sound, so it goes to step 5. **DS and DS-Mini pushed, not yet green:** DS-1 (`LinearCrossover::setWantedBands`), 2, 3, 4, 5, 6 for every project; revision 1 DS-11 (Threshold and Range smoothed, DS-Mini following DS's revision, DSMINI-1); model `docs/research/phase6/ds-model.py`; tests `tests/DsP6Tests.cpp`, `tests/DsMiniP6Tests.cpp` against `tests/LegacyDeEsserV174.*`. DSMINI-2 (changes the sound with Auto on) goes to step 5. Then: DS's As built and CPU figures (`ds p6 cpu`), then **EQ**. The v1.7.5 manual names each plugin's new-instance-only fixes (listed in each design note's Phase 6 section). Start a fresh session every one or two items (user, 23 November 2026). The user moves installed builds to the default VST3 folder; REAPER does not scan `VST3-Dev`.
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
