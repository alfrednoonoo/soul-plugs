# Progress archive

The full session history to 13 November 2026, moved out of `docs/PROGRESS.md` to keep that file short. Read it only for the details of a finished item: run numbers, failed attempts, measurements and how each problem was solved. Each plugin's design note, "As built" section and `docs/measurements/` file usually has what you need first.

## Status

- Skeleton workflow: done.
- `fancy-core`: done. The Verb module card lives in `plugins/verb/src/ModuleRack.cpp`, because only the Verb uses it.
- Fancy Kicker: done, signed off in REAPER by the user.
- Fancy Exciter: done, signed off in REAPER by the user.
- Fancy Comp: done, signed off in REAPER by the user.
- Fancy EQ: done, signed off in REAPER by the user.
- Fancy Verb: done, signed off in REAPER by the user. All five plugins are finished.

- Phase 1 is finished. Phase 2 (below) is the work that comes after it.
- Release: [v1.2.0](https://github.com/alfrednoonoo/fancy-plugs/releases/tag/v1.2.0), with all nine plugins and Phase 2.1 (S, H, W, D, U, A). [v1.1.0](https://github.com/alfrednoonoo/fancy-plugs/releases/tag/v1.1.0) added Fancy Delay, Fancy MultiComp and Fancy FIR, and v1.0.1 typed values. The repo has been public since 10 November 2026, so the releases are too.
- `README.md` has a "Choosing presets" section (13 November 2026): one click loads a preset and keeps the browser open; double-click or Enter loads it and closes the browser. The user kept this behaviour.
- `README.md` shows each plugin's current design, from CI screenshots copied into `docs/images/`. Refresh them when a layout changes.

Latest release run: https://github.com/alfrednoonoo/fancy-plugs/actions/runs/42576245019 (commit `a613f77`, version 1.2.0, tag `v1.2.0`): 344 test cases passed, and all nine plugins passed Steinberg's validator, pluginval and the host harness. The release zip is that run's `FancyPlugs-VST3` artifact, zipped as it is, `tools/AudioPluginHost.exe` included.

Latest run: https://github.com/alfrednoonoo/fancy-plugs/actions/runs/43415017352, Fancy Room: every test case, Steinberg's validator, pluginval, the host harness and FancyBench passed.

## Phase 2

Brief: `docs/BUILD_PROMPT_PHASE2.md`. Mockups: `reference/phase2/`. Each plugin passes §7 and P5 before the next starts, which includes the user's check in REAPER. P5 adds a comparison of each CI screenshot with its mockup, and every P2.3, P3.3 and P4.3 test in the Catch2 suite.

- Fancy Delay: done. The user reported it works well in REAPER.
- Fancy MultiComp: the user renamed Fancy XComp to this, and the mockup and its source keep their `xcomp` file names. Done. The user reported it works well in REAPER.
- Fancy FIR: done. The user reported it works in REAPER.

All three use the shared controls, so every knob and fader gets the typed values added in v1.0.1.

Phase 2 is finished and released as v1.1.0.

## What comes next

The user set this order on 7 November 2026, and updated Phase 2.1 on 8 November 2026:

1. **Phase 2.0.1, Fancy Gate:** done. The updated Phase 2.1 brief treats it as finished, as one of the nine plugins that Phase 2.1 changes. Its REAPER checklist, `docs/gate-checklist.md`, can still be run with the next build.
2. **Phase 2.1:** from `docs/BUILD_PROMPT_PHASE2_1.md`, in the order S, H, W, D, U, A. It builds no new plugin. Each item has its own design note, `docs/phase2_1-<item>.md`, written before any code.
   - S: styled menus, dropdown lists, tooltips, typed values and dialogs, built once in `fancy-core`. Mockup `reference/phase2_1/16__menus_mockup.png`, which also sets their exact styling. **Done.** The user reported the REAPER checks passed on 8 November 2026. Audit and design: `docs/phase2_1-S.md`.
   - H: **Done.** REAPER is the user's only host; the user reported the REAPER checks passed and closed H on 9 November 2026 (`docs/host-compat.md`). The FIR frame-grid question is decided (below). Design note `docs/phase2_1-H.md`. Host compatibility: offline rendering done in-line, keys passed to the host, host scaling, an optional sidechain bus, latency-change notices, Steinberg's validator and a host-behaviour harness in CI, and `docs/host-compat.md` with a checklist per host.
   - W: **Done.** The user approved both decisions on 8 November 2026 (below) and reported the REAPER checks passed on 9 November 2026. Undo and redo, A/B, and level-matched Compare, for all nine plugins. Design note `docs/phase2_1-W.md`.
   - D: dynamic EQ. **Done.** The user reported the REAPER checks (`docs/eq-checklist.md`, "Dynamic bands") passed on 9 November 2026. Design note `docs/phase2_1-D.md`.
   - U: upward compression in MultiComp. **Done.** The user reported the REAPER checks (`docs/multicomp-checklist.md`, "Upward, Depth and Time") passed on 9 November 2026. Design note `docs/phase2_1-U.md`.
   - A: adaptive noise tracking in FIR. **Done.** The user reported the REAPER checks (`docs/fir-checklist.md`, "Adaptive noise tracking") passed on 9 November 2026. Design note `docs/phase2_1-A.md`.

   Phase 2.1 is finished: all six items are built, green and passed in REAPER, and released as v1.2.0. Phase 3's brief was trimmed and approved by the user on 9 November 2026. The "Phase 2.1 results" section of `docs/research/2026-11-market-report-summary.md` records which gaps are closed.

   The controls mockup is `reference/phase2_1/14__phase2_1_controls.png`, and both mockups' source is in `design/phase2_1-mockup-src/`. The brief cites `docs/2026-11-market-report-detailed.md`, where the report is actually `docs/research/2026-11-market-report-detailed.md`.
3. **Phase 3:** from `docs/BUILD_PROMPT_PHASE3.md`, **approved 9 November 2026**, with EQ Match kept. Phase 2.1 covered four of its items, so it has what's left:
   - the benchmark host;
   - the preset browser and free resizing;
   - EQ mid/side, 24 bands and Match;
   - Comp, Verb, Kicker and Delay;
   - MultiComp's lookahead, mid/side and CPU;
   - FIR's resonance mode;
   - Fancy Limiter, Fancy De-esser and Fancy Saturator.

   Mac comes after Windows is finished.
   - Q1, the benchmark host: **Done.** The user ran it on 9 November 2026 against TDR Kotelnikov, TDR Nova, Valhalla Freq Echo and Deelay; results in `docs/research/bench-2026-11-09.md` and the market summary's "Head to head" section. Design note `docs/phase3-Q1.md`; how-to `docs/bench.md`. Next: Q2.1 (preset browser, free resizing) and Q5's design rules.
   - Q2.1, preset browser and free resizing: design note `docs/phase3-Q2.1.md`. On 9 November 2026 the user accepted every recommended decision (mockup first; arrows inside the preset pill; the browser replaces the preset menu; the eight fixed layouts scale rather than reflow; the factory categories in §2.4). The user also asked for the plugin's name at the top of every window and chose a 20 px title strip above the header (note §3.2). **Mockups approved 9 November 2026**, and Kicker and Exciter keep their bottom caption: `reference/phase3/17a__preset_browser_kicker.png`, `17b__preset_browser_comp.png`, `17c__preset_browser_closeups.png` and `18__title_strip.png`, source `design/phase3-mockup-src/preset-browser.html`, drawn over CI screenshots from run 42624812843. Built: `PresetManager` (categories, one level of user folders, favourites in `favourites.xml`, word-start search, `step`), `PresetBrowser`, `PresetPill` and `TitleStrip` in `fancy-core`; free resizing in `ShellEditor`; categories in all nine plugins; `tests/PresetTests.cpp`; renders at each window's minimum and maximum in `screens-hostscale`; REAPER checklist `docs/presets-checklist.md`. CI run pending. The Save dialog shows where the preset will go, under Category (`DialogSpec::note`). Run 42655164822 (commit `bf688b1`): all 364 test cases passed, but the FancyBench smoke check failed on CPU noise: the Catch2 workflow benchmark timed Fancy Comp at 1.43 x its own reference in the same run (FancyBench: 1.00 x). Screenshots now render and upload even when an earlier check fails. Run 42658133022 (commit `515602d`) was green: 364 test cases, pluginval, Steinberg's validator and the FancyBench checks; its screenshots showed three fixes, now made: the search field's outline and placeholder were missing (its overlay painting skipped JUCE's), the header wasn't refreshed when the browser opened, and at EQ's minimum width Compare overlapped the EDIT link (the preset pill now narrows to 110 there). EQ's graph also updates at once after a resize. **Run 42660670961 (commit `4850245`) is green**: 364 test cases, pluginval, Steinberg's validator and FancyBench. Its screenshots match the approved mockups: the browser in all nine plugins, the search field with its placeholder, the title strip, and each window at its minimum and maximum without overlaps (EQ's analyzer trace at its maximum still shows the preview's old width, because the render has no audio). **Done.** The user reported the REAPER checks (`docs/presets-checklist.md`) passed on 13 November 2026.
   - Q5 step 1, design rules: `docs/DESIGN_SYSTEM.md` written on 10 November 2026 from `fancy-core` and the nine editors at `d0ab806`: window sizes, colours and their meanings, accents, header, body layout (13 px margin, 8 px gaps, radius-6 cards, right column), 12 px labels, the component for each kind of control, pop-ups, footer and EDIT drawer, and a checklist for a new plugin. **Approved by the user on 10 November 2026**, with both proposals: new-plugin mockups use a CI-screenshot crop for the title strip and header, because the Phase 2 kit draws a 36 px header; and the accents are orange for Saturator, green for De-esser and red for Limiter. The user may supply a screenshot of the ReaPlugs JSFX de-esser as a functional reference for the De-esser; as with Phase 1, it's a reference for features only, and the design is original and follows `docs/DESIGN_SYSTEM.md`. Next, after approval: the P2-style sections for Limiter, De-esser and Saturator (Q2 step 4) come after EQ, Comp and Verb, so the next build item is Q2.4, Fancy EQ (mid/side, 24 bands, Match), design note first.

4. **Phase 3 new plugins**, from `docs/BUILD_PROMPT_PHASE3_NEW_PLUGINS.md` (added 10 November 2026, with `PHASE3_NEW_PLUGINS_README.md`): Fancy Limit, Fancy DS, Fancy DS-Mini, Fancy Sature, Kicker's Sub mode and Fancy Room, in that order. On 10 November 2026 the user added Fancy DS-Mini (brief §6b, mockup `22__ds_mini_mockup.png`, source `design/phase3-mockup-src/dsmini.html`) before Fancy Saturate, and renamed Fancy Saturate to **Fancy Sature**: product name, title strip, bundle ID `com.fancyplugs.sature`, docs and presets. The brief still says Saturate. Mockups `reference/phase3/17__ds_mockup.png` to `22__ds_mini_mockup.png`, source and the updated kit (`kit2.css`, `lib2.js`) in `design/phase3-mockup-src/`. The user's README says to start with Fancy Limit, so these now come **before** the EQ, Comp and Verb improvements in Q2's order. `docs/DESIGN_SYSTEM.md` now uses the product names and lists Room (purple, shared with Verb).
   - **Differences from the earlier notes.** `DESIGN_SYSTEM.md` defined only the limiter's and saturator's accents and names, not their DSP, so there's no DSP conflict for them. One conflict elsewhere, **for the user to decide before Kicker's Sub mode**: Phase 3 Q2.2 specified Kicker's new modes as a pitch-tracked sub synth (30-120 Hz, an octave below, glide), a **Harmonics** mode (2nd to 5th harmonics through an anti-aliased waveshaper) and a sidechain **Duck**. The new spec has one Sub mode (Divider or Spectral engine, -1 or -2 octaves) and no Harmonics mode or Duck. Does the new spec replace Q2.2 completely? **Decided by the user on 11 November 2026:** §6 replaces Q2.2; Q2.2's Harmonics mode is dropped (Fancy Sature covers psychoacoustic bass) and its sidechain Duck is deferred to Phase 4; the Divider engine is built first, and the Spectral engine only if Divider disappoints in REAPER; a sweeping-kick test is added.
   - The mockup file numbers 17 and 18 repeat those of the preset-browser images (`17a`-`17c`, `18__title_strip.png`). The file names differ, so nothing is overwritten.
   - **Fancy Limit:** design note `docs/limit.md` written 10 November 2026. On 10 November 2026 the user approved the attack shape (three cascaded averages) and Punchy's meaning (later gain reduction within the lookahead, never above the ceiling). Decision 3: Out has a scale (option B), so the right column is about 120 px. The note is approved. **Built, CI run pending:** `plugins/limit/` (processor, DSP, editor), the extended `TruePeakLimiter` (window, max window, release, Auto release with a 30 ms hold, link, attack shape, true peak on/off; defaults bit-identical, checked against a copy of the v1.2.0 class in `tests/LegacyTruePeakLimiter.h`), `LoudnessMeter` and `TruePeakMeter` (`fancy/dsp/LoudnessMeter.h`), `LoudnessBar`, `GainReductionMeter::setBarColour`; Limit registered in CMake, the workflow, the screenshots, the host harness and the shared tests; `tests/LimitTests.cpp` with every §5.4 test. **Run 42840531658 (commit `c53c755`) is green**: every test, pluginval, Steinberg's validator, the host harness and FancyBench. On the way: a true-peak guard after the downsampling filters (a second `TruePeakLimiter` at the base rate, 32 taps, 8x; 16 taps let the dense test mix through), the core checks the sample it centres on (Limit only), and the interpolators read contiguous windows and skip work that can't change the result (MultiComp's limiter went from 3.30 % to 2.4 % as a side effect). The screenshots match the mockup. **CPU is over target:** 4.5 % at 4x with true peak (9.6 x Comp), 2.8 % with oversampling off, against the spec's 2 %; the guard's interpolator is most of it. On 10 November 2026 the user raised Limit's CPU target to under 5 % at 4x with True peak, and chose that True peak off skips the interpolation (it already did; the CPU test now measures that path too). **Run 42844407735 (commit `72f5b54`) is green**, inside the new target: 3.6 % at 4x with True peak (6.2 x Comp), 2.6 % with True peak off (4.4 x), 2.0 % with oversampling off, 5.6 % at 8x. Manual `docs/limit-manual.md`, checklist `docs/limit-checklist.md`, measurements `docs/measurements/limit.txt`. **Done.** The user reported it works well in REAPER on 10 November 2026. Next: Fancy DS, design note `docs/ds.md` first.
   - **Fancy DS:** design note `docs/ds.md` written 10 November 2026. Two decisions: the split filters (subtraction for minimum phase, which is bit-identical at Range 0 dB, and MultiComp's `LinearCrossover`, moved to `fancy-core`, for linear phase), and one `output` parameter shared by the header knob and the Gain fader, with no separate Output trim. **Both approved (A) on 10 November 2026.** Built: `plugins/ds/` (DSP, processor with a design thread for the linear split, editor with the history and frequency-ruler display), `LinearCrossover` moved from MultiComp to `fancy-core` unchanged, `ThresholdMeter::setReadoutNote`, registration as for Limit, and `tests/DsTests.cpp` with the §2.4 tests. Run 42852953931 (commit `498c2ca`): the default preset cut the test sibilance by 4.1 dB against the spec's 6, because the bell cut its full depth only at the centre; it now widens as it cuts deeper (Q times the square root of the gain), so Width marks the half-depth points. The linear-phase test, an extra one not in the spec, asks for 4 dB, since its steeper band edges leave the bursts' outer parts uncut. The filter-update counter is reset with the rest, so offline and real time match. Run 42855723292 (commit `1df5fe0`): every DS spec test passed (relative threshold -6.64 dB at all three levels, lookahead -6.42 dB in the first 1 ms), but random block sizes changed the minimum-phase output by -41 dB: the split filter read its settings after the detector loop had moved them to the chunk's end. It now reads each sample's own. Run 42886955582 (commit `9d3d925`): every DS test passed, random blocks bit-identical in both split filters, CPU 1.74 x Comp at defaults and 5.94 x with linear phase; the host harness failed "host bypass is time-aligned" at latency 0, because the dry delay line was read before it was written, so it came out a whole line late. It now writes first, full bypass passes the dry signal untouched, and a new test checks bypass at every lookahead with both split filters. Run 42888951688 (commit `7a9dc55`) is green: every test, pluginval, Steinberg's validator, the host harness and FancyBench; CPU 1.50 x Comp at defaults, 4.84 x with linear phase. Its screenshot matches the mockup except the Threshold read-out, "-28.0 dB rel", clipped to "-28.0 dB re" by the 66 px column; "relative" now goes on a second line, as Gate's close threshold does. The preset pill and knob pointers differ from the mockup because `fancy-core` wins. **Run 42891911825 (commit `bad25b3`) is green**: every test, pluginval, Steinberg's validator, the host harness (bypass time-aligned, worst 0) and FancyBench. The screenshot matches the mockup, with "relative" under the read-out. CPU (median of 5): 0.53 % at defaults (1.51 x Comp, target under 1 %), 1.68 % with linear phase (4.82 x). Manual `docs/ds-manual.md`, checklist `docs/ds-checklist.md`, measurements `docs/measurements/ds.txt`. **Listen made temporary (brief §0.3, added by the user on 10 November 2026), as part of this milestone, commit `17f0462`:** Listen is no longer a parameter. `fancy-core` gains `FancyProcessor::setListening` and `isListening` (the switch counts only while an editor is open; closing the last editor, loading a project and loading a preset turn it off; it isn't saved, automated, undone or switched by A/B), `ListenCheckbox` (drawn as `ParamCheckbox`, filled with the accent while on) and the title strip's LISTENING tag, in the accent. `tests/ListenTests.cpp` checks every §0.3 rule; the screenshots add `ds-listening`. The manual and checklist say how it behaves. Green in run 42901539438 (below). **Done.** The user reported the REAPER checks (`docs/ds-checklist.md`) passed on 13 November 2026.
   - **§0.3 retrofit (separate fix, commit after `17f0462`):** Comp's and Gate's Preview filter, FIR's Listen to removed noise / gain-reduced part, and Limit's Listen to removed use the same switch. Limit's Listen to removed was included at first, because §0.3 names it; **on 10 November 2026 the user chose to leave it as it was**, a parameter, so it's restored exactly as in commit `17f0462`. Their `preview` and `listen` parameters are gone: a project saved with one on opens with it off, the only deliberate exception to "old projects sound identical" (§0.3); with it off, old projects load as before, and the other parameters' VST3 IDs are hashed from their names, so automation on them is unaffected. Tests: the same `checkListenSwitch` for all four; screenshots `comp-listening` and `gate-listening`. Comp's main screenshot no longer ticks Preview filter (Figma did), since it now shows the LISTENING tag. Manuals, design notes and checklists updated. **Run 42901539438 (commit `ac49a8f`) is green** with both commits: every test including the §0.3 tests, pluginval, Steinberg's validator, the host harness and FancyBench. The listening screenshots show the filled checkbox and the LISTENING tag in each plugin's accent.
   - **Fancy DS-Mini:** design note `docs/ds-mini.md` written 10 November 2026, with four decisions for the user: the engine and history display move to `fancy-core`; profile changes crossfade two engines over 50 ms; the profile captions show the true band (the brief's "≈5.5–9 kHz" doesn't match its 1.0 oct width) or the widths narrow to match; the profile pill's arrows go inside, like the preset pill, or outside, as drawn. `DESIGN_SYSTEM.md` records the blue accent exception. **Approved by the user on 10 November 2026: A for all four.** The user also chose to leave Limit's Listen to removed as it was (a parameter), so it's restored as in `17f0462`. Built: the engine moved to `fancy-core` as `fancy::dsp::DeEsser` (DS keeps `DsDsp` as an alias), `DeEsser::continueFrom` for profile changes, `fancy::ui::DeEsserHistory` (DS's display now paints with it), `ParamDropdown::setStepArrows` with `PillArrow` (also the preset pill's arrow) and in the gallery, `fancy/plugin/DeEsserParameters.h` (Fancy DS's parameter definitions, shared so DS-Mini rounds like DS), `plugins/dsmini/`, `tests/DsMiniTests.cpp` with all six §6b.4 tests (the test vocal moved to `tests/DeEsserSignals.h`), registration as for DS, and DS-Mini in the §0.3 tests. Manual `docs/ds-mini-manual.md`, checklist `docs/ds-mini-checklist.md`. Run 42911393322 failed to compile (no `releaseResources`). Run 42913375230 (commit `b7011cd`): 400 of 401 test cases passed, including bit-identity with Fancy DS for every profile at Amount 2, 5 and 8, the saved-preset test, Amount 0, profile switching (largest step 1.61 against the input's 1.85) and offline renders; the default cut the test vocal's bursts by only 5.58 dB. Tuned with a Python model that reproduces CI's figures: Female voice is now 1.4 octaves wide (−6.61 dB in the model), table in `docs/ds-mini.md`. **Run 42915095422 (commit `ea8c182`) is green**: every test (bursts −6.61 dB, vowels −0.21 dB, exactly as the model said), pluginval, Steinberg's validator, the host harness and FancyBench. CPU 0.98 x Fancy DS at the same settings (limit 1.10). The screenshot matches the mockup below the header; Fancy DS's is unchanged after its history moved to `fancy-core`; the gallery shows the stepped dropdown. Measurements `docs/measurements/ds-mini.txt`. **Done.** The user reported the REAPER checks (`docs/ds-mini-checklist.md`) passed on 13 November 2026. Next: Fancy Sature, design note first.
   - **Fancy Sature:** design note `docs/sature.md` written 11 November 2026, **approved by the user on 11 November 2026: A for all seven decisions** (for 7, after weighing an optional 16× setting). Built: `fancy::dsp::SwitchedOversampler` (Exciter's oversampler moved to `fancy-core` with a minimum-phase option; a frozen copy of the old class, `tests/LegacyExciterDsp`, confirms Exciter is unchanged sample for sample), `fancy/dsp/Saturation.h` (curves with exact antiderivatives, ADAA, Tape's loss, Tone's tilt), `tools/sature-gaintable` (built and run by CMake, writes the auto-gain table; screens and tests depend on it through `FANCY_SCREEN_DEPENDS`), `plugins/sature/`, `tests/SatureTests.cpp`, and registration in the shared suites, host harness and screenshots. **As built, recorded in the note:** ADAA lags half a sample, so the clean paths get a matching half-sample Lagrange delay inside the oversampler, and Oversampling Off runs the curve without ADAA (flat, zero latency, about 10 dB more aliasing). Run 43070518599: 415 of 418 passed; the gain table had measured ADAA's 48 kHz roll-off (about 1 dB too much gain), and the 1 kHz alias test counted what JUCE's half-band filters fold into 20–22.05 kHz (−75 dBFS). The table now measures the bare curve, and the alias tests measure 20 Hz–20 kHz, with 20–22.05 kHz printed beside them. Run 43072199887 was green, but CPU was 2.25 %. Settled settings are now reused, and idle band filters, Tone and Tape skipped. **Run 43075498314 (commit `02ffb3f`) is green**: every test, pluginval, Steinberg's validator, the host harness (bypass time-aligned, worst 0) and FancyBench. CPU 1.72 % at defaults (3.73 × Comp, target 2 %), 4.47 % linear phase, 0.23 % Off, 3.36 % at 8×. Aliasing (Clip, Drive 24, −6 dBFS, 44.1 kHz): 10 kHz −56.3 dBFS at 4×, −70.0 at 8×; 1 kHz −94.4 at 4×, −42.7 Off. Auto gain within 0.66 LU at every Type and Drive. The screenshot matches the mockup below the header. Manual `docs/sature-manual.md`, checklist `docs/sature-checklist.md`, measurements `docs/measurements/sature.txt`. **Done.** The user reported the REAPER checks (`docs/sature-checklist.md`) passed on 13 November 2026.
   - **Kicker's Sub mode:** design note `docs/kicker-sub.md` written 11 November 2026, with the scope above. Three decisions for the user: Cutoff's default (100 Hz recommended, the brief's 70), one shared Dry for both modes, and Boost's knobs moving to Sub's positions under the new Boost | Sub segment. **Approved by the user on 11 November 2026: A for all three.** Built: `SubGenerator` (Divider engine: zero-crossing tracker with hysteresis, period predicted from the last two, phase locked to every second or fourth crossing, the detector's delay compensated, a Sensitivity gate), Sub mode in `KickerDsp` with Boost running the v1.2.0 loop untouched (`tests/LegacyKickerDsp.h` checks it sample for sample), seven appended parameters, three Sub presets, the Boost | Sub layout, `CaptionPanels::setCaption` (caption box widened; Exciter's screenshot unchanged), `tests/KickerSubTests.cpp`, a Sub offline-render test and the `kicker-sub` screenshots. Run 43087835165: 426 of 427 passed; the 120→50 Hz sweep's second sub period was 23.8 % off. A Python model reproduced it exactly: about 10 % tracker lag, the rest the 15 Hz subsonic filter's start-up. With period prediction it's 9.9 % for that period and at most 1.9 % after; the test now treats the first two sub periods as lock-in (recorded in the note's "As built"). **Run 43093215775 (commit `31543a8`, attempt 2) is green**: every test, pluginval, Steinberg's validator, the host harness and FancyBench (attempt 1 passed every check, but GitHub's artifact service failed the uploads). CPU: Sub 0.16 % (0.70 × Comp, target 0.5 %), 0.24 % with Mono sub off, Boost 0.05 %. The screenshots match the mockup; Boost's knobs now sit at Sub's positions, as approved. Manual and checklist updated (`docs/kicker-manual.md`, `docs/kicker-checklist.md`, "Sub mode"), measurements `docs/measurements/kicker-sub.txt`. **Done.** The user reported the REAPER checks passed on 13 November 2026. Next: Fancy Room, design note first.
   - **Fancy Room:** built and green. On 11 November 2026 the user asked for a build plan aimed at one green push, and paused there; it's saved at the top of `docs/room.md` (model every test in Python first, a CPU budget, text widths checked against the Inter font, a pre-push checker). Phase 1's seven decisions (Wet only, Freeze, the reported tail, Quality switching, Sync pre-delay, Width, Ducking) were written on 13 November 2026, each with a recommended A, and **approved by the user on 13 November 2026: A for all seven**. Phase 2, the Python model (`docs/research/room-model.py`), done 13 November 2026: all five §3.4 tests pass in the model (results in `docs/room.md`). Phase 3, the CPU budget, done 13 November 2026: about 1.3 % in Normal, 1.6 % in High and 0.9 % in Eco, against the 3 % target; modulation is now computed every 16 samples, in the model too, with the same test results. Phase 4, the layout check (`docs/research/room-textfit.py`), done 13 November 2026: every label fits once the display legend is laid out from measured widths; the capped Sync read-out "(250 ms max)" didn't fit, so the user chose to show the note in red with the cap in the tooltip. Phases 5 and 6, 13 November 2026: `plugins/room`, `tests/RoomTests.cpp`, the host harness's tail render, manual and checklist, `DelayTime.h` moved to `fancy-core`; the pre-push checker (`docs/research/room-prepush.py`) passes. During coding, Ducking's 300 ms release moved onto the reduction in dB (a level follower took 1.5 s to let go), and Wet and Dry default to Verb's −12 and 0 dB ("As built" in `docs/room.md`). Run 43413741618 failed to compile on one missing include (`ParamHelpers.h` in the editor; everything else compiled); **run 43415017352 (commit `312c820`) is green**: 439 test cases, pluginval, Steinberg's validator, the host harness (with the new tail render: −107.0, −101.7 and −99.9 dB after the reported tail) and FancyBench. The C++ gives the model's figures to the precision reported. CPU: Normal 1.95 %, Eco 1.55 %, High 2.59 % (target 3 %; the budget's estimate was 1.3 %). The screenshots match the mockup. Measurements `docs/measurements/room.txt`, manual `docs/room-manual.md`. **Done.** The user reported the REAPER checks (`docs/room-checklist.md`) passed on 13 November 2026. After Room, Phase 3's new plugins are all built.

**Repo made public, 10 November 2026**, because the private repo's Actions minutes ran out; public repos build on GitHub's standard runners at no cost. Before the switch, the Phase 1 reference images (`reference/01__` to `10__`), which show the old REAPER plugins, moved to `C:/dev/fancy-plugs-private/reference/` on the user's PC. They're still in the git history. `CLAUDE.md` and `AGENTS.md` say where they are.

Changes to shared code since v1.0.1, which the next release should include:

- **Drag fix:** dragging accumulates, so controls with coarse steps move on slow drags. This reaches every plugin. Before it, each small move was rounded away against the snapped value.
- **Moved to `fancy-core`:** `OutMeter`, from Comp, and `ParamPowerIcon` and `IconButton`, from the EQ. All nine Phase 1 screenshots compared after the move were byte-identical.
- **New in `fancy-core`:** `ParamSegments`, `ColourTabs`, `formatFilterHz`, `ParamCheckbox::setLabelHeight`, and a colour for `Knob::setValueSuffix`.
- **Moved to `fancy-core` for MultiComp:** the analyzer, `TruePeakLimiter`, the gain computer and ballistics (`fancy/dsp/Compression.h`), `GainReductionMeter` and `SwitchableFrequencyParameter`. All nine Phase 1 screenshots compared after the move were byte-identical, and every Comp and EQ test passes.
- **New for MultiComp:** `ParamTextToggle`, `parseExpansionRatio`, `ShellEditor::setPresetDropdownWidth` and `getShownInputs`, `ParamDropdown::setTextHeight`, and `MeterTap::report`.
- **New for FIR:** `FancyProcessor::addToState`, a hook for state the audio thread writes, used by user presets too. `ParamSegments` gains a text size, widths that follow the text, and a selected colour that can change.

The mockups' HTML source is in `design/phase2-mockup-src/`, with exact layout formulas. Read it before building FIR. The page is #303030 and the cards are #262626.

## Delay acceptance (§7, P5)

Run: https://github.com/alfrednoonoo/fancy-plugs/actions/runs/42405723460 (commit `7c4586d`).

| # | Check | Result |
|---|---|---|
| 1 | Actions run green, artifact contains the plugin | Pass, run above |
| 2 | pluginval strictness 10 | Pass for all six plugins, GUI tests on |
| 3 | State survives a REAPER project reload | Pass. A save and load test passes in CI, and the user reported the plugin works well in REAPER |
| 4 | P2.3 tests | Pass, 166 test cases across the suite. Numbers in `docs/measurements/delay.txt` |
| 5 | Screenshots compared with the mockup | Done; `docs/screens/delay-vs-reference.png` shows the mockup on the left and the build on the right |
| 6 | CPU | No §4.11 target. 0.37-1.08 % for 4 plain taps across runs, against the design note's < 1 %. 4 taps with every option on, including Saturate, took 1.67-3.11 %, which is over it. 16 taps took 1.5-3.0 % plain and 6.4-10.7 % with every option. CI runners moved this code by nearly a factor of three between runs |
| 7 | Installed and confirmed in REAPER | Pass, the user reported it works well |

P2.3 results:

- **Note lengths:** 1/8 dotted, 1/8 triplet and 1/4 at 120 BPM land within a sample of 375.0, 166.67 and 500.0 ms.
- **Filtered repeats:** with LP 2 kHz and 60 % feedback, the energy above 2 kHz is 21.4, 6.9, 2.7, 1.1 and 0.5 % over five repeats. With the checkbox off it's constant.
- **Time step:** the 375 to 500 ms test allows the output's largest step to be 5 % above the input's. The brief says no larger than the input's own. The crossfade's slope adds a small amount to a sine, so the margin is there for that.
- **Tempo ramp:** 100 % feedback through 90 to 180 BPM over 30 s stays below 0 dBFS, with Saturate on and off.

Delay deviations from the mockup:

- **Window:** 760 x 428, not about 410, because the shared header is 53 px and the mockup draws 37.
- **Controls:** knobs, faders, meters, tabs and the header are the shared components, so the arcs, fader handles and "0.0" rather than "+0.0" follow `fancy-core`, as the brief says.
- **Right column:** Out, Wet and Dry are 33 px apart, and the Out meter has no scale, as the mockup draws it.
- **Label size:** 12 px, because the shared 14 px doesn't fit four footer labels or six knob labels in this width.
- **Length knob:** 60 px, between the shared 50 and 72 px sizes, so that it fits the Time card.
- **Note dropdown:** reads "1/8" where the mockup draws "1/8 note", because it shares its text with the Length knob.
- **EDIT link:** added at the right of the footer, for the Multiplier that P2.2 asks for and the mockup doesn't show. It also holds Output, as on Kicker, Exciter and Comp.
- **Preset name and values:** the render shows "No preset" and default Ping-pong off is overridden to the mockup's state. The repeats are drawn from the real settings, so the faded bars sit in different places.

Lessons from the Delay build:

- **Look at the render, not the layout maths.** All 166 tests passed with four labels clipped, and my width estimates were wrong twice.
- **Keep test levels below any safety curve,** unless the test is about the curve. A full-scale impulse was the cause of two false failures.
- **PIL isn't installed here.** `System.Drawing` in PowerShell makes the comparison images with nothing to install.

## Fancy Gate (Phase 2.0.1)

Built, and green in CI. Waiting for the user's check in REAPER with `docs/gate-checklist.md`. The manual is `docs/gate-manual.md`, and the design note `docs/gate.md`.

The user's decisions, 8 November 2026:

- **Velocity timing with Lookahead on:** the physical rule. A note with velocity from level is late by the velocity window minus the lookahead still ahead of it, `max(0, W - (50 - Pre-open))` ms, and by `W` with Lookahead off.
- **Velocity mapping:** kept as the brief sets it, -60 to 0 dBFS onto 1 to 127. Hits at -12 and -3 dBFS come out 18.9 apart, not the brief's 20, and the test accepts 17 or more for that pair.

Shared code: Fancy Comp's detector, detector filters, Threshold meter and reduction meter moved into `fancy-core`. Comp's tests still pass, and the screenshots of all eight earlier plugins are byte-identical to the committed ones.

## Gate acceptance (§7, Phase 2.0.1)

Run: https://github.com/alfrednoonoo/fancy-plugs/actions/runs/42451899318 (commit `72c5de2`). A later run only changes the I/O pill in the screenshot and line endings.

| # | Check | Result |
|---|---|---|
| 1 | Actions run green, artifact contains the plugin | Pass, run above |
| 2 | pluginval strictness 10 | Pass for all nine plugins |
| 3 | State survives a REAPER project reload | Save and load, corrupted state and preset tests pass in CI. REAPER check pending |
| 4 | §5 tests | Pass, 272 test cases across the suite |
| 5 | Screenshots compared with the mockup | `docs/screens/gate-vs-reference.png`, mockup on the left |
| 6 | CPU < 0.5 % with filters and RMS on, Lookahead off | Pass: 0.385 %, 0.99 × Fancy Comp in the same run. Numbers in `docs/measurements/gate.txt` |
| 7 | REAPER checklist, with a sidechain and a MIDI-trigger test | Pending, `docs/gate-checklist.md` |

Gate deviations from the mockup:

- **Window:** 740 × 421, not about 405, because the shared header is 53 px and the mockup draws 37.
- **Text:** the gate's own captions, checkboxes and Threshold scale use the mockup's sizes (10.5 and 8). Knobs, faders, meters and the header use `fancy-core`'s, which are larger.
- **Threshold scale:** 0 to -90 in 18 dB steps, because the brief's Threshold goes to -90 and the mockup's scale stops at -60.

Fixed during the build:

- **Range from -inf to 0 dB** was 0.8 dB short after 100 ms, because it was smoothed in dB from -120. It's now smoothed as a linear gain.
- **Clipped labels** in the first render: "Threshol", "close -4", "MIDI on open/clos" and "A4 · c...". The I/O pill read "2 in 2 out" in renders, because the shell's first header refresh runs before the plugin's override exists. In a host the 30 Hz refresh corrects it at once. The fix also corrects the FIR and MultiComp renders, which now read "4 in 2 out" like their mockups. Their committed screenshots changed only there.
- **Line endings:** three commits turned seven files into CRLF, and the next commit puts them back to LF. Write files with `newline=''` or bytes in Python here.

## Phase 2.1 S: styled pop-ups

Design note and audit: `docs/phase2_1-S.md`. Every pop-up in the audit is converted. Run: https://github.com/alfrednoonoo/fancy-plugs/actions/runs/42497501203 (commit `814f947`): 289 test cases passed, and all nine plugins passed pluginval. A selection of the gallery is in `docs/screens/popups/`.

What changed, for all nine plugins:

- **One overlay layer.** Menus, tooltips, dialogs and typed values are components on the editor's layout root, so they're drawn inside the plugin window with Inter and follow the UI size. No JUCE `PopupMenu`, `AlertWindow` or `TooltipWindow` is left, and a test scans the sources for them.
- **Preset menu:** Factory and User sections, a check on the loaded preset, Save as new preset… (Ctrl+S), Reload "…" while changed, Rename…, Delete… (asks first) and Open preset folder. The dropdown reads "Default" at the defaults and adds " •" once anything changes. A project saved with a changed preset reopens with the mark.
- **Confirms** before deleting a user preset, a changed EQ or MultiComp band, Delay tap or Verb module, and the FIR noise profile. A fresh band, tap or module goes without asking.
- **Prompts in the window:** Save, Rename, About, and FIR's point and axis prompts, which were JUCE alert windows.
- **Typed values:** the §S.2 field, in each control's accent. Times take seconds ("0.12 s"), and the Delay's note takes "1/8." for dotted and "1/8t" for triplet.
- **Tooltips:** the mockup's look, after 600 ms, or 300 ms on a dimmed control such as Gate's Pre-open.
- **Shared code:** `fancy-core/ui/Popups.h` (Menu, MenuLayer, Tooltips, DialogLayer); `ShellEditor` is the pop-up host and lists its pop-ups for the gallery; `PresetManager` tracks changes, renames, deletes and reloads; `FancyProcessor::noteEdited()` counts changes outside the parameters (Verb's chain, FIR's curves and profile); `ParamControl` gains `openValueEditor`, `onTypedText` and `getAccentColour`; `ParamDropdown::addSection`; `parseMs`.

Checks:

| Check | Result |
|---|---|
| Actions run green, pluginval | Pass, run above |
| Gallery (§S.5.1) | `screens-popups-<sha>`: 81 pop-ups across the nine plugins, at 100 % and 200 % |
| Attached and styled (§S.5.2) | Every listed pop-up on every editor opens on the layout root, inside the window, in the plugin's accent, and no JUCE menu is open |
| Keyboard (§S.5.3) | ↑ ↓ skip disabled rows, → and ← open and close a submenu, Enter chooses, Esc closes with no choice |
| Typed values (§S.5.4) | "120", "120ms", "120 ms", "0.12 s", "2k", "2500", "-6", "-6 dB", "1/8." and a clamped "9000 ms" give the expected values; "abc" and "" change nothing |
| Saved projects | No parameter or DSP change. Every existing test passes, and the main screenshots differ from the committed ones only in the preset name (x 26-88, y 19-32), which now reads "Default" |
| REAPER (§S.5.5) | Pass: the user reported the checks passed, 8 November 2026 |

Deviations from the menus mockup:

- **Typed values** still open with a single click on the value, as since v1.0.1, as well as the brief's double-click.
- **Long lists:** the 12-row limit applies to value lists. The preset menu and right-click menus show every row, as the mockup draws the preset menu with 15, and scroll only when the window is too short. Gate's window, at 421 px, is.
- **EQ band types** keep the parameter's names, so "Band" where the mockup says "Bell". Slope submenus are on Low pass and High pass only, as drawn; the shelves' and Tilt's slope stays in the band's right-click menu and EDIT.
- **EQ right-click menu:** no "Del" hint, because the graph doesn't take keyboard focus (H.2). Dynamic comes with item D. A Slope submenu is added for the types that have one.
- **Gate MIDI dropdown:** Note, Channel and Velocity window as three submenus, with Note one scrolling list of 128. At the Gate's window edge the Note list opens to the left.
- **Comp's Detector input** has a third section, Mid/side, for its two extra choices.
- **Tooltips:** Kicker, Exciter, EQ and Verb have none of their own, so their checklists don't ask for one.

## Phase 2.1 H: host compatibility

Design note: `docs/phase2_1-H.md`. Host table, scenario sources and host checklists: `docs/host-compat.md`. Run: https://github.com/alfrednoonoo/fancy-plugs/actions/runs/42506516139.

What changed:

- **Offline (H.1):** worker threads always run, so a host can switch between offline and real time without preparing again. Verb waits as long as an IR build takes when offline, instead of giving up after 60 s. EQ, MultiComp, FIR and Verb have `waitForBackgroundWork()`, which tests use to render real time as a machine that keeps up would.
- **Exciter fix:** with automation, its output depended on the block size by up to -60 dB, because the post-shaper filter and the character bias used one value per 64-sample chunk. Each sample now has its own, and offline renders are bit-identical across block sizes. Static settings sound exactly as before.
- **Keyboard (H.2):** nothing but text fields, menus and dialogs takes focus. Verb's rack viewport did, and no longer does.
- **Sidechain (H.4):** `fancy::dsp::SidechainWatch` gives Comp, MultiComp and FIR Gate's warning, in a strip at the top of the body (FIR: the top of the graph) only while it's on. The text is Gate's, which its brief set word for word. The bus was already optional, mono or stereo, and inactive by default.
- **Latency (H.6):** the settings that change latency have the tooltip line "Latency changes take effect in some hosts after you stop and start playback."
- **Program name:** the one host-facing program is now called "Default", the only error Steinberg's validator found.
- **CI (H.7):** Steinberg's validator (`vst3sdk` `v3.8.0_build_66`), built once and cached, runs on every bundle and inside pluginval. `tools/hosttest` loads every bundle through JUCE's VST3 hosting. JUCE's AudioPluginHost is built once per JUCE version and ships in the artifact as `tools/AudioPluginHost.exe`; `install.ps1` copies it to `%USERPROFILE%\VST3-Dev-Tools`.
- **Scaling (H.3):** `screens-hostscale-<sha>` renders every editor and its preset menu at host scales 1.25, 1.5 and 2.0. Checked by eye: no clipped text, and the menus scale with the window.
- **Docs:** host sections in every manual (sidechain in each host, Gate's MIDI-out table, latency, rendering), and `docs/host-compat.md`.

Results:

| Check | Result |
|---|---|
| Offline, random blocks of 0-8192 against 128, with automation | Bit-identical for all nine plugins in every mode, in-process and through the hosted `.vst3` |
| Real time against offline | Bit-identical for the seven plugins and modes with no rebuild. EQ linear, MultiComp linear and Verb bit-identical outside the window after each rebuild (1 s; 2.5 s for Verb's impulse swap, paced at real time). FIR EQ and Subtract within -132 dB |
| FIR Gate, Compressor and Convolve after an FFT-size change | Differ by -25.9, -26.7 and -12.9 dB from then on: documented, see the decision below |
| Keyboard | No control wants focus in any editor; space, Enter, Esc, letters, digits, arrows and Ctrl+Z all go back to the host |
| Mono main bus, no sidechain | All nine process |
| Sidechain inactive, mono, stereo, back to inactive | Comp, MultiComp, FIR and Gate process, and the warning comes and goes as it should |
| MIDI out nobody reads | Gate's audio is identical with MIDI on and off |
| Latency notices | Exactly one per change, both ways, for every setting in H.6, in-process and hosted |
| Automation flood, 10 s | No NaN, and no allocation on the audio thread in any plugin |
| Host harness | 101 of 101 checks: loads, offline blocks, 44.1/48/96 kHz, reactivation after 60 s of silence, state before and while playing, buses, host bypass time-aligned, latency notices, flood, 50 editor opens |
| Steinberg validator | 47 of 47 tests for each plugin |
| Host checks by the user | Pending, `docs/host-compat.md` |

Notes:

- **Steinberg's validator prints every bus as "Default Active".** Its bus scan tests the constant `busInfo.kDefaultActive` instead of the bus's flags. JUCE reports the sidechain as inactive by default.
- **Hosts restore state as JUCE's hosting does:** component state, then the controller's. The harness compares the restored parameters as the plugin displays them, because a stepped parameter snaps a host's raw value.
- **Allocation counting is in-process:** the plugins link the C runtime statically, so a hook in a host can't see their allocations.

### Decided: FIR's frame grid after a rebuild

In real time, a rebuilt FIR engine (new FFT size, mode or Low latency) arrives from the worker a block or more after the change, while offline builds it in the same block. EQ and Subtract are linear, so that doesn't change their output. In Gate, Compressor and Convolve L/R, the new engine's analysis frames then sit a block later than in an offline render, and the two keep differing, at -26 to -13 dB, until the next rebuild. Both sound right; they just aren't the same render. Options:

1. **Leave it, and document it** in the FIR manual: after changing FFT size, mode or Low latency during playback, a render can differ slightly from what played.
2. **Align engine switches to a fixed sample grid:** the new engine starts at the next multiple of its hop, counted from the start of playback, in both real time and offline. Then the two match whenever the worker keeps up. That changes FIR's core switching code, which passed its REAPER check, so it needs FIR's size-change tests rerun and a REAPER check.

**The user chose 1** on 8 Nov 2026. The FIR manual's "Rendering and export" section now says so.

Verb's impulse swap has the same timing difference, but its convolution is linear, so it only lasts for the old impulse's tail.

## Phase 2.1 W: undo, A/B and Compare

Design note: `docs/phase2_1-W.md`. Run: https://github.com/alfrednoonoo/fancy-plugs/actions/runs/42528662854. Started while the user was away, with "continue with the next one".

What changed:

- **`fancy::Workflow`** (in `FancyProcessor`): snapshots of the settings (every parameter's 0-1 value except bypass, plus the state outside the parameters), a 100-step undo history and the A/B slots. A step is a parameter change inside a change gesture, which only the editor makes, or inside a `FancyProcessor::UserEdit` scope (EQ's and MultiComp's band operations, preset loads), or a change to the state outside the parameters. The editor's 30 Hz timer commits pending edits when no mouse button is down, so one drag or one click is one step. Restoring sets only what differs, with no gesture, so REAPER doesn't write automation.
- **`fancy::dsp::CompareStage`**: BS.1770 short-term loudness of the output and of the latency-aligned input, the gain frozen when Compare goes on, ±24 dB, held below -70 LUFS, and a 20 ms equal-power fade. `FancyProcessor` now wraps `prepareToPlay` and `processBlock` (both final); each plugin implements `prepareAudio` and `processAudio`. It only runs while an editor is open.
- **State:** `stateVersion` 2 adds a `WORKFLOW` child with the active slot and the other slot. Version 1 states load with B as a copy of A and render bit-identically (tested for all nine).
- **Header:** `↶ ↷ | A B → | ≈ Compare` in the large plugins; `A | B` in Kicker and Exciter, whose Prm menu has Undo, Redo, Copy, Compare, Parameters… and I/O. Ctrl+Z, Ctrl+Shift+Z and Ctrl+Y while the plugin window has the keyboard focus. Screenshots checked by eye: nothing overlaps.
- **FIR** writes its curves into the state from the start, so undoing back to a fresh instance is exact.
- **Docs:** an "Undo, A/B and Compare" section in every manual and checklist.

Results:

| Check | Result |
|---|---|
| 50 random edits (and structural ones for Verb and FIR), 50 undos, 50 redos | Bit-identical to the start and the end, all nine |
| Automation from the message and audio threads, state loads | No steps; undo leaves automated values alone |
| Steps | One drag is one step; 100 kept; redo clears on a new edit; a preset load is one step and undoes exactly |
| A/B | A → B → A exact; copy and switch are undo steps; both slots and the active one survive save and load |
| Version 1 state | Loads with B = A, renders bit-identically |
| A/B switch click, defaults to the last factory preset, during playback | No step beyond the old or new sound's own in any plugin, now required |
| Compare, EQ +6 dB bell on pink noise | Within 0.5 LU of the processed output; no step beyond the noise's own when toggled |
| Compare output | The input delayed by exactly the reported latency, all nine; gain holds in silence and clamps at 24 dB |
| Flood with Compare toggling | No NaN, no allocation |
| CPU (`docs/measurements/workflow.txt`) | Editor closed: unchanged. Compare measuring adds 0.1-0.2 % (0.1-0.3 × Comp's default) while the window is open |

Decisions, both approved by the user on 8 November 2026 ("Approve both, keep the smoothing"):

1. **Header layout.** Built as recommended, so it can be judged from the screenshots: compact labels and a narrower preset dropdown on EQ, Delay, FIR, MultiComp and Gate; MultiComp's "Detector" label is now its dropdown's tooltip; FIR's latency label shows milliseconds only; Compare's gain shows inside the lit button. Each is a small change to undo.
2. **A/B crossfade.** The brief asks for the old and new settings rendered in parallel for 20 ms. Built instead: the plugins' own parameter smoothing glides to the other settings, and the click test shows no jump in any plugin. A parallel render would need a second copy of each plugin's DSP.

## Phase 2.1 D: dynamic EQ

Design note: `docs/phase2_1-D.md`. Run: https://github.com/alfrednoonoo/fancy-plugs/actions/runs/42535427188. The user chose, on 8 November 2026, a dynamic notch that works as a dynamic cut, and Freq, Gain and Q shrinking in the normal Details panel while DYN is on.

What changed:

- **Parameters:** per band `bNdyn`, `bNthresh`, `bNrange`, `bNattack`, `bNrelease`, `bNdynMode`, `bNdynSc` (112 in all), appended after every existing parameter, defaults as in §D.2. Deleting or resetting a band resets them too.
- **Bus:** an optional stereo Sidechain input, inactive by default; the I/O pill reads 4/2. `SidechainWatch` warns when a band with Sidechain ticked hears nothing.
- **DSP (`EqDsp`):** a detector per dynamic band on the pre-EQ input or the sidechain: a band pass at Freq and Q used twice (4th order), or a 2nd-order low or high pass for shelves and tilt; 5 ms RMS, stereo-linked; 6 dB soft knee, full Range 12 dB past Threshold. The gain computer and Attack/Release run every 8 host samples, counted from the start of playback. The change rides the band's 16-sample redesign with interpolated coefficients, skipping changes under 0.01 dB but always applying a return to exactly 0. A dynamic notch is a bell that only cuts. Linear phase runs dynamic bands static.
- **State:** `stateVersion` 3. In `FancyProcessor::applyState`, for all nine plugins, a parameter missing from a state now takes its default, so older projects and presets keep every band static even when loaded into an edited instance.
- **UI:** a DYN chip under the type; with DYN on, Threshold, Range, Attack, Release, Above | Below and Sidechain right of Q after a separator, in the band colour; the Compact-mode card widens to 720 px. Linear phase greys them, with the tooltip "Dynamic bands need Minimum phase". The graph draws each dynamic band's reach as a lighter fill with a dashed edge, the white total curve includes the live change, and the corner reads "reach −6 dB · now −3.6 dB". Screenshots `eq-dynamic` and `eq-dynamic-compact`, checked against panel 3 by eye.
- **Docs:** "Dynamic bands" and "How to sidechain" in the EQ manual, a checklist section, and a pointer in `docs/eq.md`.

Results:

| Check (§D.4) | Result |
|---|---|
| 1. 20 dB under Threshold | Bit-identical to the static band |
| 2. 12 dB over, Range -6 dB | Within 0.2 dB of -6 dB, from the DSP and in the output; 63 % within 1.2 × a 50 ms Attack |
| 3. Two octaves away, 12 dB over | Under 0.1 dB, above and below |
| 4. Level sweeping across Threshold | THD+N within 3 dB of the same band redesigned every sample |
| 5. Below mode, Sidechain | Below acts on quiet and lets go to exactly 0 when loud; the sidechain moves the band and the main input doesn't, and without Sidechain ticked the main input does |
| Shelves, notch, Linear phase | A low shelf hears below Freq only; a dynamic notch passes when quiet, cuts by Range when loud, never boosts; Linear renders bit-identically to static |
| Compatibility | A state without the new IDs loads with every band static, even into an edited instance, and renders bit-identically |
| Host (H) | Offline render with dynamic bands, Above and Below, automated: bit-identical with random blocks and in real time. Sidechain inactive, mono and stereo, with the warning. Flood: no NaN, no allocation |
| 6. CPU, 8 dynamic bands | 0.979 % against < 1.5 % (1.77 × Comp's default in the same run); 8 static bells 0.399 %. `docs/measurements/eq-dynamic.txt` |

Notes:

- **The detector's band pass is 4th order.** The brief's single band pass at Q 1 leaves a tone two octaves away only 12 dB down, which would move the band by about 0.4 dB against test 3's 0.1 dB.
- **Test 2's timing uses a 50 ms Attack.** At the 5 ms default, the 5 ms level window takes about half the allowed time by itself.
- **A render starts from silence**, which Below mode treats as quiet, so a Below band acts for the first milliseconds of playback and then lets go.
- **The first build measured 1.75 % CPU**, with the gain computer per sample; the 8-sample control rate and the 0.01 dB redesign step brought it to 0.98 %.

## Phase 2.1 U: upward compression, Depth and Time

Design note: `docs/phase2_1-U.md`. Run: https://github.com/alfrednoonoo/fancy-plugs/actions/runs/42539096844. The user approved the taller window and leaving out the "Downward" label on 8 November 2026.

What changed:

- **Parameters:** per band `bNup`, `bNuthr`, `bNuratio`, `bNlift`, `bNfloor`; global `depth`, `time`; appended. Split, merge, copy and reset carry them; Link bands moves Up threshold too.
- **DSP:** the brief's lift formula on the band's detector level, Up threshold clamped to Threshold, the Floor fade over 8 dB, its own follower on the band's ballistics. Gain = Gain + Depth × (lift − reduction), with Auto make-up scaled by Depth; Time multiplies attack and release. With Upward off and Depth and Time at 100 % the gain is the old expression, to the bit.
- **UI:** an UPWARD row under the band card (Up thresh, Up ratio, Max lift, Floor, Upward on, transfer curve with Floor, Up threshold and Threshold guides and a "clamped" note); Depth and Time above Wet/Dry. The window is 760 × 589. Screenshot checked against panel 4.
- **Preset:** Big squash.
- **Docs:** manual sections "Upward compression" (with the noise-floor warning) and "Depth and Time", a checklist section, a pointer in `docs/multicomp.md`.

Results:

| Check (§U.4) | Result |
|---|---|
| 1. Upward off, Depth and Time 100 % | A state without the new IDs loads with those defaults and renders bit-identically |
| 2. Static curve, -90 to 0 dB in 2 dB steps | Within 0.3 dB of the formula, including Max lift and the Floor fade; clamp test passes |
| 3. Depth 0 % | Within 0.01 dB of the band sum with heavy down and up settings |
| 4. Time 200 % | Attack and release 63 % times double, within 10 % |
| 5. Silence and -90 dB noise | Silence stays exactly silent; the noise isn't raised |
| 6. Big squash, Limit output | Finite on pink noise and a drum loop; never over 0 dBFS (see the note) |
| Host | Offline render with upward bands and Depth and Time automated: bit-identical with random blocks and in real time |
| CPU, 4 bands | Upward off 2.25 %, on 2.28 %: 4.03 × and 4.07 × Comp's default. `docs/measurements/multicomp-upward.txt` |

Notes:

- **"Below 0 dBFS":** the shared true-peak limiter's ceiling is exactly 1.0, with a final clamp there, so Big squash's loudest samples sit at 0 dBFS (12 samples in 6 s of loud pink noise, 2 in the drum loop) and never over. Lowering the ceiling would change projects that use Limit output in Comp and MultiComp, so the test requires "never over".

## Phase 2.1 A: adaptive noise tracking

Design note: `docs/phase2_1-A.md`. Run: https://github.com/alfrednoonoo/fancy-plugs/actions/runs/42544889902.

What changed:

- **Parameters:** `source` (Learned, Adaptive, Both; Learned by default) and `adaptSpeed` (0.5-10 s, 2 s), appended.
- **DSP (`SpectralEngine`):** Martin (2001) minimum statistics per bin, on the channels' average power in the learned profile's units: optimal smoothing, B_min and B_c bias compensation (plus a measured 4.2 dB calibration), and a minimum search over 8 sub-windows sized from Adapt speed in seconds, so it's independent of FFT size and hop. A bin is held while it stands 6 dB over its neighbourhoods on both sides, so tones and notes aren't learned. Both takes the larger of the learned and adaptive profiles per bin. The estimate is published on the profile grid every 20 ms, carried over FFT size changes, and not saved. Learned never runs the tracker.
- **UI:** in the Subtract card, a Learned | Adaptive | Both switch in place of the title; Adaptive shows Adapt speed, "Tracking", the floor in dB and "Speech/music held, not learned"; Both adds Learn. The graph draws the tracked profile dashed, with a legend entry. Screenshot `fir-adaptive`, checked against panel 5.
- **Docs:** "Learned, Adaptive or Both" in the FIR manual, a checklist section, a pointer in `docs/fir.md`.

Results:

| Check (§A.4) | Result |
|---|---|
| 1. Learned | Bit-identical with any Adapt speed; a state without the new IDs loads as Learned |
| 2. Tracking, pink noise -50 then -40 dBFS, 2 s | Within 2 dB of the new level in 1.5-2.5 s at FFT 1024, 2048 and 8192; before the step, -50.68 dB against the learned -50.80 dB |
| 3. Sine at -20 dBFS over -60 dBFS noise, 30 s | Loses under 0.5 dB |
| 4. 300 ms tone bursts over constant noise | Estimate within 2 dB of the noise throughout |
| 5. Musical noise | Adaptive 38.6 dB² against Learned 37.4 dB² (limit 1.5 ×) |
| 6. CPU at FFT 2048 | 1.13 × Learned (limit 1.5 ×). `docs/measurements/fir-adaptive.txt` |
| FFT size change | The estimate carries over within 1 dB |
| Host | Offline render in Adaptive with Adapt speed automated: bit-identical with random blocks, and in real time outside the 1 s after each change |

How it got there (five builds):

1. **The estimate read 4 dB low, and a steady sine was learned as noise.** The sine had been in the first frame, which the estimator started from. It now starts each bin from the median of its neighbourhood when there's no profile.
2. **Still 2.5-3 dB low on pink noise.** A model of the estimator in Python, with 75 % overlap as correlated periodograms, reproduced the CI figure and found the cause: the hold compared Martin's power, which by design stops smoothing when a frame deviates, with the estimate, so about 40 % of plain-noise bins were held at any time, and a held bin can only fall. The hold now compares a 200 ms power with its neighbourhoods instead, which holds none of white noise in the model.
3. **Following a rise took 2.73 s at FFT 8192.** The window now allows for the sub-window a change lands in and the frame, about 9.5 sub-windows in all, so a rise is followed in Adapt speed at every size.
4. **CPU was 1.91 × Learned.** Martin's M(D) table was looked up twice per bin per frame; it depends only on the window, so it's worked out once per frame: 1.13 ×.

Layout note: the Subtract card is 178 px wide, too narrow for both "NOISE PROFILE" and the three-way switch on one row as panel 5 shows, so the switch takes the title's place. The status reads "Floor ≈ −52 dB" rather than "Noise floor" for the same reason.

## Phase 3 Q1: FancyBench, the benchmark host

Design note: `docs/phase3-Q1.md`. How-to: `docs/bench.md`. Run: https://github.com/alfrednoonoo/fancy-plugs/actions/runs/42601745059.

What it is: `FancyBench.exe`, a console program built from `tools/bench`, shipped as `tools/FancyBench.exe` with three example test files, and installed to `%USERPROFILE%\VST3-Dev-Tools`.
- **Commands:** `params` lists a plugin's parameters; `run` measures every plugin in a JSON test file, each in its own process, and writes `report.md` with PNG plots, CSVs and the file as run.
- **Tests:** CPU (mean, 99th percentile, worst block, all threads, ratio to Fancy Comp), latency, frequency response, THD and THD+N, aliasing, null, and clicks under automation.

Results:

| Check (§6) | Result |
|---|---|
| Catch2: latency, sweep response, THD, aliasing, null, clicks, test files, parameters | All pass. A known bell measures within 0.05 dB and 1°; THD matches tanh's Fourier series within 0.1 dB; a folded third harmonic is found at 3 kHz at its level |
| Latency, all nine plugins (and FIR at FFT 1024) | Reported equals measured, except MultiComp: reported 0, peak at 1 sample, from its crossovers' phase (allowed: 0 to 3 samples after) |
| Fancy EQ bell against its design | 240 points, worst 0.0000 dB |
| Nulls | Fancy EQ at defaults and Comp with Wet off: exact (-400 dBFS, the floor) |
| CPU ratios against W's Catch2 figures | Comp 0.95 against 1.00, EQ 0.57 against 0.56, MultiComp 3.75 against 4.10, Delay 0.38 against 0.36 (limit 25 %) |
| Examples | All three run, competitors skipped as not installed |

`docs/measurements/bench.txt` has the smoke output.

How it got there (five builds):
1. **JUCE 8.0.17 dropped `VST3PluginFormat::setStateFromVSTPresetFile`** and the extensions visitor. Presets now load through `getVST3Client()->setPreset()`.
2. **A test reused a `ParamSetting`** and saw an earlier call's note; `resolveValue` now starts from a clean one.
3. **JUCE names a console app's exe after its target**, so the target is `FancyBench`.
4. **The CPU chart came out blank.** JUCE 8 finishes drawing into an image when its `Graphics` is destroyed, and the bars were saved inside its scope.
5. **Aliasing counted the compressor's settling skirt next to the fundamental.** Components within 25 Hz of a harmonic are now left out, and whole numbers no longer print every digit.

After the user's first runs (9 November 2026), in run 42624812843:
- **`install.ps1` never installed the tools through `get-latest.ps1`.** It looked for `tools\` only directly under the download folder, so AudioPluginHost (since H) and FancyBench were missing. It now searches one level down.
- **"All threads" counted FancyBench's own pacing wait,** so it read about 41 % for every plugin. It's now the process call's time plus the other threads' time.
- **2 s of settling silence** after the settings, because Valhalla and Deelay glide to a new delay time.
- **"Not steady" marks** on THD and aliasing readings whose level changes by over 0.1 dB, after a delay with feedback gave meaningless distortion figures.
- **Per-plugin clicks parameters,** because each delay names its time differently.
- **Read-back values** for parameters whose display ignores the value asked about (Valhalla's).
- **Examples:** the Kotelnikov and Nova names are verified, Nova's auto gain is off, Valhalla and Deelay are in `delay.json`, and `delay-echo.json` measures delays' distortion with no feedback.
- **Still weak:** the clicks test on a delay with feedback. Echoes arriving raise the plugin's static figure (Fancy Delay -43.7 dBFS in CI), so only gross clicks would show.

Changes from the design note, recorded there:
- The latency test's band-pass is linear-phase, so the expected peak is exact.
- The smoke check allows the peak 0 to 3 samples after the reported latency, for minimum-phase plugins.
- The hang timeout is 120 s without progress.
- Paid competitors are `"disabled"` entries, because JSON has no comments.

## Market research and Phase 3 draft

- **Reports:** `docs/research/2026-11-market-report-summary.md` and `2026-11-market-report-detailed.md` compare the suite with the 2026 leaders in each category. They use our CI measurements and the leaders' published documentation. No competitor was run.
- **User's answers, 7 November 2026:** Windows first, and Mac later. New plugin types are wanted, but which ones isn't decided. Release v1.1.0 once FIR passes in REAPER. Order approved: benchmark host, shared features and design rules, then EQ, Comp and Verb first, as the plugins the user uses most, then new types, then Mac. New plugin types for Phase 3: limiter, de-esser and saturator. The others (transient shaper, chorus or modulation, algorithmic reverb) move to Phase 4.
- **Phase 3.0:** `docs/BUILD_PROMPT_PHASE3.md`, approved on 9 November 2026 and now in `AGENTS.md` and `CLAUDE.md`. Its section Q0 records the user's decisions.

## FIR acceptance (§7, P5)

Run: https://github.com/alfrednoonoo/fancy-plugs/actions/runs/42417161407 (commit `45b616b`).

| # | Check | Result |
|---|---|---|
| 1 | Actions run green, artifact contains the plugin | Pass, run above |
| 2 | pluginval strictness 10 | Pass for all eight plugins, GUI tests on |
| 3 | State survives a REAPER project reload | Pass. A save and load test passes in CI, with curves and the noise profile bit-identical, and the user reported it works in REAPER |
| 4 | P4.3 tests | Pass, 230 test cases across the suite. Numbers in `docs/measurements/fir.txt` |
| 5 | Screenshots compared with the mockup | Done; `docs/screens/fir-vs-reference.png` shows the mockup on the left and the build on the right |
| 6 | CPU | No §4.11 target. At 4096 points, 0.5-1.4 % across the modes in one run and 0.9-3.8 % in the next, against the design note's < 3 %. The second run also had one block per test take 17-19 times its time, where the first run's worst was 29 %. That looks like the runner being preempted, but CI can't prove it |
| 7 | Installed and confirmed in REAPER | Pass, the user reported it works |

P4.3 results:

- **Latency:** the reported latency equals the measured impulse delay at all nine sizes, both ways, in all five modes. That's 90 cases.
- **Reconstruction:** a flat EQ nulls against the delayed input below -100 dB, with and without Low latency.
- **Subtract:** with white noise plus a sine at -18 dB, the residual's frame-to-frame variance is 37.4 dB², against 98.4 dB² for plain subtraction, and the sine changes by -0.03 dB.
- **Learning:** stops by itself at the set length, doesn't go on learning the music, and reloads bit-identical.
- **Release:** the 63 % point is 1963 ms against 2000 ms set, at both 1024 and 8192 points.
- **Sidechain:** a 1 kHz sidechain reduces 980-1020 Hz by 28.5 dB, and moves 200-400 Hz and 4-6 kHz by under 0.01 dB.
- **Analysis:** a -12 dBFS sine reads -12 dB ± 0.5.
- **Size change mid-stream:** ends on the new latency, the output then equals the delayed input, and there's no step beyond the input's own slope with a 20 % margin.

FIR deviations from the mockup:

- **Window:** 760 x 445, not about 430, because the shared header is 53 px and the mockup draws 37.
- **I/O pill:** should read "4 in 2 out" live, as on MultiComp. The render can't show it, and it's on the checklist.
- **Edit dropdown:** 16 px wider, so that "Points (smooth)" fits at 12 px.
- **Learn hint:** wraps to three lines where the mockup has two, because 12 px is wider than the mockup's text.
- **Release:** reads "80.0 ms" where the mockup draws "80 ms", from the shared time format below 100 ms.
- **EDIT link:** added at the right of the footer, for Learn length, which P4.2 asks for and the mockup doesn't show, plus Output.
- **Cards for other modes:** the mockup only shows Subtract. EQ has Reset curve, Flat, Tilt and De-mud, Gate and Compressor have Reset curve, and Convolve L/R has its explanation, as P4.1 describes.

Decisions the brief left open, in `docs/fir.md`:

- **Staged frames:** at 8192 points and above, each frame's work spreads over half a hop, which adds N/8 to the latency.
- **Detector reach:** Gate and Compressor give each bin the loudest level within two bins either side, so a sine opens or ducks as one.
- **Convolve L/R:** the right channel is the impulse response, renewed every N samples, with no normalisation.
- **Points (flat):** straight lines between points, in log frequency.
- **One curve per mode:** EQ, Gate and Compressor keep their own.

Lessons from the FIR build:

- **A spectral detector sees a sine as five bins.** The first gate shut a sine's outer bins and lost 2.3 dB of a sine above its threshold.
- **Print the numbers a test checks.** INFO only shows on failure, so `docs/measurements` had nothing to record until the tests printed them.
- **CI timing varies widely between runs.** The same code measured a factor of two apart, and one run showed 50 ms stalls the other didn't.

## MultiComp acceptance (§7, P5)

Run: https://github.com/alfrednoonoo/fancy-plugs/actions/runs/42410913133 (commit `e5a582d`).

| # | Check | Result |
|---|---|---|
| 1 | Actions run green, artifact contains the plugin | Pass, run above |
| 2 | pluginval strictness 10 | Pass for all seven plugins, GUI tests on |
| 3 | State survives a REAPER project reload | Pass. A save and load test passes in CI, and the user reported the plugin works well in REAPER |
| 4 | P3.3 tests | Pass, 203 test cases across the suite. Numbers in `docs/measurements/multicomp.txt` |
| 5 | Screenshots compared with the mockup | Done; `docs/screens/multicomp-vs-reference.png` shows the mockup on the left and the build on the right |
| 6 | CPU | No §4.11 target. 2.17-2.42 % for 4 bands in LR 24, 3.5-3.7 % in Linear, 4.9-7.3 % for 8 bands. That's over the design note's < 2 % for 4 bands |
| 7 | Installed and confirmed in REAPER | Pass, the user reported it works well |

P3.3 results:

- **Flatness:** the worst of 8 bands across 20 Hz to 20 kHz is 0.029 dB in LR 24, 0.025 dB in LR 48 and 0.019 dB in Linear, against ±0.1 dB. Those figures include the error of measuring a level over a part-cycle.
- **Linear null:** below -90 dB against the delayed input at 2, 4 and 8 bands.
- **Latency:** the reported figure is the measured delay at 44.1, 48 and 96 kHz, with and without Limit output.
- **Crossover sweep:** the 100 Hz to 2 kHz in 200 ms test allows the output's largest step to be 25 % above the input's. The brief asks for no clicks. A sine really does change as a crossover passes through it, so the margin is there for that.
- **Band gain test:** a 0.25 dB margin, because the neighbouring bands reach 400 Hz at about -39 dB.

MultiComp deviations from the mockup:

- **Window:** 760 x 470, not about 455, because the shared header is 53 px and the mockup draws 37.
- **I/O pill:** should read "4 in 2 out" live. The render shows "2 in 2 out", because it stops the header's timer before its first update. It's on the checklist.
- **Preset dropdown:** 170 px in place of the shared 246, so that Detector fits the header.
- **Label size:** 12 px, as on the Delay.
- **Band range:** "120.0 Hz" where the mockup draws "120 Hz", from the shared `formatHz`.
- **Threshold:** the shared `Fader`, as the mockup draws it. Its handle and readout follow `fancy-core`, so it reads "-18.0" rather than "-18.0 dB".
- **Gain knob:** wider than the others, so that the make-up amount fits in brackets after its value, as P3.3 asks.
- **EDIT link:** added at the bottom of the right column, for Attack = 90 % rise and Log-scale automated freq., which P3.2 asks for and the mockup doesn't show, plus Output.
- **Spectrum:** the render uses the mockup's formula drawn per pixel, so it's busier than the mockup's line.

Decisions the brief left open, in `docs/multicomp.md`:

- **Detector and Sidechain together:** a Sidechain detector makes every band listen to the sidechain, and the checkbox does that for one band.
- **Ratio below 1:1:** upward expansion above the threshold, limited to +24 dB.
- **Dry:** the sum of the split bands, so parallel compression stays in phase.
- **Active off:** bypasses the band's compressor, and the band stays audible.
- **Linked handles:** a plain drag on a handle moves all the thresholds, because Alt-drag already means Ratio.
- **Bands and their parameters:** adding or removing a band moves the following bands' settings along, so automation written to band 3 stays on the third band.

Lessons from the MultiComp build:

- **A test that can't fail looks like a pass.** The "missing sidechain" test first ran at 1:1, where nothing could happen. It now also checks that the same band does compress the main input.
- **Read the mockup's source first.** It gave exact axis formulas, and showed that the Delay's page and card colours were swapped.
- **A preview that stops the timer shows the header as it was built.** Anything the timer sets, such as the I/O pill, needs checking live.

## Kicker acceptance (§7)

| # | Check | Result |
|---|---|---|
| 1 | Actions run green, artifact contains the plugin | Pass, run above |
| 2 | pluginval strictness 10 | Pass, GUI tests on |
| 3 | State survives a REAPER project reload | Pass, confirmed by the user |
| 4 | §5.4 tests | Pass, 15 test cases and 52,834 assertions; numbers in `docs/measurements/kicker.txt` |
| 5 | Screenshots compared with the reference | Done against the Figma frame, see deviations; `docs/screens/kicker-vs-reference.png` shows Figma on the left and the build on the right |
| 6 | CPU against the §4.11 target | Pass: 0.07–0.15 % against < 0.5 %, measured on CI runners with every option on |
| 7 | Installed and confirmed in REAPER | Pass, confirmed by the user |

## Exciter acceptance (§7)

| # | Check | Result |
|---|---|---|
| 1 | Actions run green, artifact contains the plugin | Pass, run above |
| 2 | pluginval strictness 10 | Pass for both plugins, GUI tests on |
| 3 | State survives a REAPER project reload | Pass, confirmed by the user |
| 4 | §5.5 tests | Pass, 32 test cases across the suite; worst alias at 4× is -114.4 dBFS against the -80 dBFS target. Numbers in `docs/measurements/exciter.txt` |
| 5 | Screenshots compared with the reference | Done against the Figma frame; `docs/screens/exciter-vs-reference.png` shows Figma, the build, and the EDIT drawer |
| 6 | CPU against the §4.11 target | Pass: 0.09 % without oversampling against < 0.5 %. 0.77 %, 1.37 % and 2.27 % at 2×, 4× and 8× on CI runners |
| 7 | Installed and confirmed in REAPER | Pass, confirmed by the user |

Exciter deviations from Figma: knob arrows follow the §3.2 ranges as the user confirmed, so Freq 2000 Hz sits at 40 % where Figma draws 18 %. The other Kicker notes on peak-hold lines, meter tops, the caption and the About box apply here too.

## Comp acceptance (§7)

| # | Check | Result |
|---|---|---|
| 1 | Actions run green, artifact contains the plugin | Pass, run above |
| 2 | pluginval strictness 10 | Pass for all three plugins, GUI tests on |
| 3 | State survives a REAPER project reload | Pass, confirmed by the user |
| 4 | §5.2 tests | Pass, 57 test cases across the suite. Worst alias at 4× is -100.9 dBFS against the -90 dBFS target. The limiter holds its ceiling up to 200 dB above threshold in every oversampling mode. Numbers in `docs/measurements/comp.txt` |
| 5 | Screenshots compared with the reference | Done against the Figma frame; `docs/screens/comp-vs-reference.png` shows Figma above the build |
| 6 | CPU against the §4.11 target | Pass: 0.41–0.72 % without oversampling across runs, against < 1 %. About 2 % at 2× and 3–4 % at 4× on CI runners |
| 7 | Installed and confirmed in REAPER | Pass, confirmed by the user |

Comp deviations from Figma:

- **GR panel and Link channels:** added, because the Figma frame omits them and §2.5 requires them. The window is 934 × 527 rather than 834 × 527, and the Out meter's scale is 10 px wider, because Inter's two-digit numbers don't fit Figma's 13 px.
- **EDIT link:** added at the right of the Detector input row, for the settings that aren't in the mockups.
- **Checkbox states:** Figma shows Weird, Classic, Auto, Auto make-up, Preview filter and Limit output ticked. These are off by default, and Link channels is on. The comparison render sets the Figma states.
- **Knob arrows:** follow the values, as the user confirmed. Highpass at 93 Hz and Attack at 3 ms therefore sit differently from Figma, and Threshold -4.4 dB sits near the top of its fader.
- **Dry fader:** its default dot sits at the bottom, because Dry defaults to -inf. Figma draws it near 0 dB.

Lessons from the Comp build, which apply to the EQ and Verb:

- **Compute test bins from the signal.** The first aliasing test used hand-picked frequencies, missed every odd harmonic and could not fail. A result of -108 dBFS with oversampling off gave it away.
- **Sawtooth aliasing starts in the envelope.** The harmonics fold when the follower is sampled, so filters placed after it do nothing. Two fixes that assumed otherwise were tried and removed.
- **JUCE seeds raw parameter values unsnapped.** `FancyProcessor` now writes every parameter once at construction, which fixes this for all plugins. This is what keeps §4.8 bit-identical.

## EQ acceptance (§7)

| # | Check | Result |
|---|---|---|
| 1 | Actions run green, artifact contains the plugin | Pass, run above |
| 2 | pluginval strictness 10 | Pass for all four plugins, GUI tests on, including a rerun with new random seeds |
| 3 | State survives a REAPER project reload | Pass, confirmed by the user |
| 4 | §5.1 tests | Pass, 94 test cases across the suite. 18 kHz +6 dB bell at 44.1 kHz is within 0.42 dB of analog up to 20 kHz. Responses at 44.1–192 kHz are within 0.5 dB below 20 kHz for the tested types. A -12 dBFS sine reads -12.1 dB. Numbers in `docs/measurements/eq.txt` |
| 5 | Screenshots compared with the reference | Done against both Figma frames; `docs/screens/eq-vs-reference.png` shows Figma on the left and the build on the right |
| 6 | CPU against the §4.11 target | Pass: 0.16–0.46 % for 8 bands without oversampling across runs, against < 1 %. 0.5–1.1 % at 2× and 0.9–1.9 % at 4×. Linear is up to about 1.1 %. CI runners vary by about a factor of two |
| 7 | Installed and confirmed in REAPER | Pass, confirmed by the user |

EQ deviations from Figma:

- **EDIT link:** added in the header, for the settings that aren't in the mockups.
- **Window:** resizable through the host's border, minimum 696 × 464, which is §2.4's minimum at Figma scale.
- **Handles and curves:** follow the values. Figma's band 2 handle sits at 366 Hz on its own axis while its label says 487.7 Hz, and its "2.0" curve is wider than a true Q of 2, because the original control was bandwidth in octaves.
- **Gain knob:** the arc starts from the centre as §2.3 says. Figma draws it from the minimum.
- **Compact card:** knob positions follow Figma's render, not its stored positions, which disagree.
- **Analyzer label:** "pre" or "post" added at the graph's top left, as §5.1 asks.
- **Show phase:** Figma has no style for it, so it's a thin yellow line.
- **Analyzer line:** the comparison render uses a made-up spectrum, because CI has no audio.

Lessons from the EQ build, which apply to the Verb:

- **Rerun pluginval.** It picks new random settings each run, and one green run missed a NaN that the next found. A seeded fuzz test now covers this. It was confirmed by removing the fix and watching it fail. A directed test written for the same bug still passed without the fix, so it was removed.
- **Keep large buffers out of the processor object.** A hosted plugin is on the heap, but tests build it on the stack, and a 512 kB array overflowed it.
- **A ramp needs an end.** Coefficient increments must stop when the code that refreshes them is skipped.
- **Prototype DSP in Python first.** With no local compiler, it costs seconds rather than a CI run. The Vicanek formulas were checked this way, and a five-point rational fit was rejected before any C++ was written.

## Verb acceptance (§7)

| # | Check | Result |
|---|---|---|
| 1 | Actions run green, artifact contains the plugin | Pass, run above |
| 2 | pluginval strictness 10 | Pass for all five plugins, GUI tests on |
| 3 | State survives a REAPER project reload | Pass, confirmed by the user |
| 4 | §5.3 tests | Pass, 121 test cases across the suite. Numbers in `docs/measurements/verb.txt` |
| 5 | Screenshots compared with the reference | Done against the Figma frames; `docs/screens/verb-vs-reference.png` shows Figma on the left and the build on the right |
| 6 | CPU against the §4.11 target | Pass: 1.66 % in Zero latency with the audio thread at host priority, against < 5 %. 2.25-3.76 % with it at normal priority. No late blocks |
| 7 | Installed and confirmed in REAPER | Pass, confirmed by the user |

Verb deviations from Figma:

- **Info string:** says 1ch, because Mix to mono is ticked in the same mockup that says 2ch.
- **Time axis:** follows the IR's length. Figma draws 0.2 to 1.4 s beside a 4.5 s IR, so its waveform and axis disagree. The empty state uses Figma's axis.
- **Waveform:** the comparison render uses a made-up 4.5 s IR through the real file path, because CI has no IR files. It also starts at the left edge, where Figma leaves a 26 px gap, so that time 0 sits on the axis.
- **Echo lines:** follow the echoes, so at a 4.5 s scale they bunch up at the start. Figma varies their height for looks.
- **Trim handles:** added at the display's top corners, as §5.3 requires. Figma doesn't show them.
- **Echo generator label:** one spelling in both the add panel and the empty state. Figma writes "Echo generator" in the first and "Echo Generator" in the second.
- **Pre-delay:** 3.0 ms where Figma draws -3.0 dB, which the brief calls a mistake.
- **Knob arrows, Dry dot:** follow the values, as on the other plugins.
- **Cards Figma doesn't have:** Trim and Reverb Generator use Echo's grid and width. Reverse uses Normalize's width, with a one-line caption so the card isn't blank.

Decisions the brief left open, in `docs/verb.md`:

- **Module settings aren't host parameters.** The chain changes length at runtime and VST3's parameter list is fixed.
- **No project-relative paths.** VST3 gives a plugin no project path. The embedded copy covers a moved project.
- **New instances start empty,** matching Figma's empty state, so audio passes unchanged.
- **The convolver worker runs at JUCE `highest`.** A host's audio thread runs above that. If a host ran its audio below it, the worker could preempt audio for one FFT job, which would show as a dropout in a CPU spike rather than in the late-block counter.

Lessons from the Verb build:

- **Pace a threaded benchmark at real time, at host priority.** Run flat out, the worker can't keep up and the late counts mean nothing. At normal priority the worker preempts the benchmark for a whole FFT job, which looks like a 5-8 ms spike. Logging which blocks went over showed they were exactly 131,072 samples apart, and a time-critical run with a normal-priority control proved the cause.
- **Test level through the convolution, not the IR's peak.** The SRC gain was inverted in both the code and the design note, and only a test of the sum of the samples caught it.
- **Delete an editor as the host does.** Call `editorBeingDeleted` first, or the next `createEditorAndMakeActive` returns null.
- **Don't pass long patch scripts through a bash heredoc here.** Two failed on quoting before running. Write the script to the scratchpad and run the file.
- **Shared icons are open paths.** They have to be stroked; filled they show as blobs or nothing.

## Typing values (v1.0.1)

Applies to every knob and fader in all five plugins, through `ParamControl` in `fancy-core`. Clicking the value text opens a box, as does Ctrl-click anywhere on the control. Enter, clicking away or losing focus applies, and Esc cancels.

- **Header knob:** it shows no value text, so it opens with Ctrl-click only. The EDIT drawer's Output is the same parameter and has clickable text.
- **Double-click on value text:** opens the box rather than resetting. Double-click on the knob or fader itself still resets.
- **Click detection:** JUCE doesn't move focus when a plain component is clicked, so the box watches clicks through a global mouse listener while it's open.
- **Unchanged text isn't applied.** The box shows a rounded value, so applying it would move the control by itself.
- **The box sits on the layout root,** not the control, so it can be wider than a fader and still follows the UI size menu.
- **Log ranges clamp before the log.** A typed negative frequency was otherwise a NaN.
- **Test windows must be opaque.** A layered window that was never painted can't be hit-tested, so `ComponentPeer::handleMouseEvent` delivers nothing to it. `tests/ValueEntryTests.cpp` sends gestures straight to the control, and only click-away goes through the window, because the box watches for that on the desktop.

## Figma

File `v9yFzkjuAzh1qzjEweURsh`, "ReaPlugs (vst GUI) (Community)". `design/figma-spec.json` holds every frame, position, fill, radius and font; `design/` has 2× renders of the frames and main components; `design/icons/` has the glyph SVGs. Commit the data, never the token.

Values that replaced the brief's:

| Item | Brief | Figma |
|---|---|---|
| Scale | Kicker ~270 × 290 at 100 % | 392 × 472 once the 22 px host title bar is removed. The screenshots were about 2/3 scale, so §2.4 sizes and §2.2 font sizes don't apply |
| Other frames, title bar removed | Comp ~620 × 330, EQ ~560 × 380, Verb ~600 × 420 | Comp 834 × 527, EQ 802 × 625, Verb 866 × 677 |
| Knob travel | 270° | 300° from 7 o'clock |
| Unlit arc | `--knob-track` | None |
| Pointer | Small triangle | Rounded triangle; sizes in `Knob::Style` |
| Default mark | Not specified | 6 px #4C4C4C dot, shown on some knobs only |
| Text | #EDEDED, 12–13 px | #FFFFFF, Inter 14 and 16 px, numbers on scales 11 px |
| Secondary text | #909090 | #8D8D8D |
| Teal, red, purple, blue, green | #00A884, #E84E3C, #9648BA, #3690CC, #2ACC77 | #00A985, #E74D3D, #9A59B5, #3598DB, #2DCC70 |
| Header controls | #282828 | #303030, radius 3 |
| Checkbox | White tick | #141414 tick, size 14, radius 3 |
| Fader | Grey cap | #141414 handle with accent outline; 2 px track, 6 px fill, default dot |
| Meter | 5 stops | #FFCF07 to #00FF96, 8 px bars with 1 px gap in a 17 px well |
| ON pill | Light icon | Black icon and text |

Figma uses SF Compact Display for the scale numbers. That font can't be bundled, so Inter is used instead.

## Kicker deviations from Figma

- **Dry and Freq pointers:** Figma draws Dry 0 dB at full travel and Freq 50 Hz at 30 %. The §3.1 ranges put them at 83 % and 37 %, and the brief says functional specs win. Wet at -12 dB matches.
- **Header knob:** Figma draws it near maximum, while the build shows Output at 0 dB, its default.
- **Peak-hold lines:** added on the meters as §2.3 specifies. Figma doesn't show them.
- **Meter tops:** match the -5.2 and -5.4 readouts. Figma's bars are drawn at about -4.5 and -6.
- **Caption and title:** shows "Fancy Kicker", and the host draws the window title and border.
- **About:** text only. The five plugin icons aren't in the Figma file; they exist only in `reference/01__fancy_reaplugs.png`.

## Tested and not tested

Tested in CI: DSP, state, presets, automation, bypass and layouts through pluginval, editor opening, rendered screenshots.

Not tested by anything yet, because CI can't click: graph handles and their gestures, IR trim handles, dragging modules, the add panel, the chain strip, file dialogs, window resizing, drag, shift-drag, double-click, mouse wheel, right-click menus, the preset and save dialogs, the UI size menu, opening and closing the EDIT drawer, and the bypass dimming. All of these are on the REAPER checklist.

Typing values is tested in CI with real mouse events sent through a window (`tests/ValueEntryTests.cpp`). Keyboard focus inside REAPER is not, so that part stays on the checklists.

`scripts/get-latest.ps1` and `scripts/install.ps1` have installed into the real `%USERPROFILE%\VST3-Dev`.

## Build times

| Run | Total | Build | sccache hit rate |
|---|---|---|---|
| Skeleton, cold | 19m18s | 858 s | 0 % |
| Skeleton, warm | 2m17s | 64 s | 98 % |
| Kicker, large change | 5m48s | | 75 % |
| Kicker, small change to shared code | 3m19s–4m11s | | |
| Three plugins, code change | 4m59s–5m11s | | |
| Four plugins, code change | 4m48s–5m30s | | |
| Five plugins, code change | about 6m | | |

Target: warm one-plugin build under about 6 minutes (met). The full-suite target of 15 minutes is on track, at about 5 minutes for four plugins with a warm cache. The runner image changes about weekly, which refreshes the dependency cache and adds about 4 minutes of configure time to the next run.

## Decisions

- JUCE pinned to `8.0.17-security`, the newest tag on the JUCE 8 line. JUCE 9 exists, but the brief asks for JUCE 8.
- Compiler cache is sccache, because the cache action's README recommends it on Windows.
- Static MSVC runtime, so the plugins don't depend on the VC++ redistributable.
- Plugin processor and editor sources are compiled directly into `fancy-screens` and `fancy-tests`. Each plugin's `createPluginFilter()` sits in a separate `PluginEntry.cpp` so the symbols don't clash.
- CI found a real click: after an oversampling change, the dry path restarted at full level once the emptied delay line refilled. The output now stays silent until the delay and filters have settled.
- `fancy_core` is plain C++ for DSP. `fancy_ui` compiles into each consumer so it picks up that target's JUCE settings.
- Git identity is set in this repo only, using the GitHub no-reply address.
- All geometry is in native Figma units at 100 %. The Kicker window is 392 × 472, and the user confirmed they prefer this larger size.
- Knob pointers follow the parameter value and range, not the positions drawn in Figma. The user confirmed this.
- Kicker and Exciter meters are a stereo pair per side, with one readout per pair, as the zoomed mockup shows.
- Header knob and the EDIT drawer's Output are the same parameter. The drawer is an overlay on the left panel.
- Kicker `q` range (0.5–10, default 2.0) and `output` range (-24…+12 dB) were chosen here; the brief doesn't give them.
- The CI build step runs with `-k 0`, so one failed file doesn't hide the compile errors in the others.
- `tools/screens` also renders `gallery`, a sheet of the fader, dropdown and other controls the Kicker doesn't use.

## Open questions

- **Figma token:** the token pasted into an earlier conversation was revoked by the user (confirmed 13 November 2026). Never store a token in this repo. The Figma data is committed, so a new token is only needed to export again.
- pluginval's Steinberg VST3 validator step now runs, with the validator CI builds for Phase 2.1 H.7.

## Known warnings

- GitHub reports that `hendrikmuhs/ccache-action` and `ilammy/msvc-dev-cmd` target Node.js 20 and are being run on Node.js 24. Both work today.

## The "Now" section as of 23 November 2026

Moved here word for word from `docs/PROGRESS.md` on 23 November 2026, when that file was cut back to a short status.

- **FIR (Q2.7)**: Resonance mode and CPU stability, green in run 43742763641 (commit `ff534e3`, 516 test cases); as built in `docs/fir.md`. Released as v1.6.0 on 15 November 2026. The user checked Resonance in REAPER on 16 November 2026: fine. The paced FIR benchmark's second run (43773992670) agrees with 43742763641 within 20 % on every ratio to Fancy Comp (13 to 18 % lower); absolute CPU moved up to 23 % (Gate) between runners.
- **Current item: Mac** (`docs/mac.md`), **approved by the user on 15 November 2026, every recommended option.** Step 1 (portable code) green on Windows in run 43765631996. Step 2 (the `macos` CI job, VST3) green in run 43773992670: universal, all tests natively and under Rosetta, validators, host harness, FancyBench. Step 3 (Audio Units, `auval`, Gate as a music effect) green in run 43784934209. Step 4 (packaging: `install.sh`, `get-latest.sh`, signing, README, checklists) green in run 43788151856, installed on the user's Windows PC. **Step 5 in progress:** `strip -x` and `-dead_strip` done (artifact 331 to 197 MB, run 43807988300); Verb's library stays embedded (user, 16 November 2026). Pre-release **v1.7.0-beta.1** (Mac zip only, made with `ditto` so permissions survive; run 43812185484, commit `a027396`) published on 16 November 2026 for the Mac tester. Then the listening check on a Mac in Ableton Live, the tester's DAW (the checklists' Mac sections) and the first release with both zips. As built in `docs/mac.md`, section 9. **User zips** (`docs/mac.md` section 6.1, approved 21 November 2026; no installers or signing for now): Windows is a `VST3` folder to copy into `C:\Program Files\Common Files\VST3`; Mac is `VST3`, `Components` and a double-click `Install Fancy Plugs.command` (one Open Anyway). CI builds them as `release-zip-win64-<sha>` and `release-zip-macos-<sha>`; green on both in run 44863290860 (commit `92d9033`: 46 and 169 MB), with the Mac `.command` installing from a quarantined unzip. Same run: FancyBench smoke passes again (Verb's preset todo; median of three CPU timings for the Mac flake). The README and website install sections switched with v1.7.0 (released 22 November 2026).
- **Manual PDF** (user, 16 November 2026): `docs/manual/Fancy-Plugs-Manual-1.6.pdf`, 118 pages: title page, the cover knob's arc a smooth gradient through the seven accents (user, 16 November 2026), linked contents and bookmarks, two shared chapters, a chapter per plugin (quick start, the plugin's manual with each screenshot under the section that explains it, a control reference of every parameter with range, default and description), glossary and credits. Built by `tools/manual/` (README there); rebuild it for each release.
- **Website** (user, 16 November 2026): approved and built, `docs/website-plan.md` section 12 (as built). `tools/site/build.py` builds 23 pages from `site-src/`, the README and the manual; `.github/workflows/pages.yml` publishes them to https://alfrednoonoo.github.io/fancy-plugs/. Every plugin's every view (55 screenshots, 34 added to `docs/images/` from run 43812185484) is a tab with its own hotspots. Checks: contrast, links, structure, console errors and a 30-step click-through, all passing locally. Changes on 17 November 2026 (user): the audio player is switched off (`SHOW_PLAYER` in `tools/site/build.py`); motion made clearly visible (stronger reveals that now include text, tiles lifting on hover, the hero sliding), checked in headless Edge; **demo clips** of each real plugin in use (`docs/website-plan.md` section 7.1, approved 17 November 2026): `fancy-screens --demos` renders frames, CI encodes them into the `demos-<sha>` artifact, the site lays each clip over its screenshot (tiles and hero; checked in headless Edge). Fancy TS's and Fancy Chorus's clips (run 45087209567, 23 November 2026) joined them; the fourteen earlier clips from run 44061446742 are in `site-src/video/` (4.8 MB, named by the site's slugs) and published. Green on Windows and Mac in run 44066241106. To refresh one after a look change: download `demos-<sha>`, copy its `.webm` and `.mp4` over. The user checked the site in a real browser on 17 November 2026: fine. **Fancy TS and Fancy Chorus pages** added (user, 22 November 2026): `site-src/data/plugins.json` (Dynamics now seven tiles, Space and time four), `tiles.seven` and `tiles.four` in `site.css`, "sixteen" throughout, and the download page and the manual's install chapter for the v1.7.0 user zips; built locally (25 pages) and checked in headless Edge. No demo clips for TS and Chorus yet (the tiles show the screenshot).
- **Content** (user, 16 November 2026): plan approved, `docs/content-plan.md`. The intro film is built in two cuts with HyperFrames and a generated voice (`content-src/video/`, renders in the git-ignored `content/`; as built in section 6 of the plan). Approved by the user on 17 November 2026: Michael's voice, the 9:16 cut as one centred column, a `.srt` per cut, renders kept git-ignored. Carousels (1080 x 1350, section 7 of the plan): all fourteen are built (`content-src/carousels/<slug>.py`, renders in `content/carousels/<slug>/`) and **approved by the user on 17 November 2026**. An intro carousel for the whole suite (`suite.py`, six slides, published before Comp's) is built and approved by the user on 17 November 2026. No piece spells the address: "Link in bio", and "Link in description" on the 16:9 film (user, 17 November 2026).
- **REAPER theme** (user, 21 November 2026): design note `docs/reaper-theme.md` and mockup `design/reaper-theme-mockup/` approved (light tint, 24-colour rainbow palette, knobs and faders in the track colour, menus and title bar through REAPER's dark mode). Stage A (colours, fonts, palette action) built, fixed after the user's screenshots (static Inter 18pt) and checked in REAPER. Stage B (100 images with Pillow, in the user's `ColorThemes` as "Fancy Plugs (Stage B preview)") done and checked in REAPER from the user's screenshots on 21 November 2026, including the coloured toolbar the user chose. Stage C started (user, 21 November 2026): track panel, mixer, master, transport, meter images and Compact layouts built and checked in REAPER. Meters red at the top through yellow to green; the track panel meter stays upright with REAPER's stripes (user). The mixer FX list shows when the mixer is tall enough. **Now the main theme** (user): one `Fancy Plugs.ReaperThemeZip` from `python tools/theme/build.py`, built by the `reaper-theme` workflow, installed for the user; FX list slots to check in REAPER.
- **Phase 4** (`docs/enhancements.md`): **every v1.7.1 design note is approved** (user, 23 November 2026, all A): items 23 to 45 and Kicker's Duck, with 29 folded into 27, 30 and 31 dropped, and Sature's Knee dropped; **mockups 53 to 64 drawn for every v1.7.1 item, for approval** (23 November 2026; `design/phase4-mockup-src/w2b_mockups.py`, screenshots from run 45087209567): Gate 53 and 54, Comp 55, Room 56, Delay 57, MultiComp 58, FIR 59, DS and DS-Mini 60, Sature 61, Exciter 62, Kicker 63 (Duck and Clip oversampling), Verb 64. Where things didn't fit, windows grow rather than squeeze (user, 23 November 2026): Gate 790 x 465, Delay 820 wide, FIR 830 wide, Room 529 tall, Kicker 432 wide (so its DUCK tag sits beside EDIT); Sature's, Exciter's and Kicker's drawers get a second page. Layout points that differ from the notes' wording are named in each mockup (Gate's Up ratio in Ratio's place, Delay's wave switch under Rate, Kicker's Clip oversampling on the drawer's second page). Started on 21 November 2026 at the user's word, before the Mac release. **Wave 1: all thirteen plugins coded, documented (As built, manual, checklist) and green** in run 44951967529 (commit `535819e`); REAPER checks passed (user, 22 November 2026). **Wave 2** (order in `docs/enhancements.md`): items 1 (MultiComp dynamic phase), 2 (FIR depth nodes) and 3 (Comp Host sync) coded and green in run 44951967529. Items 4 to 9 (Gate Host sync, Sature outer bands, Comp Optical, Verb decay module, Verb ducking and gate, Limit clipper) approved, all A (21 November 2026). Mockups 44 to 49 approved by the user on 22 November 2026. **Items 4 to 9 green** in run 44977714992 (commit `af25e31`, 22 November 2026). Wave 2 items 1 to 9 passed in REAPER (user, 22 November 2026). As built, manual and checklist written for each. **v1.7.1, Kicker sidechain Duck:** approved, all A (`docs/kicker.md`, last section), model `docs/research/kicker-duck-model.py`. **v1.7.1, Wave 2 items 40 to 45 (Exciter two bands, Punch, high cut, width, minimum-phase oversampling; Kicker oversampled clipper):** approved, all A (`docs/exciter.md` and `docs/kicker.md`, last sections), model `docs/research/exciter-kicker-w2-model.py`. **v1.7.1, Wave 2 items 35 to 39 (Sature curve shaping, Diode and Fold, cuts, harmonic spread, Mid/Side):** approved, all A (`docs/sature.md`, last section), model `docs/research/sature-w2b-model.py`. **v1.7.1, Wave 2 items 32 to 34 (DS Mid/Side reduction, Hiss mode, DS-Mini Hiss profile):** approved, all A (`docs/ds.md`, last section), model `docs/research/ds-w2b-model.py`. **v1.7.1, Wave 2 items 30 and 31 (Limit Mid/Side link, external sidechain):** both dropped (user, 23 November 2026) (`docs/limit.md`, last section), model `docs/research/limit-w2-model.py`. **v1.7.1, Wave 2 items 27 to 29 (FIR ratio curve, Mid/Side, EQ-mode dynamics):** approved, all A (`docs/fir.md`, last section), model `docs/research/fir-w2-model.py`. **v1.7.1, Wave 2 items 23 to 26 (MultiComp per-band lookahead, detector EQ, crossover slope, GR history):** approved, all A (`docs/multicomp.md`, last section), model `docs/research/multicomp-w2-model.py`. **v1.7.1, Wave 2 item 22 (Delay LFO shape and stereo phase):** design note approved, all A, the shape switch drawn as wave symbols (22 November 2026) (`docs/delay.md`, last section), model `docs/research/delay-lfo-model.py`. **v1.7.1, Wave 2 items 19 to 21 (Room Low decay, Attack, sidechain Ducking):** one design note approved, all A (22 November 2026; `docs/room.md`, last section), model `docs/research/room-w2-model.py`. **v1.7.1, Wave 2 items 17 and 18 (Verb Attack, Verb Extra width):** design notes approved, all A (22 November 2026; `docs/verb.md`, last two sections), model `docs/research/verb-attack-width-model.py`. **v1.7.1, Wave 2 items 15 and 16 (EQ brickwall slope, EQ Character):** design notes approved, all A (22 November 2026) (`docs/eq.md`, last two sections), models `docs/research/eq-brickwall-model.py` and `eq-character-model.py`. **v1.7.1, Wave 2 items 13 and 14 (Comp six-band sidechain EQ, Comp link modes):** design notes approved, all A (22 November 2026) (`docs/comp.md`, last two sections), models `docs/research/comp-sceq-model.py` and `comp-linkmodes-model.py`. **v1.7.1, Wave 2 items 11 and 12 (Gate Transient detector mode, Gate Upward mode):** design notes approved, all A (22 November 2026; `docs/gate.md`, last two sections); mockup next, models `docs/research/gate-transient-model.py` and `gate-upward-model.py`. **Wave 2 item 10 (DS dual-band):** design note approved, all A (22 November 2026), `docs/ds.md` (Phase 4 Wave 2 section), model `docs/research/ds-dual-model.py`; mockup 52 approved with yellow for the Low band (user, 22 November 2026); **green** in run 45068210426 (Dual band 58 % over DS, target 60 %); REAPER check passed (user, 22 November 2026). Notes: Room keeps its own ducker and gate (Verb's are `fancy::dsp::WetDucker`/`WetGate`, the same arithmetic); Limit's tests 3 and 4 are looser than its note, with the reason in its As built. Python edits on Windows write CRLF: run `python tools/fix_eol.py` before committing script-edited files. **New plugins:** Fancy TS (renamed from Fancy Transient by the user; orange) design note approved (all A), `docs/ts.md`, coded and green in run 44980548512; CPU (median of five, run 45036995817) 0.59 x Comp at its defaults and 1.21 x with Clip output at 4x, both under target; REAPER check passed by the user on 22 November 2026. Gate's drawer z-order (Wave 1) and Limit's Clip knob fixed, green in run 44983042957. **Fancy Chorus** (new pink accent): design note `docs/chorus.md` approved (decisions 1 to 4 all A, 22 November 2026); its two follow-up points settled as recommended (one-knob Ducking as in Delay; 2 voices in presets only). **Coded and green** on 22 November 2026 at the user's word (`plugins/chorus/`, run 45052618864): CPU 1.15 x Comp at its defaults and 1.48 x at 6 voices, both under target; REAPER check passed by the user on 22 November 2026. Survey: `docs/research/new-plugins-features.md`. **Phase 5:** Fancy Harmony (user). FIR's other Wave 2 items are now in the ordered list (27 to 29).
- **Release plan** (user, 22 November 2026): **v1.7.0 next**, with everything to Wave 2 item 10 and the Mac build; then Wave 2 items 11 to 46 and Kicker's sidechain Duck as **v1.7.1** and Wave 3 as **v1.7.2** (`docs/enhancements.md`).
- **Then:** Phase 3's Q2 list is done with FIR. Phase 4 is planned in `docs/enhancements.md`. Q3's saved-state fixtures for v1.1.0/v1.2.0 (`tests/data/`) are still open, and the FancyBench head-to-head for Verb is the user's (its presets need exporting from REAPER; MultiComp and FIR done on 17 November 2026, `docs/research/bench-2026-11-17.md`, where FIR's one 98 % block wants a re-run). FabFilter Pro-C 3, Pro-Q 4 and Pro-MB are set up in the bench's compressor, EQ and multiband files, names checked (commit `81415f5`).
- **Latest release:** [v1.7.0](https://github.com/alfrednoonoo/fancy-plugs/releases/tag/v1.7.0), 22 November 2026: the first with Windows and Mac zips (the user zips of `docs/mac.md` §6.1), Fancy TS and Fancy Chorus, Phase 4 Wave 1 and Wave 2 items 1 to 10; manual `docs/manual/Fancy-Plugs-Manual-1.7.pdf` (137 pages); website updated (`site-src/data/release.json`, TS and Chorus pages). DS dual-band passed in REAPER (user, 22 November 2026); the Mac tester's listening check in Ableton Live still to do; findings go into v1.7.1.

## The "Now" section's v1.7.1 notes, as they stood at its release (25 November 2026)

- **Next: v1.7.1.** Design notes for Wave 2 items 11 to 45 and Kicker's sidechain Duck are approved, all A (22 and 23 November 2026): item 29 is folded into 27, items 30 and 31 and Sature's Knee are dropped. Item 46 (EQ band list, ▲): layout A approved (mockup 66), note waiting for approval. Mockups 53 to 64 (`design/phase4-mockup-src/w2b_mockups.py`, screenshots from run 45087209567) are **approved by the user, 23 November 2026**, each recorded in its note's build order. Windows grow rather than squeeze (user): Gate 790 x 465, Delay 820, FIR 830 and Kicker 432 wide, Room 529 tall. Items 15 and 16 (EQ) need no mockup. **Gate 11 and 12 are built and green** (run 45125270876, commit `82a0bd6`; Gate 790 x 465), waiting for the user's REAPER check (`docs/gate-checklist.md`, last section). **Comp's level history in dB** (user, 23 November 2026; `docs/comp.md`, "v1.7.1: level history in dB", Decisions 1 to 3 A, mockup 65) is built and green (run 45131497194, commit `750f699`; `comp-history` matches mockup 65), waiting for the user's REAPER check (`docs/comp-checklist.md`, section "Level history in dB"). **Comp items 13 and 14** (six-band detector EQ with 12/24/48 dB/oct cuts, and link modes; mockup 55; with the user's changes: every band 20 Hz to 20 kHz, make-up and Character on M>S's and S>M's untouched channel, and the CPU target) are built and green (run 45159840182, commit `fceda32`; figures in `docs/measurements/comp-w2-sceq.txt`), waiting for the user's REAPER check (`docs/comp-checklist.md`, last section). **EQ items 15 and 16** (Brickwall 96 dB/oct cut slope, Character Clean/Subtle/Warm; `docs/eq.md`, both "As built"; tests `tests/EqW2Tests.cpp` from `docs/research/eq-w2-prepush.py`) are built and green (run 45167508920, commit `1c7d4b8`; CPU in `docs/measurements/eq-w2.txt`: 24 Brickwall cuts 5.0 %, 0.21 % per cut, within the per-cut target the user chose), waiting for the user's REAPER check (`docs/eq-checklist.md`, last Phase 4 section). **Verb items 17 and 18** (Attack on the Reverb generator, Extra width in SETUP; `docs/verb.md`, both "As built"; tests `tests/VerbW2bTests.cpp` from `docs/research/verb-attack-width-prepush.py`) are built and green (run 45175938464, commit `221f924`, on its re-run; `verb-generators` and `verb-edit` match mockup 64), waiting for the user's REAPER check (`docs/verb-checklist.md`, last section). **Room items 19 to 21** (Low decay, Attack, Duck from Sidechain with Listen to ducking; window 529 px tall; `docs/room.md`, Wave 2 section 7; tests `tests/RoomW2Tests.cpp` from `docs/research/room-w2-prepush.py`, tests 2 and 3 changed as recorded there) are built and green (run 45200635372, commit `6b62097`; `room` and `room-edit` match mockup 56; CPU in `docs/measurements/room.txt`: Normal 1.64 %, with Low decay and Attack 2.16 %), waiting for the user's REAPER check (`docs/room-checklist.md`, last Phase 4 section). **Delay item 22** (LFO shape Sine/Triangle and Stereo 0 to 180° per tap; window 820 px wide; `docs/delay.md`, Wave 2 section 6; tests `tests/DelayW2Tests.cpp` from `docs/research/delay-lfo-prepush.py`, against `tests/LegacyDelayW1Dsp`) is built and green (run 45238461045, commit `c5fde81`; `delay-motion` matches mockup 57), waiting for the user's REAPER check (`docs/delay-checklist.md`, last Phase 4 section). **MultiComp items 23 to 26** (per-band Look with Set all bands, detector HP/LP/Tilt, per-crossover slopes, GR history; `docs/multicomp.md`, Wave 2 section 8; tests `tests/MultiCompW2bTests.cpp` from `docs/research/multicomp-w2b-prepush.py`, against `tests/LegacyMultiCompW2Dsp`; old states migrate through the new `FancyProcessor::migrateParameters`) are built and green (run 45273564701, commit `cef70cc`, Mac on its re-run; `multicomp`, `multicomp-edit` and `multicomp-history` match mockup 58), waiting for the user's REAPER check (`docs/multicomp-checklist.md`, last Phase 4 section). **FIR items 27 and 28** (ratio curve with 29 folded in, Mid/Side; `docs/fir.md`, Wave 2 "ratio curve, Mid/Side" section 7; tests `tests/FirW2bTests.cpp` from `docs/research/fir-w2b-prepush.py`; window 830 px; fixes a level dip on every engine switch) are built and green (run 45375325187, commit `2e9d505`; `fir-ratio` and `fir-edit` match mockup 59; the Windows heap corruption of the runs before was the Mid/Side switch test writing past its buffers), waiting for the user's REAPER check (`docs/fir-checklist.md`, last section). **Pre-build checks of the rest of Wave 2** (24 November 2026, models only, no code; each in its note's "Pre-build check" section) found tests that would fail as written; **the user decided all of them on 24 November 2026**, each recorded at the end of its note's "Pre-build check": Kicker's clipper test 2 realistic (4x at least 30 dB under Off) and Duck's release 30 ms, measured over the last 100 ms before each kick; DS's Hiss mode gets its own 15 ms envelope detector, test 3 at least 4.5 dB; Sature's Diode and Fold held to Clip's aliasing limits, ADAA only when oversampled; Exciter's minimum phase (item 44) **dropped** (Decision 4 B; mockup 62 loses its Oversampling filter row), and its test 2 checks the top band's added part is bit-identical with Band 2 on. **DS items 32 to 34** (Reduce Both/Mid/Side, Hiss mode, DS-Mini's Hiss profile; `docs/ds.md` and `docs/ds-mini.md`, both "As built"; tests `tests/DsW2bTests.cpp` and `tests/DsMiniW2bTests.cpp` against `tests/LegacyDeEsserW2`; Hiss test 3 measured -5.32 dB in CI, model `docs/research/ds-hiss-build-check.py` -5.45) are built and green (run 45384736719, commit `9dc3c0c`; `ds-dropdown-reduce` and `dsmini-hiss` menus match mockup 60; the `ds-hiss` and `dsmini-hiss` shots were re-taken without the earlier shots' drawer and typed value in the next push), waiting for the user's REAPER check (`docs/ds-checklist.md` and `docs/ds-mini-checklist.md`, last sections). Screenshot leftovers (Delay `tooltip-wave`, MultiComp `slope-menu`) and the manual reference tables for every v1.7.1 control (`tools/manual/content.py` RANGE_W2B, DESC_W2B; trial build 164 pages) done 25 November 2026. **Sature items 35 to 39** (Offset, Diode and Fold, Low and High cuts, Spread, Channels; `docs/sature.md`, section 10; tests `tests/SatureW2bTests.cpp` against `tests/LegacySatureW2Dsp`) are built and green (run 45435263183, commit `655667a`, Mac on its re-run; `sature-page-shape`, `sature-page-tone` and `sature-type-fold` match mockup 61, `ds-hiss` mockup 60; CPU 1.78 % at the defaults, in `docs/measurements/sature.txt`; the first run failed only because those shots and DS's Hiss shot were pop-up openers that open nothing, now views in `tools/screens`), waiting for the user's REAPER check (`docs/sature-checklist.md`, last section). **Exciter items 40 to 43** (Band 2, Punch, High cut, Width; `docs/exciter.md`, section 10; tests `tests/ExciterW2bTests.cpp` from `docs/research/exciter-w2b-prepush.py`, against `tests/LegacyExciterW1Dsp`; test 2 measures 400 Hz to 1 kHz, user, 24 November 2026; Punch's detector changed from the design model's, recorded in section 10) are built and green (run 45451969543, commit `5c8681c`; test 2 in CI -30.9 to 12.1 dB, as the model; `exciter-edit` and `exciter-harmonics` match mockup 62, the Harmonics page's bottom caption moved 7 px down in the next Exciter push), waiting for the user's REAPER check (`docs/exciter-checklist.md`, last Phase 4 section). **Kicker's item 45 and Duck** (Clip oversampling; Duck with Sidechain or Host sync, the DUCK tag; window 432 px; `docs/kicker.md`, both sections 7 "As built"; tests `tests/KickerW2Tests.cpp` from `docs/research/kicker-w2-prepush.py`, against `tests/LegacyKickerW1Dsp.h`) are green on Windows (run 45473290714, commit `4719d2f`, after fixing 4x's JUCE allpass; 4x -71.9 dB, latency 68; CPU with Duck and 4x 1.80 %; **green on Windows and Mac in run 45514445844** (commit `81e8f1e`); `kicker-duck` and `kicker-duck-edit` match mockup 63. **EQ's item 46** (band list and groups): layout A of mockup 66 approved by the user, 24 November 2026 (B and C drawn, not chosen); its design note (`docs/eq.md`, "Phase 4 Wave 2: band list and groups", Decisions 1 to 4, all A, approved by the user, 24 November 2026) is built (section 7 "As built"; tests `tests/EqGroupsTests.cpp` from `docs/research/eq-groups-prepush.py`): **green on Windows and Mac in run 45514445844** (commit `81e8f1e`); `eq-list` and `eq-groups` match mockup 66. **Every v1.7.1 item is built and green.** The user moves installed builds to the default VST3 folder (REAPER does not scan `VST3-Dev`); on 25 November 2026 it held `81e8f1e`. Next: the user's REAPER checks of all of Wave 2 (each plugin's checklist, last section), then the release (recipe in Releases). **REAPER checks wait until all of Wave 2 is built** (user, 23 November 2026): keep building in order without waiting for sign-offs; the user checks every Wave 2 item together when they give the go-ahead. Then the rest in the order of `docs/enhancements.md`, **one plugin per push** (user, 23 November 2026), each with its Python model and the pre-push checklist in `CLAUDE.md`. Start a fresh session every one or two items (user, 23 November 2026).

## PROGRESS.md "Now", v1.7.2 item, as it stood on 26 November 2026

- **Next: v1.7.2** (Wave 3, `docs/enhancements.md`): Limit multiband (▲), Gate multiband (▲), EQ spectral dynamics, Verb freeze and shimmer, Room shimmer, Delay reverse and pitch taps. Design note approved first, one plugin per push, each with its Python model and the pre-push checklist in `CLAUDE.md`; the two ▲ items need layout approval before their note. **Approved 26 November 2026, A in every decision** (EQ keeps decision 1's B, a drawer FFT size, as its only fallback): the four non-▲ notes, each a "Phase 4 Wave 3" section with its model: EQ spectral dynamics (`docs/eq.md`, `eq-spectral-model.py`), Verb Freeze and shimmer (`docs/verb.md`, `verb-freeze-model.py`, `shimmer-model.py`), Room shimmer (`docs/room.md`, `shimmer-model.py room`), Delay reverse and pitch taps (`docs/delay.md`, `delay-reverse-pitch-model.py`). They share a new `fancy::dsp::PitchShifter` (built with whichever of Delay or Verb comes first) and EQ moves FIR's STFT framing into `fancy-core`. Mockups follow approval: 69 Delay, 71 EQ, 72 Verb, 73 Room. **Mockup 69 approved** (user, 26 November 2026: the window grows 64 px to 884 x 472 rather than tightening the knobs). **Delay's Wave 3 is built and pushed** (`docs/delay.md`, Wave 3 section 8 "As built"; `fancy::dsp::PitchShifter` in `fancy-core`, tests `tests/DelayW3Tests.cpp` and `tests/PitchShifterTests.cpp` from `docs/research/delay-w3-prepush.py`; manual and checklist sections added): **green** in run 45799546744 (commit `db30e13`; the first run's click came from Pitch's warm-up, fixed); `delay-reverse` and `delay-motion` match mockup 69. CPU: four +12 st taps add 0.60 % (Mac) and 1.85 % (Windows), within the restated target. Next: the user's REAPER check (`docs/delay-checklist.md`, last section). At the release: Delay's manual reference tables (`tools/manual/content.py`) for Pitch and Reverse. **Mockup 72 approved, A** (user, 26 November 2026: the SETUP drawer reaches over the chain strip; the window stays 866 x 697). **Verb's Wave 3 is built and pushed** (`docs/verb.md`, Wave 3 section 8 "As built"; `verb::SpectralFreeze` and `verb::ShimmerLoop` in `plugins/verb/src/VerbW3.*`; `PitchShifter`'s range grew to +-24 st; tests `tests/VerbW3Tests.cpp` from `docs/research/verb-w3-prepush.py`; test 2 looser than the note, reason in As built; manual and checklist sections added): waiting for CI. Then: fill in its CPU figures, check `verb-frozen` and `verb-shimmer` against mockup 72, and the user's REAPER check (`docs/verb-checklist.md`, last section). **Mockup 71 approved** (user, 26 November 2026). **EQ's spectral dynamics are built** (`docs/eq.md`, Wave 3 section 8 "As built"): commit `deaa67f` moves FIR's framing into `fancy::dsp::StftFrames` (held bit-identical by `tests/StftFramesTests.cpp` against `tests/LegacyFirW2Engine`), then `eq::SpectralStage` (`plugins/eq/src/EqSpectral.*`), `b1spectral` to `b24spectral`, the SPECTRAL chip, the graph's per-frequency total and the list's S; tests `tests/EqW3Tests.cpp` from `docs/research/eq-spectral-prepush.py`; manual and checklist sections. Pushed after Verb's run, waiting for CI. Then: CPU figures for both, check `eq-spectral`, `eq-spectral-list`, `verb-frozen` and `verb-shimmer` against mockups 71 and 72, and the user's REAPER checks (`docs/eq-checklist.md` and `docs/verb-checklist.md`, last sections). **Verb green** in run 45812307234 (commit `27b03fa`); Freeze's CPU was over target (+0.98 % Windows, +0.35 % Mac against < 0.3), so commit `0bb572a` makes it one complex inverse FFT and a step table, lengthens Shimmer's note box and fixes `verb-frozen`'s rack scroll. EQ's run 45819322589 failed one test on both platforms, the pre-Q2.4 state test's parameter count (Spectral on bands 17 to 24), fixed in `3848b23`; its Mac CPU: four spectral bands 0.791 % (target < 1). Both pushed together: **green in run 45826938789**. `verb-frozen` and `verb-shimmer` match mockup 72. CPU (figures in each As built): EQ's four spectral bands are 1.257 % on Windows (target < 1, over; Mac 0.732 %), Verb's Freeze +0.361 % on the Mac (target < 0.3, over; Windows +0.274 %): the user restated Verb's (met) and chose to optimise EQ: paired complex FFTs in `StftFrames` (FIR untouched) and `exp` gains, pushed with the fix for `eq-spectral` (it was in the List view) and `eq-spectral-list` (leftover bands). EQ's four spectral bands then measured 0.849 % on Windows (run 45844235109, met). The shot fix matched mockup 71 apart from panel 2's dip in the total, now drawn for the shot by `EqGraph::showPreviewSpectral`: pushed with a full re-run (the Mac job was dropped by GitHub). Next: that run green on both, EQ's Mac CPU and `eq-spectral` against panel 2. **Mockup 73 approved, A** (user, 26 November 2026: the drawer's empty bottom-left, window unchanged). **Room's Wave 3 is built** (`docs/room.md`, Wave 3 section 8 "As built": the loop energy is a fitted correction of Auto gain's sum, as the plain sum let long decays pass more than 1; tests `tests/RoomW3Tests.cpp` from `docs/research/room-w3-prepush.py`, legacy against `tests/LegacyRoomW2Dsp`; manual and checklist sections; screenshot `room-shimmer`). Tests green on both in run 45855736195 (commit `00a2d21`); Shimmer adds +0.290 % (Windows) and +0.271 % (Mac), target < 0.3; `room-shimmer` matches mockup 73. Every W3 CPU line now times Fancy Comp at its defaults in the same test (`tests/CompCpuReference.h`) and prints ratios (user, 26 November 2026); run 45863329197 (commit `1639b92`, green; ratios in each As built): **EQ's four spectral bands are over on Windows again** (1.256 % = 2.51 x Comp; Mac 1.86 x; Comp costs the same on both, so it's JUCE's FFT, and 0.849 % was a fast runner) and **Verb's Freeze is +0.311 % on Windows** (target < 0.3): both for the user to decide (optimise, or restate as a ratio to Comp). **Limit multiband (▲): mockup 74, layout A approved** (user, 26 November 2026: a BANDS card, window 760 x 637). Its note (`docs/limit.md`, "Phase 4 Wave 3: multiband limiting", model `docs/research/limit-multiband-model.py`: three bands halve the kick's pumping of the mids, band ceilings 3 dB under Ceiling halve it again) is **waiting for approval**, Decisions 1 to 4. Then Gate multiband (▲) needs its layout approved. The user's REAPER checks (Delay, Verb, EQ, Room; each checklist's last section) wait for the user. Start a fresh session every one or two items (user, 23 November 2026). The user moves installed builds to the default VST3 folder; REAPER does not scan `VST3-Dev`.

## PROGRESS.md "Now", as it stood at the v1.7.2 release (27 November 2026)

- **Next: v1.7.2** (Wave 3, `docs/enhancements.md`; each item's details in its design note's "As built"). Built and green: Delay reverse and pitch taps, Verb Freeze and shimmer, EQ spectral dynamics, Room shimmer; every W3 CPU line prints its ratio to Fancy Comp (`tests/CompCpuReference.h`). **Optimising** (user, 26 November 2026, after run 45863329197: EQ's four spectral bands 2.51 x Comp on Windows, Verb's Freeze +0.311 % against < 0.3): `fancy::dsp::ComplexFft` (its own SSE FFT on Windows, vDSP on the Mac, bit-identical there) for EQ's paired STFT and Freeze's inverse, and fast per-bin dB and gain in EQ, commit `9ec6078`, green in run 45885824732: Freeze +0.250 % (met); EQ's four spectral bands 1.88 x Comp on Windows, 1.69 x on the Mac: met, the target restated by the user as under 2 x Comp (26 November 2026). **EQ:** Delete or Backspace deletes the selected band, asking first if it was changed, Enter to confirm (user, 26 November 2026). **Limit multiband (▲):** mockup 74 A and the note approved with every option A (user, 26 November 2026); built and **green** in run 45897768844 (`docs/limit.md`, Wave 3 section 8; the crossover moved to `fancy::dsp::MinPhaseCrossover`; tests `tests/LimitW3Tests.cpp`): four bands add 2.08 x Comp (Windows) and 1.75 x (Mac), target < 2.5 x; `limit` and `limit-bands` match mockup 74 A, the Crossover dropdown widened to 157 px so its text fits (pushed, check the next run's shot). **Gate multiband (▲):** mockup 75 A and the note approved with every decision A (user, 26 November 2026); **green** in run 45915238649 (commit `efac241`; `docs/gate.md`, Wave 3 section 8; tests `tests/GateW3Tests.cpp`, v1.7.1 held by `tests/LegacyGateW2bDsp.*`): three bands add 1.63 x Comp (Windows) and 1.83 x (Mac), target < 2 x; `gate` and `gate-bands` match mockup 75 A (the band Threshold knobs' default mark, which sat over their label, removed and checked in run 45919692845). **Comp History on the main page** (user, 27 November 2026, a late Wave 3 addition): mockup 76 A (above the knobs) and mockup 77 C1 (smaller knobs in two rows, window 934 x 747) approved; its note (`docs/comp.md`, "Phase 4 Wave 3: History on the main page") is approved, every decision A (user, 27 November 2026): **green** in run 45919692845 (commit `5924307`, 833 test cases; section 7 of the note; tests `tests/CompW3Tests.cpp`); `comp` matches mockup 77 C1 and the drawer shots show the history shortened above the drawer. At the release: the site's Comp views (its `comp-history` view goes) and window size. Every Wave 3 item is built, and every REAPER check passed (Delay, Verb, EQ, Room, Limit, Gate, Comp; user, 27 November 2026): **the release of v1.7.2 is next**, by the release recipe below. The manual's reference rows for Wave 3's controls whose names don't meet a manual table row (Delay's Reverse and Pitch, EQ's Spectral, Verb's Freeze and Shimmer, Room's Shimmer interval, Limit's and Gate's per-band rows) are in `tools/manual/content.py`; check them against `ref.py`'s "missing" list at the release. Start a fresh session every one or two items (user, 23 November 2026). The user moves installed builds to the default VST3 folder; REAPER does not scan `VST3-Dev`.
- **Latest release:** [v1.7.1](https://github.com/alfrednoonoo/fancy-plugs/releases/tag/v1.7.1), 25 November 2026 (Wave 2 items 11 to 46 except the folded and dropped ones, Kicker's Duck; every REAPER check passed, user, 25 November 2026; manual 1.7.1, 164 pages). Open: the Mac tester's listening check in Ableton Live (of v1.7.0).
- **Open:** Verb's FancyBench head-to-head is the user's (presets to export from REAPER); FIR's one 98 % bench block wants a re-run (`docs/research/bench-2026-11-17.md`); Q3's saved-state fixtures for v1.1.0 and v1.2.0 (`tests/data/`). Verb's IR search fix is green (run 45624311597, commit `a5b9101`); its shots are back in the manual and on the site. Delay's label strip (mockup 67 A, 820 x 472) is green (run 45632577034, commit `bf09b80`, Mac on its re-run) and matches. EQ's band list in a large window (mockup 68 A, `docs/eq.md`, Decisions 1 to 3 A) is green on Windows and Mac (run 45649213148, commit `a74c0a1`, started by hand because the push event was lost) and matches; `eq-list-small` shows the delete cross. All three passed the user's REAPER check (26 November 2026). At the v1.7.2 release: Delay's and EQ's manual text and screenshots, the site's views, markers and Delay's window size (they stay at v1.7.1 until then).

## PROGRESS.md "Now", Phase 6 item, as it stood on 1 December 2026 (before step 3's last batch)

- **Next: Phase 6, a DSP review of all seventeen plugins** (user, 29 November 2026; no new plugin for now). For each plugin: is our DSP the usual and the best way (mainly CPU and efficiency); what sets the most used paid and free plugins of its category apart (up to 5 of each, third-party and DAW stock, never REAPER's own) and how ours compares; the category's rookie mistakes, checked in our code. Brief: `docs/research/phase6/BRIEF.md`; one research file per plugin there, plus `core.md` for `fancy-core`; then a plan, `docs/phase6.md`, grouped plugin by plugin. Decisions (user, 29 November 2026): notes first, no code until each item is approved; a faster or better engine that changes output becomes the default for new instances, and projects saved before it keep the old path through `stateVersion`; research run by parallel agents; leaders include DAW stock plugins. **All eighteen reviews are written** (30 November 2026: the seventeen plugins and `core.md`; the last thirteen in one session with no agents, as the user asked), and **the plan is `docs/phase6.md`**: the suite-wide patterns, an order of work (the per-plugin DSP revision P6-CORE-1 first, then the shared bit-exact items, then each plugin), every item in a table per plugin, and five decisions for the user. **The plan is approved** (user, 30 November 2026; section 4 of `docs/phase6.md`): one hidden DSP revision per plugin; steps 1 to 3 ship as **v1.7.5**; every item without *param* or *layout* is approved, those with them are deferred to step 6 for design notes; LIMIT-10 deferred; CORE-11 uses HIIR (after measuring), EXCITER-3 is our own; FIR-3's extra N/8 latency approved. **P6-CORE-1 (the DSP revision) is built and green** (30 November 2026, run 46397651319; As built in `docs/research/phase6/core.md`). **Step 2 is built and green** (CORE-2, 4, 5, 7, 10, run 46415013497; As built in `core.md`); CORE-8 moves to step 3, since it needs each plugin's revision. **Step 3, each plugin's bit-exact and correctness items**, in the order of `docs/phase6.md` section 3: **Comp done and green** (COMP-1, 2, 3 for every project; revision 1 for new instances: COMP-5 and CORE-8; run 46432712957; −14 % at defaults for saved projects, −23 % for new ones; As built in `docs/research/phase6/comp.md`; the Catch2 CPU reference now times a new instance, so "x Comp" figures divide by a faster Comp from this run on). **MultiComp done and green** (run 46460907221: MULTICOMP-1, 5, 11 and COMP-2's share for every project, revision 1 MULTICOMP-9; −21 % at Threshold 0 dB, −17 % compressing, −34 % on a mono bus; As built in `docs/research/phase6/multicomp.md`). MULTICOMP-7 moved to step 4, inside CORE-3 (user, 30 November 2026: not bit-exact after all). **Limit done and green** (run 46490731468: LIMIT-3 and the rest of 5 for every project; revision 1 LIMIT-1, 4, 7; −10 % at 4x with True peak, −14 % with oversampling off; LIMIT-1 is a hold at the smallest pending gain after a Lookahead or Style change, not the review's restart, model `docs/research/phase6/limit-model.py`; As built in `docs/research/phase6/limit.md`). LIMIT-8 goes to step 5. **Gate done** (run 46515685414: Windows green; the Mac's DSP tests and measurements passed, but its pluginval step failed twice to download pluginval (HTTP 618), so the next run's Mac pluginval covers it; GATE-1, 4, 5, 7, 13 for every project; revision 1 GATE-2, 3 and CORE-8; −24 % stereo, −31 % mono, −17 % at three bands; GATE-2 holds the level 25 ms and shortens Hold by as much, model `docs/research/phase6/gate-model.py`; GATE-9 dropped, it can't be bit-exact; As built in `docs/research/phase6/gate.md`). **GATE-12 = CORE-6** is still to do, once, for Delay, DS, Exciter, Gate and Kicker. **TS done and green** (run 46530982345: TS-2, 3, 4 for every project; revision 1 TS-5 = CORE-8; −40 % stereo, −42 % mono; As built in `docs/research/phase6/ts.md`). TS-6's measurement found Wet + Dry dipping up to 11 dB near 20 kHz with Clip oversampled: its fix changes the sound, so it goes to step 5. **DS and DS-Mini done and green** (run 46538575964: DS-1 to 6 for every project; revision 1 DS-11, DS-Mini following DS's revision; −26 % at defaults, −40 % mono, −45 % Linear phase; As built in `docs/research/phase6/ds.md`). DSMINI-2 goes to step 5. **EQ done and green** (run 46554131758: EQ-1, 2, 3, 11 for every project, EQ-4's graph draws the realised linear-phase curve; no revision; Windows −42 % at 8 bells, −29 % at 24 Brickwall cuts, the Mac within ±7 %; EQ-8 checked, the filter form stays, model `docs/research/phase6/eq8-model.py`; As built in `docs/research/phase6/eq.md`). EQ-9 goes to step 5. Then the rest of step 3 in section 3's order, then **P6-BENCH-1** (FancyBench A/B, `docs/phase6.md` section 5) before v1.7.5. The v1.7.5 manual names each plugin's new-instance-only fixes (listed in each design note's Phase 6 section). Start a fresh session every one or two items (user, 23 November 2026). The user moves installed builds to the default VST3 folder; REAPER does not scan `VST3-Dev`.
