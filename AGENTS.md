# Fancy Plugs: agent notes

`CLAUDE.md` and `AGENTS.md` are identical; change both together. The full brief is `docs/BUILD_PROMPT.md`. Later phases add `docs/BUILD_PROMPT_PHASE2.md`, `docs/BUILD_PROMPT_PHASE2_0_1.md` (Fancy Gate), `docs/BUILD_PROMPT_PHASE2_1.md`, `docs/BUILD_PROMPT_PHASE3.md` and `docs/BUILD_PROMPT_PHASE3_NEW_PLUGINS.md`, and their rules override this summary. Session state is in `docs/PROGRESS.md`: read it first and update it at the end of each session, keeping it short (history goes in `docs/progress-archive.md` and each item's design note).

## What this is

Seventeen original effects with a shared UI library, for personal use: VST3 on Windows 10/11 x64, and VST3 and AU on macOS 11 and later (`docs/mac.md`). Five came in Phase 1, three in Phase 2, Fancy Gate in Phase 2.0.1, five in Phase 3 (Limit, DS, DS-Mini, Sature, Room), two in Phase 4 (TS, Chorus) and one in Phase 5 (Harmony). No installers beyond the Mac zip's install script, no paid signing (Mac builds are ad-hoc signed), no licensing, updates or telemetry. Never copy or reference Cockos binaries or source. Bundle IDs are `com.fancyplugs.*`.

## Names: Soul on screen, Fancy inside

The suite is **Soul Plugs** (user, 27 November 2026; visible-only rename). Anything a person sees says Soul: plugin names ("Soul Comp"), the plugin bundles' file names (`Soul Comp.vst3`, `Soul Comp.component`, from 28 November 2026, user: Audacity showed the old file names), the company name, the title strip, the user preset folder (`Soul Plugs`, migrated from `Fancy Plugs`), release zip names, README, manual, website, content, mockups and new docs' prose. The install scripts remove a bundle's old `Fancy …` copy, which has the same ID. What a host matches a plugin by, and the code, stays Fancy: plugin codes (`FCmp` …), manufacturer code `Fncy`, bundle IDs `com.fancyplugs.*`, the `fancy::` namespace, `fancy-core`, `fancy/` includes, `cmake/FancyPlugin.cmake` (whose `PRODUCT_NAME` arguments still say Fancy and are turned into Soul), class, target, source file and folder names, CI artifact names, and dated history in `docs/`. Changing a code or ID breaks every saved project.

The repo is `alfrednoonoo/soul-plugs` (user, 27 November 2026), a full copy of `alfrednoonoo/fancy-plugs` with its history and releases; the site is `alfrednoonoo.github.io/soul-plugs/`. The old `fancy-plugs` repo stays only so its site can redirect old links: never push to it.

## Build order

Done: Phase 1 (Kicker, Exciter, Comp, EQ, Verb), Phase 2 (Delay, MultiComp, FIR), Phase 2.0.1 (Gate), Phase 2.1 (S, H, W, D, U, A) and, from Phase 3, the benchmark host, the preset browser, the design rules and the new plugins (Fancy Limit, Fancy DS, Fancy DS-Mini, Fancy Sature, Kicker's Sub mode, Fancy Room), the Mac build, and from Phase 4 Wave 1, Wave 2 items 1 to 10, Fancy TS and Fancy Chorus (all released as v1.7.0). Wave 2 items 11 to 46 and Kicker's Duck are released as v1.7.1, and Wave 3 as v1.7.2. Phase 5, Fancy Harmony, is released as v1.7.4. Next: to be chosen with the user. `docs/PROGRESS.md` lists the releases and the next item.

Phase 3 (`docs/BUILD_PROMPT_PHASE3.md`) is finished. Phase 4 is `docs/enhancements.md` (user, 17 November 2026), in the order and release plan written there. Phase 5 is Fancy Harmony (user). Each item gets its design note approved before any code; a new plugin also goes through Q5's design rules (`docs/DESIGN_SYSTEM.md`) and an HTML mockup first. A listen or preview switch is temporary, never a parameter (`FancyProcessor::setListening`, `ListenCheckbox`), per §0.3 of `docs/BUILD_PROMPT_PHASE3_NEW_PLUGINS.md`.

Saved projects from the current release must load and render bit-identical after every item. New parameters are appended, with defaults that keep the old sound, and `stateVersion` is bumped with a migration. Measure CPU with §0.4 of the Phase 2.1 brief: five runs in one build, the median, and the ratio to Fancy Comp at its defaults.

Write `docs/<plugin>.md` before coding each plugin: DSP algorithm, parameters (range, default, unit, skew), latency, state format, and how each §5 fix is handled.

## Working rules

- Ask before changing the parameter list or visual layout, or adding a dependency not named in the brief.
- Look at every image in `reference/` before building each plugin (index in §9). The Phase 1 images (`01__` to `10__`) show the old REAPER plugins, so they're kept outside the repo, which is public: `C:/dev/fancy-plugs-private/reference/`. Never commit them back. For Phase 2, look at the plugin's mockup in `reference/phase2/`, and for Fancy Gate at `reference/phase2_0_1/15__gate_mockup.png`.
- Commit after each milestone.
- Mockups: draw on the plugin's latest real screenshot, and measure each position from it before placing anything. When new controls don't fit, grow the window (and its minimum) or add a drawer page; never shrink, shorten or squeeze existing controls (user, 23 November 2026).

## Cloud-build workflow

There is no local compiler and there never will be one. Every build runs on GitHub's `windows-latest` runners.

- Loop: edit, commit, push, `gh run watch`; on failure read `gh run view --log-failed`, fix, push.
- Never say something builds or passes until the Actions run for that commit is green.
- Batch related changes into one push. The repo has been public since 10 November 2026, so its standard runners cost nothing, but each run still takes 20 to 45 minutes.
- A push that changes only some plugins runs a scoped check (`.github/scripts/ci-scope.sh`, user, 30 November 2026): those plugins' measurements and Mac pluginval, no Rosetta pass, no FancyBench smoke, demo clips only when the UI changed. The DSP, legacy and host tests always run in full. A release (the `project(... VERSION)` change), a manual run, a push that changes no plugin, or `[full ci]` in a commit message runs everything.
- UI: download `screens-<sha>` with `gh run download` and compare it to `reference/` before claiming a match.
- Install on the PC with `scripts\get-latest.ps1`, into `%USERPROFILE%\VST3-Dev`. Never write to `C:\Program Files`.
- The only test on the user's machine is listening in REAPER.
- Before each push, from the failures of 21 and 22 November 2026:
  - Read the whole `git diff`, not just the new code: an edit once dropped Sature's outer-band functions.
  - Check every name the change touches against its header: legacy engine constructor names, tooltips only on tooltip clients (not `PillButton`), `fancy-core` uses its own `fancy/Decibels.h`, never `juce::Decibels`.
  - Run each changed test's numbers through the item's Python model first, measuring what the test measures (after the same filters, at the same point).
  - When a new bus or parameter is added, update the tests that count buses or parameters (host harness, mono-bus, legacy-state tests).
  - Run `python tools/fix_eol.py` on script-edited text files only; it must never touch binaries (PDFs, images).
  - Before a release, check every standing decision in `docs/PROGRESS.md` against what ships (the manual's "no More views" rule was missed once).

## Build the NEW redesign exactly

Build only what is below the arrow in each image, with its exact control types: knobs where it has knobs, faders where it has faders. Take nothing from the old grey REAPER version above the arrow.

Source priority: Figma data > §2.1/§2.4 measured values > screenshots. The control map below and the §3/§5 functional changes apply even if Figma differs.

Do not copy literally: host window title bars, the "[LOOSER]" tag (show just the plugin name), "Treshold" (use Threshold), Verb Pre-delay in dB (use ms).

## Phase 2 reference mockups

There are no Figma frames for Phase 2. `reference/phase2/` holds 2× mockups drawn in the same design system: `11__delay_mockup.png`, `12__xcomp_mockup.png`, `13__fir_mockup.png`. Fancy Gate's is `reference/phase2_0_1/15__gate_mockup.png`. Divide their pixel sizes by 2. Target windows at 100 %: Delay about 760 × 410, MultiComp about 760 × 455, FIR about 760 × 430, Gate about 740 × 405. Their HTML source, with exact layout formulas, is in `design/phase2-mockup-src/` and `design/phase2_0_1-mockup-src/`: read it before building.

Phase 2.1's mockups are `reference/phase2_1/14__phase2_1_controls.png`, for the new controls, and `16__menus_mockup.png`, for menus, tooltips, typed values and dialogs, with their source in `design/phase2_1-mockup-src/`. The menus mockup is the one exception to "`fancy-core` wins": it sets the exact styling of those pop-ups, with the values in §S.2 of the brief.

The mockups set each control's layout, grouping and type, the way §2.5 does for Phase 1. Exact styling comes from `fancy-core`: where a mockup pixel disagrees with it, `fancy-core` wins. Never fork a component to match a mockup. Defaults come from P2-P4 in the brief, not the sample values drawn in the mockups.

Every knob and fader must use the shared `Knob`, `Fader` or `ThresholdMeter`, so that it has the typed values added in v1.0.1: click the value, or Ctrl-click the control, to type one. Frequencies accept `2500` and `2.5k`. Any readout drawn outside those components needs the same behaviour added.

## §2.5 control map

| Plugin | Knobs | Vertical faders | Other controls |
|---|---|---|---|
| Kicker | Freq (large), Wet, Dry | none | `⚙ EDIT` link; In/Out meters |
| Exciter | Freq, Clip Boost, Harmonics, Mix Back | none | `⚙ EDIT` link; In/Out meters |
| Comp | Ratio, Knee, Attack, Release, Pre-comp, RMS size, Lowpass, Highpass | **Threshold** (over the input meter), **Wet**, **Dry** | GR meter, Out meter; Detector input dropdown; checkboxes Weird, Classic, Auto, Link channels, Auto make-up, Preview filter, Limit output |
| EQ | Band editor: Freq, Gain, Q | **Gain** (right edge) | Draggable band handles on the graph; band tabs 1–4; band-type dropdown; power / + / × buttons; checkboxes Log-scale automated freq., Show grid, Show phase, Compact mode |
| Verb | Pre-delay, Center, Width (small), all module parameters (Lowpass, Highpass, Start pos., Length, Spacing, Error, ErrDst, Start Vol., End Vol., …) | **Wet**, **Dry** | IR waveform display with trim handles; FILE module file dropdown, `<` `>` buttons, Browse…, Mix to mono checkbox, SRC-gain dropdown; module power / × / + / drag handle; chain strip chips; NORMALIZE toggle; ⚙ SETUP |
| All | Small teal output/mix knob in the header | none | Preset dropdown, `+ New`/`+`, `Parameter`/`Prm`, I/O pill, `⏻ ON` pill |

If a control isn't in this table and isn't visible in the redesign, ask before choosing its type. New controls that aren't in the mockups go in drawers or popovers as dropdowns, toggles or small knobs; they never change the visible main layout.

## Design values

Figma is the source of truth: `design/figma-spec.json` holds every frame, control position, fill, radius and font, with renders in `design/`. All window and control geometry is in native Figma units at 100 %: Kicker 392 × 472, with each frame's 22 px host title bar removed. Read a plugin's frame before building it. Use Inter in place of SF Compact Display.

```
bg-header #1E1E1E  bg-body #303030  bg-section #262626  bg-well #141414
controls (dropdowns, buttons) #303030, radius 3
knob face #4F4F4F to #454545, 1 px black 20 % border, no unlit arc
grey-5 #424242  grey-6 #4C4C4C  text #FFFFFF  text-secondary #8D8D8D
teal #00A985  module teal #1BBC9C  red #E74D3D  purple #9A59B5  blue #3598DB  green #2DCC70
meter gradient #FFCF07 to #00FF96; red clip cap #E74D3D
knob travel: 300 degrees from 7 o'clock
```

Figma doesn't use the EQ band blue, green and red variants or the analyzer orange; those keep their §2.1 values.

## §4 real-time rules

1. No allocation, locks, file I/O, logging or `shared_ptr` refcount churn on the audio thread. Use atomics and lock-free FIFOs for UI to DSP.
2. Smooth every continuous parameter (about 20–50 ms); filters recompute per sample or every ≤16 samples with interpolation. Unit-test with a sweep render.
3. `juce::ScopedNoDenormals` in every process call; DC-safe feedback paths.
4. Report all latency with `setLatencySamples`, update it when it changes, and delay the dry path to match.
5. Work at 44.1–384 kHz and block sizes 1–8192, including variable sizes.
6. VST3 soft bypass (`kIsBypass`) with a short crossfade and a latency-compensated dry path.
7. Versioned state (`stateVersion`), with migration; ignore unknown params; never crash on corrupted data.
8. Enabling automation without changing a value must give bit-identical output (regression test).
9. Mono and stereo buses, plus stereo sidechain on Comp.
10. Factory presets, plus a user preset folder; `+ New` saves a preset.
11. Measure CPU at 48 kHz/128 samples against the §4.11 targets.
