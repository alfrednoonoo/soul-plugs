# Fancy Harmony: design note

Phase 5 (user, 22 November 2026; `docs/enhancements.md`). Bundle ID `com.fancyplugs.harmony`. Layout approved as mockup 78 (`reference/phase5/78__harmony_mockup.png`); the survey's decisions 1 to 7 (`docs/research/harmony-survey.md`) all A (user, 27 November 2026), with 4B, a fourth Bass voice, kept as a possible later item. Note approved, its decisions 1 to 4 all A (user, 27 November 2026). Modelled in `docs/research/harmony-model.py` (see "What the model found"). Ideas only from the plugins surveyed; no names, graphics or sounds.

## What it is

Three extra voices, Soprano, Alto and Tenor, sung from one lead vocal: each follows the singer's pitch at an interval taken from a key and scale, from MIDI notes, or fixed in semitones. The vowels keep their colour (formants preserved), so a voice a fifth up doesn't sound like a cartoon. Accent indigo `#6F6CF2`, a new ninth accent (`accentIndigo` in `fancy::ui::colours`), with the voices in three shades: Soprano `#6F6CF2`, Alto `#9C9AF6`, Tenor `#C6C5FA`. Window 760 × 545 with the title strip (minimum the same).

It is meant for a monophonic voice (one note at a time). On chords or a full mix the detector finds no steady pitch and the voices fall back to the unvoiced path (see Breaths), so the plugin never makes a loud wrong note.

## Engine

The audio path, per block:

```
input ─┬─ mono sum ─ detector (pitch, voiced, clarity) ─ pitch marks
       │                                          │
       ├─ delay (latency) ── [Snap lead: shifter] ── Dry ──────────────┐
       └─ delay (latency) ─┬─ shifter S ─ lag ─ level, pan ─┐          │
                           ├─ shifter A ─ lag ─ level, pan ─┼─ Tone ─ Wet ─ + ─ Output
                           └─ shifter T ─ lag ─ level, pan ─┘
```

### Pitch detector

McLeod's normalised square difference function (NSDF) on the mono sum, computed by FFT every **hop** of 2 ms (rounded to whole samples) over a window of two periods of the lowest note looked for. Lead voice range sets that note: **Low** 60 Hz, **Mid** 80 Hz (default), **High** 150 Hz; the highest is 1000 Hz in all three. Quality **Normal** runs the detector on the input decimated to between 16 and 24 kHz (a factor of 2 at 44.1 and 48 kHz, more at higher rates); **High** runs it at the full rate. Both refine the lag by parabolic interpolation.

- **Peak choice:** the first NSDF key maximum above 0.9 × the highest one (McLeod's rule), which avoids most octave errors. The lag search reaches 5 % past each end of the range (below the lowest note, above 1000 Hz), so a note sitting exactly on a limit is still found.
- **Voiced or not:** voiced when the chosen peak's clarity is above a threshold set by **Sensitivity** (0 % → 0.95, 50 % → 0.80, 100 % → 0.60, linear in between) and the window's level is above −50 dBFS. Two frames in a row must agree before the state changes (4 ms), so a single wrong frame doesn't flip it.
- **Octave guard:** a new pitch more than 9 semitones away from the last voiced one must hold for three frames (6 ms) before it's taken; a median of the last three frames smooths the rest.

**Pitch marks** are placed one period apart on the delayed input while voiced: each mark at the largest sample within ± a quarter period of the previous mark plus one period, so the marks lock to the same point in each glottal cycle. The sign is chosen once at the start of each voiced run (the larger of the first period's highest and lowest sample) and kept, so marks don't jump between a cycle's positive and negative peaks. Each mark is refined to a fraction of a sample by the parabola through the peak and its neighbours: whole-sample marks gave voices up to 11 cents of jitter.

### Shifter (pitch-synchronous overlap-add)

Each voice keeps its own synthesis position, counted in input cycles: cycle j is at analysis mark j, linear in between. Each synthesis mark moves the count on by 1 / ratio, so at ratio 1 every synthesis mark falls exactly on an analysis mark (output identical to the input), and otherwise the spacing changes smoothly from cycle to cycle. At each synthesis mark the voice takes the grain of the nearest analysis mark: two of that mark's periods long (its period is the mean of its two gaps to the neighbouring marks), centred on the mark, under a Hann window, read at fractional positions, and adds it to the output at the synthesis mark, scaled by √(g / ratio), with g the grain's time factor below, so the output's power matches the input's. Grains are read from the delayed input buffer, so nothing is allocated. Two earlier versions jittered: stepping by the detector's smoothed period (10 cents against the lead's vibrato) and by the gap at the current position (11 cents).

- **Keep formants** on: grains are copied at their own length, which keeps the spectral envelope (the formants) where it was and moves only the pitch.
- **Formant** (−12 to +12 semitones) resamples each grain by `2^(−Formant/12)` in time (cubic interpolation), moving the formants up or down by Formant. Keep formants off adds the voice's own ratio to that, so formants move with the pitch as in a plain shifter.
- **Unvoiced** sound (breaths, s, t, f) has no marks. Each voice then plays the delayed input itself, scaled by **Breaths** (0 % silent, 100 % at the voice's level; dB-linear from −60 dB). Voiced and unvoiced paths crossfade over 10 ms at every change.

### Choosing each voice's note

The detector gives the sung pitch `p` in semitones (MIDI scale, with fractions). Its centre `c` is the mean of `p` over the last 200 ms of the voiced run (over the run so far at its start), so `p − c` is the singer's vibrato and drift, which every voice keeps. A 300 ms one-pole let 5 to 6 cents of a 30-cent vibrato through to `c`; the 200 ms mean leaves under 3 cents once it has seen one vibrato cycle. In C++ it is a running sum over a 100-hop ring buffer.

- **Scale:** the sung note is the scale note nearest to `c`, changed only when `c` passes the halfway point between two scale notes by more than 20 cents (hysteresis, so vibrato never flips the note). The voice's target is that note moved by **Interval** scale steps (−14 to +14), and its pitch ratio is `2^((target − note)/12)`, constant through the note, so the voice follows the singer's vibrato and intonation exactly. A sung note outside the scale counts as its nearest scale note.
- **Fixed:** ratio `2^(Interval/12)`, Interval −24 to +24 semitones; Key and Scale are dimmed.
- **MIDI:** held notes on **MIDI channel** (Any, 1 to 16) go to the voices from the lowest: one held note goes to all three; two go to Tenor (lower), Alto and Soprano (upper); three or more go to Tenor, Alto and Soprano from the lowest of the three highest. The target is `note + 12 × Octave + (p − c)`, so the voice sings the held note with the singer's vibrato. No note held: the voices fade out over 20 ms. Key and Scale are dimmed. MIDI arrives with sample positions and applies at them.

**Glide** (0 to 500 ms, default 40 ms) smooths each voice's target in semitones with a one-pole of that time constant, so note changes slide rather than jump; 0 jumps at the next grain.

### Humanize, Lag and Vibrato

- **Lag** (drawer, 0 to 50 ms, default 15 ms) delays each voice after the shifter: Soprano 0.8 ×, Alto 1.0 ×, Tenor 1.2 × Lag, so the voices don't start exactly on the lead. It adds no latency.
- **Humanize** (0 to 100 %, default 30 %) gives each voice its own smooth random drift (a fixed seed per voice, so a render repeats): timing ± 10 ms at 100 % around its Lag, and pitch ± 12 cents at 100 %, both changing at about 0.7 Hz. 0 % is no drift at all.
- **Vibrato** (0 to 100 %, default 0) adds a sine to each voice's pitch, ± 50 cents at 100 %, at **Vib. rate** (drawer, 3 to 8 Hz, default 5.5 Hz), each voice 120° apart, fading in over 250 ms after each new note. The singer's own vibrato is always kept.

### Snap lead to scale

A fourth shifter on the lead (Dry) path, on in Scale mode only (dimmed in MIDI and Fixed): its ratio moves `c` to the nearest scale note, smoothed over 50 ms from the run's first correction (so a note is corrected from its start), keeping `p − c`. So it corrects intonation without flattening vibrato, like gentle pitch correction. It shares the detector and adds no latency. Off, the Dry path is the delayed input, bit-exact.

### Stereo, tone and levels

**Input** (drawer): **Mono sum** (default) shifts the mono sum and places each voice with constant-power **Pan**; **Stereo** shifts left and right with the same marks and uses Pan as a balance. The detector always uses the mono sum. **Low cut** (Off, 20 to 1000 Hz, default 120 Hz) and **High cut** (1 to 20 kHz, Off, default 12 kHz), 12 dB/oct, filter the voices' sum. Wet is the voices, Dry the lead; **Listen to voices** mutes the Dry path while ticked and is temporary (§0.3).

### Latency

The shifter needs one detector window of future input. Latency is that window plus one hop, fixed by Lead voice range: **Low** 2 × 16.7 + 2 = 35 ms, **Mid** 2 × 12.5 + 2 = 27 ms, **High** 2 × 6.7 + 2 = 15 ms. It's reported with `setLatencySamples`, updated when the range changes, and the Dry path is delayed to match. The drawer's caption shows these numbers.

## What the model found

`python docs/research/harmony-model.py` (numpy; about ten minutes for every test), 27 November 2026, after the changes recorded above (fractional marks, synthesis counted in cycles, the 200 ms centre, the 5 % search margin):

| Test | Result | Target |
|---|---|---|
| 1. Detector, sines and vowel, 60 to 1000 Hz, at 44.1, 48 and 96 kHz | within 0.17 cents two windows after onset | 5 cents |
| 1. 60 s vowel, random notes 100 to 500 Hz, ±50-cent vibrato | 0 octave errors; 93 % voiced | 0 |
| 1. Noise, silence | 0 voiced frames | 0 |
| 2. +7, −12 at 110 and 220 Hz | pitch within 0.01 cents; level within ±1.2 dB | 5 cents |
| 2. Formants, Keep on / off / Formant +3 | moved by the wanted factor within 1.0 % | 8 % |
| 3. Note choice; C4 ±40 cents | right notes; 0 note changes | |
| 3. Voice against the lead + 4 st, ±40-cent vibrato | 1.39 cents | 3 cents |
| 4. MIDI assignment; A4 + Octave 1 | right voices; 0.02 cents; silent 25 ms after release | −80 dB |
| 5. Latency | 35.33, 27.00, 15.33 ms (Low, Mid, High) at every rate | |
| 5. Fixed 0 against the dry | correlation 1.00000, level 0.00 dB | 0.99 |
| 6. Breaths 0 / 100 % on noise | silent / the input at Level, exact | |
| 7. Snap, steady note 30 cents flat | 0.04 cents from 100 ms | 5 cents |
| 7. Snap, ±30-cent vibrato at 4.5, 5.5, 7 Hz | 2.8, 2.5, 3.7 cents from 300 ms (15 to 18 at 100 ms) | 5 cents from 300 ms |

The 7 % unvoiced in the 60 s test is the note changes of the test signal: jumps of up to two octaves in 30 ms, where the detector's window holds two pitches. Each lasts 20 to 50 ms, and the voices pass the Breaths path for it, crossfaded, rather than a wrong note. Fixed +7 at 220 Hz with Keep formants on is the loudest case, +1.0 dB; the C++ tests allow ±1.5 dB.

## Parameters

All new; `stateVersion` 1. Each voice card's first knob is one of three parameters, shown by mode (as Chorus's Rate and Rate synced), so automation and saved values never change meaning when Mode changes. A Bass voice (4B), if ever added, appends `bassOn` to `bassPan` with the same ranges.

| ID | Name | Range | Default | Unit, skew |
|---|---|---|---|---|
| `mode` | Harmony from | Scale, MIDI, Fixed | Scale | choice |
| `key` | Key | C, C♯, D … B | C | choice |
| `scale` | Scale | Major, Natural minor, Harmonic minor, Melodic minor, Dorian, Mixolydian, Major pentatonic, Minor pentatonic | Major | choice |
| `sopOn`, `altoOn`, `tenOn` | (voice) on | off, on | on, on, on | toggle |
| `sopSteps`, `altoSteps`, `tenSteps` | Interval (Scale) | −14 to +14 | +2, −2, −5 | scale steps, integer |
| `sopSemis`, `altoSemis`, `tenSemis` | Interval (Fixed) | −24 to +24 | +4, −3, −8 | semitones, integer |
| `sopOct`, `altoOct`, `tenOct` | Octave (MIDI) | −2 to +2 | 0, 0, 0 | integer |
| `sopLevel`, `altoLevel`, `tenLevel` | Level | −inf, −60 to +6 | −6, −6, −8 | dB |
| `sopPan`, `altoPan`, `tenPan` | Pan | −100 to +100 | +40, −40, 0 | L/C/R, bipolar |
| `formant` | Formant | −12 to +12 | 0 | semitones, linear |
| `humanize` | Humanize | 0 to 100 | 30 | % |
| `glide` | Glide | 0 to 500 | 40 | ms, log above 0 |
| `vibrato` | Vibrato | 0 to 100 | 0 | % |
| `sensitivity` | Sensitivity | 0 to 100 | 50 | % |
| `breaths` | Breaths | 0 to 100 | 60 | % |
| `lowCut` | Low cut | Off, 20 to 1000 | 120 | Hz, log |
| `highCut` | High cut | 1 k to 20 k, Off | 12 k | Hz, log |
| `keepFormants` | Keep formants | off, on | on | toggle |
| `snapLead` | Snap lead to scale | off, on | off | toggle |
| `range` | Lead voice range | Low, Mid, High | Mid | choice |
| `input` | Input | Mono sum, Stereo | Mono sum | choice |
| `midiChannel` | MIDI channel | Any, 1 to 16 | Any | choice |
| `quality` | Quality | Normal, High | Normal | choice |
| `lag` | Lag | 0 to 50 | 15 | ms |
| `vibRate` | Vib. rate | 3 to 8 | 5.5 | Hz |
| `wet`, `dry` | Wet, Dry | −inf, −60 to +12 | −3, 0 | dB |
| `output` | Output | −24 to +12 | 0 | dB |
| `bypass` | Bypass | | off | VST3 soft bypass |

Interval labels: in seven-note scales, steps read as intervals ("unison", "+3rd", "−6th", "+8ve", up to "+15th"); in the pentatonic scales as notes ("+2 notes"). The default steps +2, −2, −5 are a third above, a third below and a sixth below in any seven-note scale.

## Plugin format

The plugin takes MIDI (`NEEDS_MIDI_INPUT TRUE`, decision 3A): a VST3 effect with an event input, and on the Mac an AU music effect (`aumf`), so the CI's `auval` call for it uses `aumf`, and the host harness and bus-counting tests learn a plugin with a MIDI input. In REAPER, MIDI reaches it from the same track's MIDI items or a send. Without MIDI, Scale and Fixed modes work as normal.

## Real-time rules (§4)

No allocation or locks in `process`: the delay buffer (latency + 2 detector windows + 50 ms Lag + 10 ms Humanize at 384 kHz), FFT work buffers, grains and the MIDI note list (128 notes) are sized in `prepare`. Every continuous parameter is smoothed (Level, Pan, Wet, Dry, Output over 30 ms; Formant over 50 ms; Interval changes go through Glide, or a 20 ms slide when Glide is 0). `ScopedNoDenormals`; no feedback paths. 44.1 to 384 kHz and blocks of 1 to 8192, the detector's hop independent of block size. Latency reported and the dry delayed to match; soft bypass with a latency-compensated dry path; automation without a change is bit-identical; mono and stereo buses. Mode and Key changes take effect at the next grain, without clicks.

## Display

A piano roll of the last 4 s, scrolling, with the key's notes lit (in MIDI and Fixed modes, every semitone dimly): the sung pitch in grey where voiced, each active voice's pitch in its shade, and at the top right the sung note with its cents and each voice's note now. The range follows the sung pitch (two and a half octaves, re-centred when the line leaves it). The audio thread posts one point per hop through a lock-free FIFO.

## Factory presets

Default (thirds above and below, sixth below); Thirds above (Soprano +3rd, Alto +5th, Tenor off); Close below (−3rd, −5th, −8ve); Octaves (Fixed +12, −12, Tenor off); Power fifths (Fixed +7, −5, −12); Choir pad (Humanize 70 %, Lag 30 ms, Vibrato 25 %, Wet −6); MIDI chords (MIDI mode); Deep double (Fixed 0, one voice, Formant −3, Pan −60); Bright double (Fixed 0, one voice, Formant +3, Pan +60); Pitch corrected lead (Snap on, voices off, Wet −inf). Categories Vocals, Creative.

## Decisions

1. **More than three held MIDI notes.** **A (R):** the three highest (the top of a chord is where harmony parts usually sit). **B:** the three lowest.
2. **Snap lead to scale outside Scale mode.** **A (R):** dimmed in MIDI and Fixed modes. **B:** also active there, using Key and Scale.
3. **CPU target** (§0.4, five runs, median, against Fancy Comp at its defaults). **A (R):** under 2 × at defaults (three voices, Normal), under 4 × with Quality High and Snap on. **B:** other figures.
4. **The new accent's name and place.** **A (R):** `accentIndigo`, added to `fancy::ui::colours` and to `docs/DESIGN_SYSTEM.md`'s accent table (nine accents). **B:** another name.

## Tests

Before code, `docs/research/harmony-model.py` (detector, marks, shifter, note choice) runs each test below on the same signals and measures what the test measures, as Room's model did; the C++ tests use its numbers.

1. **Detector:** sines and a synthetic vowel (a pulse train through three formant resonators, F1 700, F2 1200, F3 2600 Hz) from 80 to 1000 Hz in Mid and from 60 Hz in Low: pitch within 5 cents two windows after onset; no octave error over 60 s of the vowel with ±50-cent vibrato; white noise and silence stay unvoiced.
2. **Shift and formants:** Fixed +7 and −12 on the vowel at 110 and 220 Hz: output pitch within 5 cents of the target. The formants are measured as the factor by which the vowel's known envelope has moved: the factor whose envelope best fits the output's harmonic levels (LPC can't find the formants of a vowel whose harmonics are 220 Hz apart: it gave the input's own F2 and F3 wrong by up to 100 %). With Keep formants on the factor is 1 within 8 %; off, the pitch ratio within 8 %; Formant +3 gives 2^(3/12) within 8 %, also with a shift.
3. **Scale mode:** C major: sung C4 with +2 steps gives E4, B3 gives D4, C♯4 (out of scale) counts as C4 or D4 by nearness; C4 with ±40-cent vibrato never changes note; the voice follows the lead plus 4 semitones within 3 cents, both measured by the same detector (whose own smoothing is 3.8 cents from a true vibrato).
4. **MIDI mode:** A3, C4, E4 held give Tenor A3, Alto C4, Soprano E4; one note gives all three; four notes give the top three; release fades the voices to −80 dB within 25 ms; a note on another channel is ignored when the channel is set; Octave +1 adds 12 semitones.
5. **Latency:** for each range, `getLatencySamples` equals 35, 27 and 15 ms (to the sample) and an impulse on the Dry path comes out exactly there; with Fixed 0, Humanize 0, Lag 0 and Keep formants on, a voiced vowel's voice output correlates with the dry above 0.99.
6. **Breaths:** white noise in: Breaths 0 gives voices below −80 dBFS; Breaths 100 gives each voice the delayed input at its Level within 0.5 dB.
7. **Snap lead:** a vowel sung 30 cents flat of D4 in C major comes out within 5 cents of D4 from 100 ms without vibrato, and with ±30-cent vibrato at 4.5, 5.5 and 7 Hz within 5 cents of D4 plus its vibrato from 300 ms (the centre needs one vibrato cycle); Snap off, the Dry path is the input delayed, bit-exact.
8. **No clicks:** Interval, Mode, Key, voice on or off and Range changes at every block size from 1 to 8192: no output step larger than the signal's own largest; Range changes update the reported latency.
9. **Standard (§4):** state round trip and corrupted state; automation without change bit-identical; bypass crossfade; 44.1 to 384 kHz; mono and stereo; silence in gives silence out with no denormals; the host harness with and without MIDI.

## Build order

Approval of this note, then the Python model and its pre-push check, then one push: `accentIndigo`, `plugins/harmony/` (detector and shifter in `fancy-core`'s `fancy::dsp` if they stay plugin-neutral), MIDI input and `aumf` in CI, the display, presets, tests, the CI screenshot against mockup 78; then manual and checklist, the CPU measurement and the REAPER check.

## As built

First build, 28 November 2026 (not yet green in CI, not yet checked in REAPER). `plugins/harmony/` (plugin code `FHar`, an AU music effect taking MIDI), `tests/HarmonyTests.cpp`, accent `accentIndigo`. Where the C++ differs from the model, and why:

- **Streaming.** The model sees the whole signal; the plugin sees only the latency's worth of future. Each grain is placed as soon as its marks and input have arrived, or, at the latest, when its first output sample is due. Near the range's lowest note (a period above about 0.4 of the latency), a grain can fall due before the next mark or the far end of its input is known: it then reads only what has arrived, and takes the next mark from the last gap. The tests stay above that: 110 Hz and up at Mid.
- **A run's first period.** The pitch at a sample interpolates between two hops; at a voiced run's edge one of them is unvoiced (0), and the model interpolates towards 0, which stretches the first period's search. The plugin uses the voiced hop's pitch there.
- **Where the code lives.** The detector and shifter stay in `plugins/harmony/` (the note's build order allowed `fancy-core` if they stayed plugin-neutral; nothing else uses them yet).
- **Range, Quality and Input** fade the output out over 10 ms, reset the analysis with the new sizes (and latency), and fade back in once the new latency's output is real, so nothing cuts in mid-waveform.
- **Lag and Humanize's timing** are set on the 2 ms hop clock, so any block size renders the same (the shared offline-render test).
- **Snap lead to scale** shifts the lead's left and right with the shared marks, whatever Input says, so the lead keeps its stereo. On a mono bus, Pan is ignored.
- **MIDI mode:** a voice is active while it has a held note, voiced or not (the model left unvoiced hops active), so with no note held the breaths path is silent too.
- **The detector's FFT** (28 November 2026, for decision 3A): a real-input FFT (`fancy::dsp::RealFft`, half a complex FFT of the same size), and a size of `window + lagCount` rather than twice the window, `lagCount` being the lags the peak search reads (to tauMax + 3). The circular autocorrelation has no wrap-around at those lags, so the NSDF is the model's up to float rounding. At the defaults that is a 1024-point real FFT where it was a 2048-point complex one. Run 46187370577 (`f48cdef`): defaults 2.12 x Comp on Windows and 2.47 x on the Mac (from 2.78 x and 2.97 x); High + Snap 2.66 x and 2.76 x (from 3.95 x and 4.89 x).
- **The decimation filter and frame loops** (28 November 2026): the filter pairs its symmetric taps, sums in float with four running sums and reads the ring directly; each frame reads the window once and gates on the mean square. Run 46194673060 (`eeaaf0d`): defaults 2.03 x Comp on Windows and 1.96 x on the Mac; High + Snap 2.64 x and 2.81 x. The detector measured alone (`HarmonyDsp::runDetectorOnly`) is 0.62 x and 0.60 x at Normal (the filter 0.08 x and 0.09 x), 1.12 x and 1.26 x at High.
- **The per-sample path** (28 and 29 November 2026): each shifter keeps its next grain's placement until the run, phi, the run's marks or end, the frames, Formant or Keep formants change, instead of working it out (two exp2, divisions) every sample while it waits; the marks' search windows are worked out once their pitch is known; the voicing scan, the hop clock and the output's frame lookup divide less. All exact: the output is unchanged. Run 46204115341 (`60e5584`), decision 3A met: defaults 1.59 x Comp on Windows and 1.59 x on the Mac; High + Snap 2.15 x and 2.30 x; Low range + High + Snap 2.95 x and 3.35 x. The detector alone (Normal) is 0.63 x and 0.69 x of that. The measurement's HarmonyProcessors and HarmonyDsps are on the heap: seven on the stack overflowed the Windows test thread's 1 MB.

Tests 1 to 8 are in `tests/HarmonyTests.cpp`; test 9 runs from the shared tests (state, automation, bypass, offline render, pop-ups, presets, Listen, host harness with Lead voice range's latency change). Still to do after the first green run: the screenshot against mockup 78, the manual and REAPER checklist, the CPU measurement (decision 3A) and the REAPER check.

## Phase 6: DSP review, step 3

Approved with the plan (`docs/phase6.md`, user, 30 November 2026); each item's evidence and *As built* are in `docs/research/phase6/harmony.md`.

- **Same sound everywhere (every project):** P6-HARMONY-2's grain reads (one range check per grain sample, not two), P6-HARMONY-5 (MIDI in an empty block or past a block's end is applied, not lost), P6-HARMONY-6 (the tail is reported).
- **No DSP revision** (`HarmonyDsp::latestDspRevision` is 0): P6-HARMONY-4 was built as revision 1 and taken out after the user's blind A/B (6 December 2026, preferred the old sound), so new instances sound as v1.7.4 and the manual has nothing new-instance-only for Harmony.
- **Not yet:** P6-HARMONY-2's H1 and H4 (later), P6-HARMONY-1 and 3 (step 5), P6-HARMONY-7 to 9 (step 6).
- **State:** unchanged apart from the suite's `dspRevision` attribute. **Tests:** `tests/HarmonyP6Tests.cpp`.

## Phase 6 round 2

Design note: `docs/phase6-design/harmony.md` (approved 8 December 2026); its *As built* has the details.

- **DSP revision 1** (new instances only, `HarmonyDsp::latestDspRevision`): P6-HARMONY-S1, each voice's Humanize timing read at the start of its voiced run (the output's voicing and the voice's activity) and held through it; between runs it follows the curve.
- **Appended parameters:** `sopFormant`, `altoFormant`, `tenFormant` (−6 to +6 st, step 0.1, default 0) and `followVibrato` (0–100 %, default 100). Defaults are the old sound, to the bit; no state migration (S2 b's +1, 0, −1 defaults wait for the A/B, D2).
- **Per-voice formant (P6-HARMONY-8):** added to Formant in each voice's time factor, smoothed over 50 ms as Formant is; the Snap lead shifter has none.
- **Follow vibrato (P6-HARMONY-S3):** per hop, `−(1 − Follow) × (sung − ref)` added to every voice's offset while voiced, `ref` two one-poles at 2 Hz on the hop clock, snapped to the sung pitch at a voiced run's start and on a new note (the nearest semitone moving over 0.6 st, or the Scale chooser's note), and for 4 hops after. Follow glides over 20 ms.
- **Tests:** `tests/HarmonyTests.cpp`, "Harmony round 2".
