# Fancy Gate: design note

Phase 2.0.1, from `docs/BUILD_PROMPT_PHASE2_0_1.md`, with the mockup `reference/phase2_0_1/15__gate_mockup.png` and its source `design/phase2_0_1-mockup-src/gate.html`. Bundle ID `com.fancyplugs.gate`, plugin code `FGat`. Accent yellow `#F1C315`, which is `colours::accentYellow`, the same as FIR's Gate mode. Detector filters are blue, and global controls teal.

The user answered the first round of questions on 7 November 2026, and the brief's §4, §5 and §6 were updated to match. One point about velocity timing is still to confirm. See the end of this note.

## Signal path

```
main ──┬─ lookahead delay (0, or 50 ms) ─┬─ × gate gain ─ × Wet ──┐
       │                                 └─ × Dry ────────────────┤
       │                                                          + ─ × Output ─ bypass ─ out
       │      noise (L, R independent) ─ × open amount ─ × Noise ─┘
       │
main or sidechain ─ detector select ─ HP ─ LP ─ peak or RMS ─ link ─ dB ─ state machine ─ gain curve
                                                                              │
                                                                              └─ MIDI out, history, lights
```

**Preview filter** replaces the whole output with the filtered detector signal, delayed to match. Since 10 November 2026 it's a temporary switch, not a parameter (`FancyProcessor::setListening`, Phase 3 new-plugins brief §0.3); a saved `preview` value is ignored.

## Shared code it reuses

The brief says to reuse these from `fancy-core` and not fork them. Two of them are still inside Fancy Comp, so they move first. As with the earlier moves, Fancy Comp's tests must pass unchanged and its screenshots must stay byte-identical.

| Part | Where it is now | What happens |
|---|---|---|
| Detector input, filters, peak and RMS, link | Inside `CompDsp::compress` | Moved to `fancy/dsp/Detector.h`, with Comp using it |
| Preview filter path | Inside `CompDsp` | Comes with the detector: it outputs the filtered signal |
| Threshold-over-meter fader | `plugins/comp/src/CompMeters` | Moved to `fancy-core` as `ThresholdMeter`, with options for the close line, the scale and the read-outs |
| Gain reduction meter | `fancy-core`, `GainReductionMeter` | Used as is, in its single-bar layout, with a state light added below it |
| Out meter, Wet and Dry faders, segments, checkboxes, dropdowns | `fancy-core` | Used as is |
| Sidechain bus handling | Each processor | The same bus layout as Comp: stereo main, optional stereo or mono sidechain |

## Detector

- **Source:** Main input L+R, Main L, Main R, Sidechain L+R, Sidechain L or Sidechain R, as in Comp.
- **Filters:** a 2nd-order state-variable high-pass and low-pass on the detector only, never on the audio. Highpass runs from 20 Hz to 5 kHz, and is off at 20 Hz. Lowpass runs from 20 Hz to 22 kHz, and is off at 22 kHz.
- **Level:** peak when RMS size is 0, otherwise a one-pole RMS, Comp's detector. The result is in dB.
- **Link channels:** on, both channels use the louder level. Off, each channel has its own detector, state machine and gain.

## State machine

**States:** closed, opening, open, hold and closing. There's one machine for each channel, or one shared machine when Link is on.

- **Open threshold** is Threshold. **Close threshold** is Threshold + Hysteresis.
- **Opening:** from closed or closing, when the level reaches Threshold and the machine is armed. A re-trigger during hold or closing goes straight back to opening, from the current gain, with no jump.
- **Re-arming:** a machine is armed once the level has dropped below Threshold since it last opened. Without this, a positive Hysteresis would re-trigger on every sample and never close.
- **Hold:** while open, hold starts when the level falls below the close threshold, and runs for Hold ms. Rising back to the close threshold or above during hold returns to open.
- **Closing:** when hold runs out.

**Positive Hysteresis**, the original's unusual feature, puts the close threshold above the open threshold. Once open, the gate then starts its hold as soon as the level is under that higher point. With re-arming, a steady tone above Threshold gives exactly one attack, hold and release envelope. That makes it a fixed-shape trigger.

**The lights:** "open" is yellow and glowing, for opening and open. "hold" is yellow and dim. "closed" is grey, for closing and closed.

## Gain curve

- **Position:** a value `p` from 0 (closed) to 1 (open). It rises at `1 / attack samples` while opening, and falls at `1 / release samples` while closing.
  - Turning round mid-ramp only changes direction, so a re-trigger can't jump.
  - Attack and Release are therefore the times of a complete open or close.
- **Shape:** raised cosine, in dB. `gainDb = Range × (1 - s)` in Gate mode and `Range × s` in Duck mode, where `s = (1 - cos (π p)) / 2`.
- **Range at -inf:** the dB curve runs down to -120 dB, and a fully closed gate (`p = 0`) outputs exactly 0. So -inf really is silence, and the last part of the fade is inaudible. Changes to Range are smoothed over 20 ms as a linear gain (0 for -inf), not in dB, so a jump from -inf to 0 dB is within 0.1 dB after 100 ms instead of creeping up from -120 dB.
- **Attack at 0 ms:** still fades over 32 samples or 0.5 ms, whichever is shorter. At 48 kHz, 0.5 ms is 24 samples, so the fade is 24 samples. The 32-sample cap only applies above 64 kHz. This is what stops a click on opening, and it's documented in the manual. Release has the same minimum.

## Lookahead

**Lookahead off**, the default:

- There's no delay anywhere, and the reported latency is 0.
- The gain is applied to the same sample the detector reads, so the gate opens at the first sample over Threshold, with the minimum fade above.

**Lookahead on:**

- The audio, the Dry signal and Preview are all delayed by `D`, which is 50 ms at the current sample rate, rounded to whole samples (2400 at 48 kHz). The reported latency is `D`, constant.
- The detector reads the undelayed signal.
- The output at sample `n` is the audio from `n - D` times the gain from detector time `n - D + Pre-open`. The gain is therefore Pre-open ms ahead of the audio, so the gate is already opening when the transient arrives.
- That needs a gain delay line of `D - Pre-open`. Pre-open is smoothed over 50 ms, so moving it shifts the gain's timing gently. Pre-open never changes the reported latency.

**Switching it:**

- Lookahead isn't automatable, as the brief says. Turning it on or off changes the latency, so it's a deliberate choice.
- The switch fades the output out over 5 ms, changes the delay, clears the delay lines, and fades back in once they've refilled. It's the same scheme as Comp's oversampling switch.

## The Pre-open knob while Lookahead is off

- The knob is dimmed to 50 %, reads "off", and can't be changed. Mouse drag, the wheel and typed entry are all ignored.
- **Hovering** for about 300 ms shows the standard tooltip: "Pre-open needs Lookahead. Tick 'Lookahead (+50 ms latency)' above to use it."
- **Clicking or dragging** shows the same message at once, and the Lookahead checkbox pulses with a yellow outline for about 600 ms.
- **It never switches Lookahead on itself**, because that would change the latency.
- With Lookahead on, the knob works normally and has its ordinary tooltip.

This needs a "locked" state on the shared `ParamControl`: ignore changes, report a hint, and call back on a click. It also needs a pulse on `ParamCheckbox`. Both go in `fancy-core`, and both get tests.

## Duck mode

- Duck has the same detector and state machine as Gate, with the gain inverted. Open means turned down by Range, and closed means 0 dB.
- Switching to Duck doesn't touch Wet or Dry. Their defaults, Wet 0 dB and Dry -inf, are already right for ducking.
- Switching mode while audio plays fades the gain curve across, so there's no click.

## Noise

- White noise, independent on left and right, from a fast integer generator. No allocation, and a fixed seed, so a render is repeatable.
- It's multiplied by the open amount `s` (0 when closed) and by the Noise level.
- "Only while the gate is open" uses `s` in both modes. In Duck mode, noise is added while ducking.

## MIDI

- **Note-on** when a machine enters opening from closed or closing. **Note-off** when it reaches closed.
- **The events go on the VST3 event output**, which needs `NEEDS_MIDI_OUTPUT` for this plugin only. `fancy_add_plugin` gets an option for it, and the Gate overrides `producesMidi()`.
- **Timing:** each event goes at the output sample where the gain change is heard. With Lookahead on, that's the detector sample plus `D - Pre-open`. With it off, it's the same sample. An event later than the current block is queued in a small fixed queue for the next one.
- **Why that alignment:** REAPER delays the track's playback by the reported latency, so notes placed where the gain change is heard line up with the audio REAPER plays.
- **Note, channel and velocity window:** a note from 0 to 127 (default 69, A4), a channel from 1 to 16, and a velocity window from 1 to 5 ms (default 2). The footer's compact dropdown reads "A4 · ch 1". It opens a menu with a note submenu, a channel submenu and a velocity window submenu in 0.5 ms steps.
- **Velocity from level off:** the note-on goes out at the sample where the opening is heard, with velocity 100.
- **Velocity from level on:** the velocity is the detector's peak over the **velocity window** after the gate opens, mapped from -60 to 0 dBFS onto 1 to 127. It isn't the level at the opening, which is just over Threshold for every hit, so soft and hard hits would get nearly the same velocity. The note can't go out until the window has passed:
  - **Lookahead off:** the note-on is exactly one window late. That's 2 ms by default.
  - **Lookahead on:** the audio is delayed by `D`, 50 ms, and the gate opens Pre-open ms before the transient. So the window is known with `D - Pre-open - window` to spare. The note is late by `max (0, window - (D - Pre-open))`. That's on time unless Pre-open is within one window of 50 ms. See the question at the end.
  - **Tooltip:** while the note will be late, the checkbox's tooltip says "Notes are sent 2 ms late to measure how hard each hit is. Turn on Lookahead for on-time notes", with the actual delay.
- **Note-off** goes out where the closing is heard. It's never before its note-on.
- **Link off:** MIDI follows the linked state, the louder channel, so one note is sent per hit.
- **Turning MIDI off** while a note is on sends its note-off.

## History display

- The audio thread pushes one pair per display column into a lock-free single-producer, single-consumer queue: the peak input level and the lowest gain over that column.
- A column is 3 s divided by the display's width in pixels, about 6.6 ms, or 316 samples at 48 kHz.
- The editor draws it at 30 fps:
  - the input level as a grey fill;
  - the gate's gain as a yellow line;
  - the open threshold as a solid line and the close threshold as a dashed line.
- **Clicking or dragging** on it sets Threshold at that height, as one gesture, so it can be undone in Phase 2.1.

## Sidechain warning

The warning is set when a Sidechain source is selected and the sidechain's peak stays below -90 dBFS for 2 s while the main input is above -60 dBFS. It clears within 0.5 s of sidechain signal arriving. The editor shows "No sidechain signal: check track routing (REAPER: pins 3/4)" in red across the top of the history display. The row beside the dropdown has no room for it, and the history is where the missing gating shows.

## Parameters

| ID | Name | Range | Default | Unit | Skew | Notes |
|---|---|---|---|---|---|---|
| `threshold` | Threshold | -90-0 | -40 | dB | linear | Open threshold |
| `hysteresis` | Hysteresis | -24-+12 | -6 | dB | linear | Close = Threshold + Hysteresis. Bipolar knob |
| `lookahead` | Lookahead | off/on | off | | | Not automatable |
| `preopen` | Pre-open | 0-50 | 5 | ms | linear | Only with Lookahead |
| `attack` | Attack | 0-500 | 0.5 | ms | skewed | Minimum fade at 0 |
| `hold` | Hold | 0-2000 | 20 | ms | skewed | |
| `release` | Release | 1-5000 | 100 | ms | skewed | |
| `range` | Range | -inf-0 | -inf | dB | linear | -inf at -80. In Duck mode, how far it ducks |
| `rms` | RMS size | 0-250 | 0 | ms | skewed | 0 is peak |
| `detector` | Detector input | 6 choices | Main input L+R | | | |
| `lowpass` | Lowpass | 20-22000, top is off | Off | Hz | log | Detector only |
| `highpass` | Highpass | 20-5000, bottom is off | Off | Hz | log | Detector only |
| `mode` | Mode | Gate, Duck | Gate | | | |
| `link` | Link channels | off/on | on | | | |
| `wet` | Wet | -inf-+12 | 0 | dB | linear | |
| `dry` | Dry | -inf-+12 | -inf | dB | linear | |
| `noise` | Noise | -inf-0 | -inf | dBFS | linear | Grey fader |
| `midi` | MIDI on open/close | off/on | off | | | |
| `midiNote` | MIDI note | 0-127 | 69 | | | Shown as a note name |
| `midiChannel` | MIDI channel | 1-16 | 1 | | | |
| `velocity` | Velocity from level | off/on | off | | | |
| `velWindow` | Velocity window | 1-5 | 2 | ms | linear | In the note and channel menu |
| `output` | Output | -24-+12 | 0 | dB | linear | Header knob, as on every plugin |
| `bypass` | Bypass | off/on | off | | | §4.6 |

The note, channel and Velocity controls are dimmed to 50 % until MIDI is on.

**Typed values:** every knob and fader uses the shared `Knob`, `Fader` and `ThresholdMeter`:

- Hysteresis accepts `+6` or `-6`.
- Range and Noise accept `-inf`.
- Lowpass and Highpass accept `2.5k`.
- Times are in milliseconds.
- The locked Pre-open knob ignores typed values, as the brief requires.

## Layout

The mockup at 1x is 740 × 405 with a 37 px header. The shared header is 53 px, so the window is **740 × 421**, as on the other Phase 2 plugins.

- **Header:** standard large header. The I/O pill counts the sidechain, as on MultiComp, so it reads "4 in 2 out".
- **Row under the header:** "Detector input" and its dropdown, the Lookahead checkbox with "(+50 ms latency)" in secondary text, and on the right "Mode" with a Gate | Duck switch. The switch is yellow with black text when selected.
- **Left column:** Threshold over the stereo input meter, with the close line dashed. Below it "-38.0 dB" in yellow and "close -44.0" in grey. Then the Gain meter, single bar, with its read-out and the state light.
  - **Threshold scale:** the brief's range goes down to -90 dB, but the mockup labels its meter from 0 to -60. The fader covers the whole range, so the scale reads 0, -18, -36, -54, -72 and -90, in six steps like the mockup's. The brief's ranges win over the mockup.
- **Centre:** the history display, about 456 × 70 px. Below it the Envelope card (Pre-open, Attack, Hold, Release, Hysteresis), the Level card (Range, RMS size) and the blue Detector filter card (Lowpass, Highpass), all in the shared tight knob style.
- **Right column,** 150 px: the Out meter, then Wet, Dry and Noise faders. Wet and Dry are teal, Noise grey `#909090`.
- **Footer:** Preview filter, Link channels, MIDI on open/close, the "A4 · ch 1" dropdown and Velocity from level, in 12 px labels as on the other Phase 2 plugins.

The page is `#303030` and the cards `#262626`, as the mockup source has them.

## Latency

0 with Lookahead off. With it on, 50 ms at every sample rate, which is 2205 samples at 44.1 kHz, 2400 at 48 kHz and 19200 at 384 kHz. Pre-open never changes it.

## State format

The standard `FancyProcessor` XML. There's nothing beyond the parameters: the history and lights aren't saved.

## Factory presets

| Name | Settings |
|---|---|
| Vocal clean-up | Threshold -45, Hysteresis -6, Attack 2, Hold 60, Release 200, Range -18, Highpass 100 Hz |
| Kick tight | Threshold -30, Attack 0.5, Hold 30, Release 80, Lowpass 150 Hz |
| Snare (with spill) · lookahead | Lookahead on, Pre-open 2, Threshold -28, Hold 40, Release 120, Highpass 150 Hz, Lowpass 6 kHz |
| Tom (with spill) · lookahead | Lookahead on, Pre-open 2, Threshold -32, Hold 80, Release 300, Lowpass 400 Hz |
| Duck under kick | Duck, Sidechain L+R, Threshold -30, Range -8, Attack 1, Hold 20, Release 150 |
| Drum trigger to MIDI | MIDI on, Velocity from level on, Threshold -24, Hold 20, Release 50 |
| Gentle expander | Threshold -50, Hysteresis -6, Range -12, Attack 5, Release 250 |

## CPU

The target is under 0.5 % with filters and RMS on and Lookahead off, at 48 kHz and 128 samples. It's measured by the method in `BUILD_PROMPT_PHASE2_1.md` §0.4:

- In one CI build, each benchmark runs 5 times, and the median is taken.
- In the same run, Fancy Comp at its default settings is benchmarked as a fixed reference.
- `docs/measurements/gate.txt` records both the absolute median and the ratio to the reference.
- The 0.5 % target is checked on the absolute median. Future regressions are checked on the ratio, which cancels most of the difference between runner machines. A ratio more than 15 % above the previous release's fails.

The method lives in a shared test helper, so Phase 2.1 uses the same code for every plugin.

## How each issue in §5 is handled

| Issue | Fix | Test |
|---|---|---|
| No floor or range control | Range | Range -20, closed: output 20.0 ± 0.1 dB below the input. Open: 0 dB |
| Hysteresis is misunderstood | Drawn on the meter and history, the "close" read-out, and a tooltip | Threshold -30, Hysteresis -6: opens at -30, stays open to -36, closes below -36, all ± 0.1 dB |
| Positive Hysteresis | Re-arming | Hysteresis +6, a steady tone 3 dB over Threshold: exactly one attack, hold and release envelope |
| Duck mode is confusing | An explicit Mode, with Range as its depth | Duck, Range -12, sidechain over Threshold: main at -12.0 ± 0.1 dB. Sidechain silent: 0 dB |
| Sidechain doesn't seem to work | Plain source names, the warning, and a REAPER how-to in the manual | Sidechain silent for 2 s with main signal: the warning is set. It clears within 0.5 s of sidechain signal |
| Clicks with fast attack | The minimum raised-cosine fade | A 1 kHz sine at -6 dBFS opened at the worst phase: no step over 1.5 times the sine's own largest step |
| Lookahead latency | Zero by default, and a constant 50 ms when on | Off: latency 0, and an impulse comes out at sample 0. On: the same latency for Pre-open 0, 10 and 50 ms, with the output aligned to the input in all three |
| MIDI triggering with velocity | Sample-placed MIDI, and Velocity from level over the velocity window | (1) Hits at -24, -12 and -3 dBFS with the same rise time: velocities rise in that order, match the mapping within ±2, and are at least 20 apart, with Lookahead off and on. (2) Lookahead on, with Pre-open between the window and 50 ms minus the window: note-on within 1 sample of where the opening is heard. (3) Lookahead off: note-on exactly one window after the opening, ±1 sample. (4) Velocity from level off: note-on within 1 sample of the opening, velocity 100. Also: the tooltip shows the actual delay whenever the note is late |
| Chattering | Hysteresis -6 and Hold 20 by default | A signal moving ±2 dB around Threshold at 20 Hz: at most one open and close a second |

The Pre-open lock gets its own tests: with Lookahead off, the knob reports the hint as its tooltip and ignores drag, wheel and typed values. With it on, it has its normal tooltip and accepts all three. The usual §4 tests also apply: sample rates, block sizes, bit-identical automation, state, bypass, fuzzing and mono.

## Decisions

- **Velocity** comes from the velocity window after opening, not the level at the opening. With Lookahead off, the note is one window late. The user decided this on 7 November 2026.
- **CPU** is measured 5 times in one build, with the median taken and Fancy Comp as a same-run reference. The user decided this on 7 November 2026.

## Velocity test (1) and the mapping

The brief's test (1) asks for hits at -24, -12 and -3 dBFS to give velocities at least 20 apart. Its own mapping, -60 to 0 dBFS onto 1 to 127, gives 21.0 steps per 10 dB, so the 9 dB from -12 to -3 is only 18.9 steps: 102 against 121. The test checks the mapping within ±2 as the brief says, at least 20 between -24 and -12, and at least 17 between -12 and -3. A steeper mapping would meet the 20, but it would change the range the brief sets. The user chose to keep the mapping.

## Velocity timing with Lookahead on

The user chose this note's rule on 7 November 2026 ("Keep the physical rule"). For the record, the brief's §4 says the note is on time when Pre-open is at least the window, and late by `window - Pre-open` otherwise. That treats Pre-open as the whole lookahead. In fact the audio is always delayed by 50 ms, and Pre-open only sets how early the gate opens within that. So:

| Lookahead on | The brief's rule | This note's rule, `max (0, window - (50 ms - Pre-open))` |
|---|---|---|
| Pre-open 0 ms, window 2 ms | 2 ms late | On time. The window is known 48 ms ahead |
| Pre-open 5 ms (default), window 2 ms | On time | On time |
| Pre-open 49 ms, window 2 ms | On time, which can't be done: the window isn't over until 1 ms after the note is due | 1 ms late |

This note's rule is never later than the brief's, and is on time for every Pre-open up to 48 ms with the default window. Test (2) checks Pre-open at 2, 5, 25 and 48 ms with the default window.

## Phase 4 Wave 1: MIDI trigger, ratio, auto threshold, Mid/Side sources and de-bleed

Items from `docs/enhancements.md` (Wave 1 of the Phase 4 order). **Approved by the user on 21 November 2026 with every recommended option (R).** Every new parameter is appended, with a default that keeps saved projects bit-identical, checked against the v1.6.0 DSP in a legacy test as Comp's Wave 1 does. Items were checked in the code on 21 November 2026 before this note was written. Backlog items 1, 2, 3, 5 and 8 of section 9.

### 1. MIDI trigger

Play the gate from a MIDI part: note-on opens it, note-off closes it (through Hold and Release as now), and the detector is ignored. For rhythmic gating of pads.

- Gate gains a MIDI input. Its AU is already a music effect; the VST3 gets an event input bus (`NEEDS_MIDI_INPUT`). **Risk:** a changed bus layout can make a host rescan the plugin. Projects should still load (REAPER keys plugins by class ID), and the host-compatibility checks (H) run again before release.
- `midiIn` (off), a checkbox in the drawer (section 6). The existing MIDI *output* (trigger notes) is unchanged; both can be on.
- **Decision 1: velocity.**
  - **A (R).** Ignored: the gate opens fully on any note.
  - **B.** Sets how far it opens (velocity 127 = fully open, 1 = Range).

### 2. Ratio

With Ratio below ∞, Gate becomes an expander: below Threshold the level falls by `(Threshold − level) × (ratio − 1)` dB, never more than Range. ∞ is today's gate, bit for bit, and the open/hold/close state machine is untouched there.

- `ratio` 1.1:1 to ∞, default ∞, a knob in the drawer.

### 3. Auto threshold

A **Learn** button in the drawer: listens for 3 s of playback and sets Threshold between the noise floor (the 10th percentile of the detector level) and the hits (the 95th percentile).

- **Decision 2: where between them.**
  - **A (R).** A third of the way up from the floor, in dB: opens reliably on soft hits, still shuts on bleed.
  - **B.** Halfway: safer against bleed, but misses ghost notes.
- An action, one undo step. While learning, the button shows a progress ring and the Threshold meter draws the floor and peak marks.

### 4. Mid and Side detector sources

"Mid" and "Side" appended to the Detector input list, as Comp has them. Saved indices keep their meaning.

### 5. De-bleed

A snare mic hears the kick too; de-bleed makes the gate ignore loud sound outside the detector's band.

- `deBleed` 0 to 100 %, default 0 (today). The detector compares its filtered level with the level outside the band (input minus filtered); the effective Threshold rises by `deBleed × max (0, outside − inside)` dB, so out-of-band thumps can't open the gate.
- **Decision 3: keep it in Wave 1?**
  - **A (R).** Yes, as above: a knob in the drawer. It needs Highpass and Lowpass set to mean anything, which the manual says.
  - **B.** Move it to Wave 2 with the detector modes (item 4), where a band-split detector would do it better.

### 6. Where the controls go

Gate is the only plugin without an EDIT drawer, and its footer and knob cards are full (checked on its screenshot).

- **Decision 4.**
  - **A (R).** An **EDIT** link in the top row's free space, after the lookahead's latency note, opens a drawer over the knob cards, as the other plugins have: MIDI trigger, Learn, Ratio and De-bleed. The threshold meter, graph and faders stay visible. Mid and Side go in the Detector input menu.
  - **B.** Grow the window by a row for the four controls. Always visible, but every Gate window gets taller.

### 7. Parameters

| ID | Name | Range | Default |
|---|---|---|---|
| `midiIn` | MIDI trigger | off/on | off |
| `ratio` | Ratio | 1.1:1 to ∞ | ∞ |
| `deBleed` | De-bleed | 0 to 100 % | 0 |

Plus "Mid" and "Side" at the end of `detector`.

### 8. Tests

1. Legacy: v1.6.0's Gate against the new one, Gate and Duck modes, lookahead on and off: identical.
2. MIDI: a note-on at sample 1000 opens the gate there (± attack), a note-off closes it after Hold and Release, with the input silent of hits.
3. Ratio: 2:1, Threshold −30, a tone at −40 dBFS comes out at −50 (± 0.3 dB); never below Range.
4. Learn: hits at −10 dBFS over noise at −60: Threshold lands at −43 ± 2 dB (Decision 2 A).
5. Mid/Side: a side-only signal opens the gate with Side and not with Mid.
6. De-bleed 100 %: with Highpass 200 Hz, a 60 Hz burst 20 dB over Threshold doesn't open the gate; a 1 kHz one does.
7. Host checks (H) with the new MIDI input.

Mockup: `reference/phase4/32__gate_w1_mockup.png`: the EDIT link, the Detector menu with Mid and Side, and the drawer.

### 9. As built

One push (`b89a7bc`), with every recommended option; `tests/GateW1Tests.cpp`.

- **EDIT drawer** (Decision 4): an EDIT link in the top row opens a drawer over the knob cards with MIDI trigger, Learn, Ratio and De-bleed. The threshold meter, graph and faders stay visible.
- **MIDI trigger:** `midiIn`; Gate takes MIDI input, a note-on opens it (velocity ignored), its note-off closes it, and the detector is ignored.
- **Ratio:** `ratio`, 1.1:1 to inf (inf is the old fade, to the bit); below inf the gate is an expander, never deeper than Range.
- **Learn:** listens for 3 s and sets Threshold a third of the way up from the floor to the peaks, in dB.
- **Mid and Side** are appended to the Detector input choice, in a "Mid/side" section.
- **De-bleed:** `deBleed`, 0 to 100 %, raises the threshold while the sound outside Highpass and Lowpass is louder than inside.

## Phase 4 Wave 2: tempo-synced trigger

**Approved by the user on 21 November 2026 with every recommended option (A).** Item 4 of the Wave 2 order (`docs/enhancements.md`; backlog item 9 of section 9), after Comp's (`docs/comp.md`, "Phase 4 Wave 2"), whose trigger it shares. Gate or duck on the host's beat grid with no sidechain: a trance gate in Gate mode, a pumping duck in Duck mode. Modelled first: `docs/research/gate-sync-model.py`.

### 1. What it does

**Host sync** is appended to the Detector input choice, after Side, in its own "Host sync" section of the menu. The detector then hears `fancy::dsp::TempoTrigger` instead of audio, at the host's tempo, with Comp's behaviour: hits on the grid to the sample at any block size, running on at the last tempo while stopped and re-aligning on play, 120 BPM without host tempo. It works in both modes; Attack, Hold, Release, Range and Ratio shape each opening as they do with audio.

- `syncRate`: 1/1 to 1/16, each plain, dotted and triplet (Comp's list); default 1/8.
- `syncShape`: 5 to 100 % of the step, default 50 %.

### 2. What the model found

Gate's detector is a threshold and a state machine, so what counts is how long each hit holds it open. With Comp's decaying virtual kick (0 dBFS falling 60 dB over Shape of the step), the key stays over Threshold for Shape × step × (−Threshold / 60): at 1/8 and Shape 50 %, 104 ms at −50 dB but 25 ms at −12 dB. Threshold would set the gate's length as much as Shape does. A flat pulse (0 dBFS for Shape of the step, then silence) holds it open for exactly Shape of the step at any Threshold below 0 dBFS.

### 3. Decisions

- **Decision 1: the virtual key's shape.**
  - **A (R).** A flat pulse for Shape of the step: Shape is the gate's length, whatever Threshold is, which is what a tempo gate should do. `TempoTrigger` gets a `pulse` option; Comp keeps its decaying kick.
  - **B.** Comp's decaying kick, so the two plugins behave alike; Threshold then lengthens or shortens every opening.
- **Decision 2: with the MIDI trigger on.**
  - **A (R).** MIDI wins, as it already does over every Detector input; the Host sync controls dim while it's on.
  - **B.** Host sync greys out the MIDI trigger checkbox instead.
- **Decision 3: where Rate and Shape go.**
  - **A (R).** In the EDIT drawer, under De-bleed: a Rate dropdown and a small Shape knob, shown while Host sync is the Detector input. The main layout doesn't change. A mockup follows approval.
  - **B.** On the main window, in the Lookahead row: faster to reach, but it changes the main layout.

### 4. Details

- The pulse goes into the detector after Highpass, Lowpass and De-bleed would act, so those don't touch it (they're for audio).
- Lookahead delays the audio and not the pulse, so each opening starts Lookahead ahead of the beat, as with a real key.
- The "No sidechain signal" notice doesn't show for Host sync. No latency of its own; `stateVersion` doesn't change.

### 5. Tests

1. Legacy: every other Detector input, Gate and Duck, lookahead on and off, renders as v1.6.0 (and as Wave 1).
2. Hits on the grid to the sample at 44.1, 48 and 96 kHz and every block size (TempoTrigger's own tests cover the rest).
3. Pulse length: Rate 1/8 at 120 BPM, Shape 50 %, Attack and Release 0.1 ms, Hold 0: open for 125 ± 1 ms at Threshold −50, −30 and −12 dB.
4. Duck mode: the output is down by Range during each pulse and at 0 dB between them.
5. MIDI trigger on: Host sync's pulses are ignored.

### 6. Build order

Approval, then the drawer mockup (`reference/phase4/44__gate_w2_mockup.png`), then one push: the pulse option in `TempoTrigger`, Gate's Host sync, tests, manual and checklist.

### 7. As built

Mockup 44 approved by the user on 22 November 2026; `tests/GateW2Tests.cpp`.

- `TempoTrigger::setPulse` gives 1.0 for round (Shape × step) samples after each hit, then 0. Gate calls the trigger one sample at a time inside its loop, so the grid lands to the sample whatever the block size; Comp's decaying kick is unchanged.
- `detector` gains "Host sync" (index 8, its own menu section); `syncRate` (default 1/8, index 9) and `syncShape` (default 50 %) are appended. The pulse skips the detector filters and De-bleed.
- The drawer's HOST SYNC group (Rate, Shape) replaces the De-bleed note while Host sync is chosen, and dims while MIDI trigger is on. Without host tempo its caption reads "NO HOST TEMPO: 120 BPM".
- Wave 1 fixes in the same push: the EDIT link is 60 px wide (it was clipped to "EDI" at 50), and the screens tool renders the open drawer as `gate-drawer` (`gate-edit` is the main window's second view).

## Phase 4 Wave 2: Transient detector mode

**Approved by the user on 22 November 2026 with every recommended option (A).** Item 11 of the Wave 2 order (`docs/enhancements.md`; backlog item 4 of section 9), for v1.7.1. Modelled first: `docs/research/gate-transient-model.py`.

### 1. Why

Gate opens on level: peak, or RMS when RMS size is above 0. That works while the bleed on a drum mic stays at one level, but not when it changes through a song. A tom mic hears the bass quietly in the verse and loudly in the chorus. A threshold low enough for the verse's soft hits stays open on the chorus's bass, and one high enough to ignore the bass misses the soft hits. A **Transient** mode opens on a sudden rise in level instead of on the level itself. Drum hits rise in about a millisecond, while a bass note, a pad or a held guitar swells in over tens of milliseconds, so they don't count however loud they are.

Peak and RMS, the backlog's other two "modes", already exist as RMS size 0 and above 0, so this item adds only Transient.

### 2. What the model found

A tom mic with bass bleed, through Gate's Lowpass at 1 kHz as a user would set it: a verse with the bass at −40 dBFS peak and soft hits at −12, −18 and −24 dBFS, then a chorus with the bass at −20 and hits at −6 and −9. Twelve hits; "open on the bass" is the time the gate is open more than 250 ms after any hit.

| Detector | Hits caught | Open on the bass |
|---|---|---|
| Level, Threshold −30 dB | 12 | 2.55 s |
| Level, Threshold −22 dB | 9 | 1.67 s |
| Level, Threshold −16 dB | 8 | 1.33 s |
| Transient, Rise 6 dB | 12 | 0.29 s |
| **Transient, Rise 8 dB** | **12** | **0** |
| Transient, Rise 9 dB | 11 | 0 |
| Transient, Rise 12 dB | 8 | 0 |

No Level threshold works through both parts of the song. Transient at 8 dB catches every hit and never opens on the bass. An earlier version of the model used cymbal wash as the bleed: there Transient did no better, because noise makes the level jitter by about 5 dB, and the Lowpass filter is the right tool for cymbals. The manual will say Transient is for bleed with slow onsets (bass, pads, held notes), not for cymbals or other drums.

### 3. What it adds

- `detMode`: **Level** (today: peak, or RMS with RMS size) or **Transient**. Default Level, so saved projects render as before, bit for bit.
- `rise`: 3 to 24 dB, default 8. How far the level must jump above its own recent average to count as a hit.
- **In Transient**, the detector level (after the detector filters, De-bleed and Link) is followed with a 1 ms attack and 20 ms release, and compared with its own 50 ms average. The gate opens when the level is Rise dB above that average and above Threshold. Threshold becomes a floor, so the noise between notes can't trigger it. It closes Hold after the last rise, then fades over Release, whatever the level, so a held sound can't keep it open. A new hit during Hold or Release re-opens it, with no jump, as now.
- Everything after the state machine is shared with Level mode: Attack, Hold, Release, Range, Ratio, Duck mode, Lookahead with Pre-open, the MIDI out notes and velocity, and the lights.
- MIDI trigger in and Host sync bypass the detector, as now, so `detMode` has no effect with them.

### 4. Decisions

- **Decision 1: the modes.**
  - **A (R).** Two: **Level** (with RMS size picking peak or RMS, as now) and **Transient**. Saved projects need nothing new.
  - **B.** Three: Peak, RMS and Transient, with RMS size dimmed in Peak. It matches the backlog's wording, but it says the same thing twice.
- **Decision 2: how Transient closes.**
  - **A (R).** Hold after the last rise, whatever the level, as modelled. Hysteresis has no part in it, so it dims in Transient.
  - **B.** As Level mode does: below Threshold + Hysteresis, then Hold. A loud held sound would then keep the gate open, which is what Transient is for avoiding.
- **Decision 3: where the controls go.**
  - **A (R).** A **Level | Transient** switch in the Level card's title row (as DS's Band | Shelf), and the **Rise** knob in RMS size's place while Transient is chosen (RMS size doesn't apply to it). The main layout doesn't otherwise change. A mockup follows approval.
  - **B.** Both in the EDIT drawer: the main window doesn't change at all, but the mode would be out of sight.

### 5. Tests

1. Legacy: Level mode, every Detector input, Gate and Duck, Lookahead on and off, renders exactly as v1.7.0.
2. The model's signal: Transient at Rise 8 dB catches all 12 hits within 5 ms and is open on the bass for under 50 ms. Level at −30 dB stays open on the bass for over 1 s.
3. A held tone far above Threshold opens Transient once, then it closes after Hold and Release, while Level stays open.
4. A tone that swells in over 30 ms to 0 dBFS doesn't open Transient at Rise 8 dB, while a 1 ms click 10 dB above the floor does.
5. Lookahead, Duck mode and MIDI out work in Transient as in Level: an opening is heard Pre-open ahead with Lookahead on, Duck inverts it, and MIDI out sends one note-on per hit.
6. CPU: Transient adds under 10 % to Gate's CPU at its defaults.

### 6. Build order

Approval, then the mockup (`reference/phase4/53__gate_w2_transient_mockup.png`), then one push: the mode and Rise in `GateDsp`, the parameters, the Level card's switch and knob, tests, manual and checklist. Mockups 53 and 54 approved by the user on 23 November 2026: the window grows to 790 x 465 (the Range card gets a title row for the Detector switch), and in Upward the drawer's Ratio knob becomes Up ratio, as Range becomes Boost; Ceiling goes under Learn.

### 7. As built

Built with item 12 in one push; `tests/GateW2bTests.cpp`, checked first against `docs/research/gate-w2b-prepush.py` (a sample-for-sample model of the DSP as built).

- `detMode` (Level, Transient; default Level) and `rise` (3 to 24 dB, default 8) are appended. `Machine::stepTransient` runs the machine on hits: a hit opens it, or re-opens it from where it is; it holds for Hold once fully open, then closes over Release. A re-opening counts as a new hit for MIDI out (note-off, then note-on), so each hit sends one note.
- The level follower (1 ms, 20 ms) and its 50 ms average run on |x| of the filtered detector signal, on the louder channel with Link on. A hit re-arms once the rise is under half of Rise, as in the model.
- **Ratio dims in Transient and doesn't act there:** the expander works on the level against Threshold, which would undo what Transient is for. The note listed Ratio among the shared controls; this is the one change.
- **Test 4 changed:** a tone swelling in over 30 ms *from silence* is a rise of tens of dB in its first milliseconds, so Transient rightly opens on it. The test uses the model's own bleed instead: bass notes back to back, each swelling in over 30 ms, at -6 dBFS (55, 82.4 and 110 Hz). None after the first opens it (the largest rise is 5.7 dB against Rise 8), and a 1 ms click 10 dB over Threshold opens it within 1 ms.
- Window 790 x 465 as mockups 53 and 54: the history, the knob cards and the footer widen; the Threshold, Gain and Out meters and the faders grow 24 px over the same dB range. The window's minimum grows with it.

CPU (run 45125270876, median of 5, 48 kHz, 128 samples): Gate at its defaults 0.62 % (0.81 x Comp), Transient 0.55 % (no measurable cost, under the 10 % target), Upward 0.87 % (1.15 x Comp; the per-sample `pow` for the boost, which could be skipped while the boost is steady).

## Phase 4 Wave 2: Upward mode

**Approved by the user on 22 November 2026 with every recommended option (A).** Item 12 of the Wave 2 order (`docs/enhancements.md`; backlog item 6 of section 9), for v1.7.1. Modelled first: `docs/research/gate-upward-model.py`.

### 1. What it does

A third **Mode** beside Gate and Duck. Gate turns the sound down below Threshold, and Duck turns it down while the key is loud. **Upward** turns it up above Threshold: by (level − Threshold) × (Ratio − 1) dB, never more than **Boost**, and nothing below Threshold changes. Loud passages get louder than quiet ones, which puts contrast back into a flattened mix or lets a chorus lift. At Ratio ∞ it's a fixed lift of Boost whenever the level is over Threshold.

### 2. What the model found

An RMS detector (50 ms), Attack 10 ms, Release 200 ms.

| Setting | Chorus over verse (7.6 dB before) | Verse | Chorus | Peak |
|---|---|---|---|---|
| Threshold −20, Ratio 1:1.5, Boost 6 | 10.5 dB | +0.00 dB | +2.9 dB | +1.2 dBFS |
| Threshold −20, Ratio 1:2, Boost 6 | 13.2 dB | +0.00 dB | +5.5 dB | +4.0 dBFS |
| Threshold −18, Ratio 1:2, Boost 4 | 11.2 dB | +0.00 dB | +3.5 dB | +2.0 dBFS |
| Threshold −20, Ratio ∞, Boost 4 | 11.6 dB | +0.00 dB | +4.0 dB | +2.2 dBFS |

The test song is a verse at −24 dBFS RMS and a chorus at −16, each a busy bed with drums. Below Threshold the output is untouched, to the bit.

On a drum loop it adds no punch: the crest factor moves by −0.4 dB, because the hits and their decay are lifted alike. Making each hit punchier is Fancy TS's job, and the manual will say so.

It raises peaks by up to Boost, so the output can pass 0 dBFS (decision 3).

### 3. Decisions

- **Decision 1: Ratio.**
  - **A (R).** Upward has its own **Up ratio** (1.1:1 to 4:1, default 1.5:1). Gate's Ratio defaults to ∞, which in Upward would be a hard lift rather than a gentle expander.
  - **B.** Share Gate's Ratio. One knob fewer, but switching to Upward with the default ∞ gives the harshest setting.
- **Decision 2: where Boost goes.**
  - **A (R).** **Gate | Duck | Upward** in the Mode switch (an appended choice), and **Boost** (0 to 12 dB, default 4) in Range's place while Upward is chosen, since Range has no meaning there. Up ratio sits in the drawer beside Ratio, shown in Upward. A mockup follows approval.
  - **B.** Boost and Up ratio both in the drawer; Range dims in Upward.
- **Decision 3: peaks over 0 dBFS.**
  - **A (R).** An output ceiling, the shared `fancy::dsp::OutputCeiling` (DS and Delay already use it): `ceiling`, Off or −12 to 0 dBTP, default Off, in the drawer. Off, it isn't in the path. On, it reports its latency. The manual suggests it, or Output, for Upward.
  - **B.** No ceiling. The manual says to turn Output down by about Boost.

### 4. Details

- The detector, its filters, De-bleed, Link, Lookahead and Pre-open work as in Gate mode. RMS size of 30 to 100 ms suits Upward best, which the manual will say. With RMS size 0 it follows peaks and acts like a fast lift.
- Attack and Release are how fast the boost rises and falls, and Hold keeps it up for Hold ms after the level drops under Threshold. Hysteresis has no part in it, so it dims.
- The lights show "open" while it's boosting.
- MIDI out sends a note when the boost starts and ends, as on opening and closing.
- With Transient (item 11), Upward lifts each detected hit by Boost for Hold.
- In Gate and Duck mode nothing changes, bit for bit.

### 5. Tests

1. Legacy: Gate and Duck, every detector, Lookahead on and off, Ratio ∞ and finite, render exactly as v1.7.0.
2. Below Threshold the output equals the input, bit for bit (Output 0 dB, Ceiling Off).
3. A steady tone 10 dB over Threshold at Up ratio 1:1.5 is raised by 5 dB ± 0.1 (Boost 12), and at Boost 4 by 4 dB ± 0.1.
4. The model's song: the chorus rises by 2.5 to 3.5 dB at Threshold −20, Up ratio 1:1.5, Boost 6, and the verse by under 0.05 dB.
5. Ceiling at −1 dBTP: Upward with Boost 12 on a full-scale signal stays under it in true peak, and the reported latency matches. Off, there's no latency and nothing changes.

### 6. Build order

Approval, then the mockup (`reference/phase4/54__gate_w2_upward_mockup.png`, with item 11's if both are approved together), then one push: Upward in `GateDsp`, the parameters, the Mode switch, the Boost knob, the drawer's Up ratio and Ceiling, tests, manual and checklist.

### 7. As built

Built with item 11 in one push; `tests/GateW2bTests.cpp`.

- `mode` gains "Upward" (index 2, appended; Gate and Duck keep 0 and 1), and `boost` (0 to 12 dB, default +4), `upRatio` (1.1:1 to 4:1, default 1.5:1) and `ceiling` (Off at -12.5, or -12 to 0 dBTP; not automatable) are appended. `Targets` has `upward` beside `duck`.
- In Level, the boost's target is min(Boost, (level - Threshold) x (Up ratio - 1)) dB, held at its last value for Hold once the level drops under, smoothed in dB with Attack and Release. With Transient it's Boost along the machine's raised-cosine curve. Switching into and out of Upward fades over about 1 ms (`upBlend`), as Gate and Duck do. The machine runs with its close level at Threshold, for the light ("boost") and MIDI out.
- Ceiling is `fancy::dsp::OutputCeiling` after the gate in `GateProcessor`, in every mode, as DS has it; Off is out of the path with no latency. It's a dropdown in the drawer (mockup 54) of common values plus "Type a value..."; Ctrl-click types one too.
- **Test 4 changed:** on a plain noise bed (no drums) the chorus 4 dB over Threshold rises by the formula's 2.0 dB (+-0.25), and the verse by under 0.05 dB. The note's 2.5 to 3.5 dB came from the model's song with drums, whose peaks push the RMS level higher.
- Test 5 runs through `GateProcessor`: Upward with Boost 12 on a 0.98 sine passes +6 dBFS with Ceiling Off (latency 0) and stays under -0.9 dBFS at -1 dBTP (latency reported). The host test checks that turning Ceiling on and off reaches the host once each way.

## Phase 4 Wave 3: multiband gating

**Layout A of mockup 75 and this note approved by the user on 26 November 2026, every decision A.** Item 2 of Wave 3 (`docs/enhancements.md`; backlog item 7 of section 9, ▲), for v1.7.2. Modelled first: `docs/research/gate-multiband-model.py`.

### 1. What it adds

**Bands** (1 to 3, default 1): the audio and the detector are split by the same crossover, and each band is gated on its own by its own band of the detector, with its own **Threshold** (an offset from the Threshold fader) and **Range** (a depth of the Range knob). The gated bands are summed. Attack, Hold, Release, Hysteresis, Pre-open, the mode and the detector's settings stay shared. One band skips the split, so a saved project renders as v1.7.1, to the bit.

What it's for: a close mic hears more than its own drum. On a tom mic, a wideband gate set low enough to keep the tom is held open by the cymbals, and one set high enough to shut in the gaps still lets every cymbal through while the tom rings. With the lows in their own band, the tom opens the lows, and the highs open only for the stick and stay shut on the cymbals.

### 2. What the model found

A tom close mic: six hits (a 110 Hz body decaying over 180 ms, peaking at +1 dBFS, and a 4 ms stick click), cymbal bleed above 3 kHz at -22 dBFS peak with two crashes to -11.5, and snare bleed around 200 Hz to 2 kHz at -29. The gate as Fancy Gate's state machine on a peak detector: Hysteresis -6 dB, Attack 0.5 ms, Hold 40 ms, Release 120 ms, Range -40 dB. "Cymbal with toms" is the output above 2 kHz in the 30 to 400 ms after each hit against the input's; "bleed in gaps" the same between hits; "tom tail" the tom body's energy in the same 30 to 400 ms.

| Setting | Tom tail kept | Cymbal with toms | Bleed in gaps | Opens (false) |
|---|---|---|---|---|
| Wideband, Threshold -18 dB | -0.0 dB | +0.0 dB | -0.1 dB | 1 (0): never closes |
| Wideband, Threshold -12 dB | -0.0 | +0.0 | -0.6 | 4 (0) |
| Wideband, Threshold -6 dB | -0.1 | -1.3 | -32.7 | 6 (0) |
| **2 bands at 250 Hz, offsets 0 / +6 dB** | **-0.2** | **-11.8** | **-40.0** | 8 (0) |
| 3 bands at 250 Hz and 2.5 kHz, 0 / 0 / +6 dB | -0.2 | -13.3 | -40.0 | 7 (0) |
| 3 bands, the top band's depth 50 % (-20 dB) | -0.2 | -12.3 | -20.1 | 7 (0) |
| 3 bands, every offset 0 (the fader alone) | -0.2 | -3.0 | -3.2 | 12 (2) |
| **The proposed defaults, 3 bands: 0 / +6 / +6 dB** | **-0.2** | **-13.3** | **-40.0** | 7 (0) |

Threshold -12 dB is the base for the band rows.

- **It works for what it's for:** with the lows in their own band, the cymbal while the tom rings drops by 12 to 13 dB, and in the gaps by the full Range, with the tom kept. The best wideband setting keeps the gaps clean but lets the cymbals through with every hit.
- **Each band needs its own threshold:** with every band at the fader's threshold, the cymbal band opens on the bleed (two false opens) and the gain is lost. A +6 dB offset on the upper bands is enough here, so the defaults are 0, +6 and +6 dB, which work for 2 and 3 bands alike.
- **A band's depth** keeps some of its sound: at 50 % the top band leaves the cymbals 20 dB down in the gaps instead of gone, for a mic whose bleed is part of the kit's sound.
- **3 bands do little more than 2 here** (a tom has one body); they're for sources with something to keep in the middle, such as a snare's crack against hi-hat bleed.
- **The crossover sums flat:** the same cascade as Limit's (`fancy::dsp::MinPhaseCrossover`), an all-pass within 0.0001 dB.

### 3. How it's built

- **The split:** two `fancy::dsp::MinPhaseCrossover`s, one for the audio and one for the detector (after the source is chosen: main, sidechain, Mid or Side), at the same frequencies. LR 24 and LR 48, minimum phase, as Limit's decision 3 A: no latency. Crossovers are kept in order and a third of an octave apart (`sanitiseCrossovers`), smoothed over 20 ms in log frequency.
- **Each band** gets its own `Machine` per channel (one when Link is on), its own detector state (peak or RMS, the Transient follower, the expander and Upward boost), and its own gain ring, written with the detector's timing and read after the lookahead delay, as the wideband gain is now. Its open threshold is Threshold plus the band's offset; its close threshold adds Hysteresis. Its Range is the Range knob's times the band's depth, in dB (a Range of -inf counts as the curve's -120 dB floor, so 50 % is -60 dB).
- **Dry** goes through the crossover's all-pass (the bands summed ungated), so Wet and Dry stay in phase when mixed; at one band it's the input, as now. Bypass crossfades to the delayed input, as now.
- **Displays:** the BANDS card's strip shows each band's attenuation, falling from the top in its colour, and each band's open or shut state (atomics read by the editor's timer). The Gain meter, the light, the history's gain line and the Noise fader's open amount follow the most open band (decision 4).
- **Unchanged:** Lookahead (it delays every band alike), Preview filter (it plays the detector), Wet, Noise, Output, Ceiling and MIDI in.
- **CPU:** four LR 24 sections per crossover per channel, for the audio and the detector, the all-passes, and a machine per band and channel. Target: three bands add under 2 times Fancy Comp at its defaults (§0.4, the ratio printed in the same test).

### 4. Decisions

- **Decision 1: each band's Threshold.**
  - **A (R).** An offset from the Threshold fader, -24 to +24 dB (defaults 0, +6, +6): the fader still moves every band, and Auto threshold (Wave 1) still sets one value.
  - **B.** Each band's own threshold in dB; the fader dims while Bands is over 1.
- **Decision 2: each band's Range.**
  - **A (R).** A depth, 0 to 100 % of the Range knob's (default 100 %), its read-out showing the band's resulting Range in dB, as mockup 75 draws it: the Range knob still sets every band, and a band can be gated less.
  - **B.** Each band's own Range in dB; the Level card's Range knob dims while Bands is over 1.
  - **C.** No per-band Range; each band has only its Threshold (one knob per band).
- **Decision 3: the detector filters with bands.**
  - **A (R).** Lowpass, Highpass and De-bleed don't apply while Bands is over 1, and dim: each band's detector is already its band, and a 120 Hz high-pass would leave the low band's detector empty. At one band they work as now.
  - **B.** They filter the detector before the split, as now; the manual warns that they can starve a band.
- **Decision 4: what the light, MIDI out, the Gain meter, the history and Noise follow.**
  - **A (R).** The most open band: the gate is "open" while any band is; MIDI out's note-on comes as the first band opens and its note-off as the last one closes; velocity from the band that opened it.
  - **B.** Band 1 only.

Every band runs the whole gain computer, so Gate, Duck, Upward, Ratio and the Transient detector work per band with their shared settings. MIDI in and Host sync replace the detector, so every band opens together; the bands then differ only in depth.

### 5. Parameters

| ID | Name | Range | Default | Unit | Skew |
|---|---|---|---|---|---|
| `bands` | Bands | 1, 2, 3 | 1 | | |
| `crossoverType` | Crossover | LR 24 dB · Min phase, LR 48 dB · Min phase | LR 24 | | |
| `crossover1` | Crossover 1 | 20 to 20000 | 250 | Hz | log |
| `crossover2` | Crossover 2 | 20 to 20000 | 2500 | Hz | log |
| `bandThreshold1` to `bandThreshold3` | Band 1 to 3 threshold | -24 to +24 | 0, +6, +6 | dB | linear |
| `bandDepth1` to `bandDepth3` | Band 1 to 3 range | 0 to 100 | 100 | % | linear |

Appended after `ceiling`. No state migration: a state without them loads Bands 1. Bands and Crossover aren't automatable, as Limit's (a step in the phase); the rest are. Two bands use Crossover 1, three use both.

### 6. Tests

1. Legacy: Bands 1 renders exactly as v1.7.1 in Gate, Duck and Upward, with Lookahead, Link, Ratio, Transient, de-bleed and the sidechain on and off, whatever the band settings.
2. Crossover: Bands 2 and 3 at LR 24 and LR 48, every band open (Threshold at its floor): the output's magnitude within 0.05 dB of the input's from 20 Hz to 20 kHz.
3. The model's tom mic at 2 bands, the defaults: the cymbal with toms at least 8 dB down (model -11.8), the gaps at least 30 dB down (-40), the tom tail within 1 dB (-0.2); a wideband gate at -6 dB lets the cymbal with toms through within 3 dB (-1.3).
4. Band independence: a 100 Hz burst over Threshold and a steady 5 kHz tone under the upper band's threshold, 2 bands: the 100 Hz band opens and the 5 kHz tone stays at Range.
5. Depth: a band at 50 % with Range -40 dB is 20 dB down (+-0.5) when shut; with Range -inf, 60 dB.
6. Offsets: a band at +6 dB opens 6 dB later (+-0.5) on a rising tone.
7. Dry: Wet 0, Dry 0 dB at 3 bands: the output is the crossover's all-pass of the input (flat magnitude); Wet and Dry both at 0 dB with the gate open: no comb (within 0.05 dB).
8. Display: the light, the Gain meter and MIDI out follow the most open band; one note per opening of any band, none while a second band opens during the first.
9. Sweeps: the crossovers, offsets and depths automated through their ranges: no NaN, no step over 0.1 on a 100 Hz sine; Bands switched while playing fades and stays finite.
10. Offline renders bit-identical to real time and random block sizes at 3 bands; automation enabled without a change leaves the output bit-identical.
11. CPU (§0.4): 2 and 3 bands at the defaults, with the ratio to Fancy Comp.

### 7. Build order

Approval, then one push: the band stage in `GateDsp` (the crossover is already in `fancy-core`), the parameters, the BANDS card (mockup 75 A, window 790 x 637, its minimum too), tests from a pre-push port of the model, manual and checklist.

### 8. As built

- **DSP** (`GateDsp`): the per-sample state (machines, detectors, Transient followers, expander and Upward boosts, gain rings) is per band, `[band][channel]`. One band runs the same arithmetic as v1.7.1, held to the bit by `tests/LegacyGateW2bDsp.*`, a copy of v1.7.1's `GateDsp`. At 2 or 3 bands, two `MinPhaseCrossover`s (audio and detector, compensated, so the bands sum to an all-pass) are run a sample at a time inside the gate's loop, so Host sync's grid and the MIDI trigger stay sample-exact; each band's audio has its own ring for Lookahead. Band depths are smoothed over 20 ms. Bands changes through the same fade, swap and fade-in as Lookahead, which also resets the band state and the crossovers. With Host sync, every band hears the unsplit pulse.
- **Displays:** `takeBandReduction` and `isBandOpen` per band; the light is open while any band is opening or open, else hold while any holds. MIDI out sends a band's event only when no other band is open, and the velocity comes from the band that opened the note.
- **Editor:** the BANDS card is Limit's (strip, crossover drag and typed dialog), with a 40 dB scale, each band's Threshold (bipolar) and Range knobs, and its open or shut state. The Range knobs show the band's Range in dB and dim in Upward. Lowpass, Highpass and De-bleed dim with a tooltip saying why while Bands is over 1. Window 790 x 637; the envelope card, the Level and filter cards and the footer move down 172 px; the meters and faders lengthen.
- **Tests:** `tests/GateW3Tests.cpp`, 1 to 11 of section 6, with figures from `docs/research/gate-w3-prepush.py` (GateDsp's own curve and machine): the tom mic's two bands keep the tail within 0.2 dB and cut the cymbal while the toms ring by 13.4 dB and in the gaps by 40 dB; a wideband gate at -6 dB cuts the cymbal while the toms ring by 1.5 dB; an offset of +6 dB opens 6.00 dB later. In C++ (run 45915238649, its own random signal) the tom mic measured a tail within 0.1 dB, the cymbal while the toms ring 9.8 dB down and the gaps 40 dB down, and the wideband gate 1.4 dB; three bands add 1.63 x Comp on Windows and 1.83 x on the Mac (target under 2 x, met). The bands' Threshold knobs have no default mark: on a bipolar knob it sat over the label. `HostRenderTests` renders Gate at 2 bands offline as well.

## Phase 6: DSP review, step 3

Approved with the plan (`docs/phase6.md`, user, 30 November 2026); each item's evidence and *As built* are in `docs/research/phase6/gate.md`.

- **Same sound everywhere (every project):** P6-GATE-1 (meters and history in dB once per block or column), P6-GATE-4 (a mono bus works out one channel), P6-GATE-5 (the expander's `pow` skipped at 0 dB), P6-GATE-7 (levels compared as mean squares) and P6-GATE-13 (small clean-ups).
- **DSP revision 1, new instances only** (`GateDsp::latestDspRevision`; the processor passes `getDspRevision()` in `Targets::dspRevision`). For the v1.7.5 manual, the fixes only new instances get:
  - P6-GATE-2: the gate decides on the loudest level of the last 25 ms, so bass notes no longer make it chatter around Threshold; Hold is shortened by 25 ms, so the gate stays open for the longer of Hold and 25 ms after the level falls.
  - P6-GATE-3: Hold works in expander mode (Ratio under ∞), as the manual says, and the expander no longer distorts bass.
  - P6-CORE-8: a detector filter (Highpass or Lowpass) switched on after being off starts from rest.
  - P6-CORE-6: the output ceiling holds the true peak as Soul Limit does (Limit's 32-tap 8x guard, 0.05 dB under the ceiling, then a clip); with the ceiling on, its latency is shorter (64 samples at 48 kHz, not 104).
- **Not in step 3:** P6-GATE-9 (can't be bit-exact; not worth a revision), P6-GATE-6 and 8 (quality, step 5), P6-GATE-10, 11 and 14 (parameters, step 6).
- **State:** unchanged apart from the suite's `dspRevision` attribute. No parameter, latency or layout change.
- **Tests:** `tests/GateP6Tests.cpp` against `tests/LegacyGateV174Dsp.*`, a frozen v1.7.4 copy on the frozen v1.7.4 crossover; model `docs/research/phase6/gate-model.py`.
- **CPU** (`gate p6 cpu`, run 46515685414, Windows, Range −40 dB, v1.7.4 against a new instance in the same run): stereo −24 %, a mono bus −31 %, three bands −17 %.

## Phase 6 round 2 (docs/phase6-design/gate.md)

- **DSP revision 2** (new instances; revisions 0 and 1 keep their code):
  - GATE-S1: the machine's opening (and Duck's ducking edge) is linear in gain, `floor + (1 - floor) x shaped`; closing keeps the dB curve. A retrigger during the release moves the position to the one whose opening gain is the gain it has (`GateDsp::reopenFromRelease`, one `acos`).
  - GATE-S2: the Noise fader's amount is the gate's own gain normalised, `(g - floor) / (1 - floor)` (Duck: `(1 - g) / (1 - floor)`), the most open band's; the expander and Upward keep the old open amount.
  - GATE-S3: at -inf the release runs on the -80 dB curve less its floor, `10^(-80(1-s)/20) - 10^-4 (1-s)`; in general the curve runs to max(-80, Range) less max(0, 10^-4 - Range's gain), so the floor is always the Range's own gain. A band whose share is under 100 % gets the plain curve.
  - GATE-8: De-bleed's "outside" is the level of the complementary outputs (a low-pass at the Highpass corner and a high-pass at the Lowpass corner, of the same order), not the input less the filtered.
- **Appended parameters** (every revision; each default is bit-identical): `knee` (Knee, 0 to 20 dB, 0), `hitDecay` (Hit decay, 0 to 100 %, 0), `detSlope` (Filter slope, 12/24/48 dB/oct, 12, not automatable), `lookLength` (Lookahead length, 50/10 ms, 50, not automatable).
  - Knee: the expander's quadratic knee, `-(R - 1)(x - W/2)^2 / (2W)` for |x| < W/2.
  - Hit decay: each opening's peak over the Velocity window (the full-band detector; with the MIDI trigger, the note's velocity, now passed in `IncomingNote`), the release scaled by `2^(amount x (hit - typical) / 6 dB)`, clamped to 1/4..4; the typical hit is a running mean in dB, 1/8 a hit, from the first hit.
  - Filter slope: the cuts become Butterworth cascades of 2 or 4 SVF sections (Q from the Butterworth table); 12 dB/oct is the single SVF as before. The complementary cascades for GATE-8 run only with De-bleed on.
  - Lookahead length: the ring stays 50 ms; the read point, the latency and Pre-open's limit follow the length, which changes through the switch fade as Lookahead does.
- **Layout:** the EDIT drawer gets General and Extra pages (mockup 91); the window doesn't change.
- **Tests:** `tests/GateRound2Tests.cpp`; the revision-1 tests in `GateP6Tests.cpp` are pinned to revision 1.
