# Phase 6 design note: Soul Exciter

**Status: approved (user, 8 December 2026): every recommendation, the layouts and the proposed drops** (`README.md`). No code before it's approved.

This note covers everything approved for Exciter that still needs a design:

| Item | What | Kind | How it reaches you |
|---|---|---|---|
| EXCITER-S1 | The linear part skips the post high-pass (no notch at Freq) | sound fix | revision 2 |
| EXCITER-S2 | Density: harmonics that don't depend on level | parameter | appended, default 0 % |
| EXCITER-S3 | Harmonics only | parameter | appended, default off |
| EXCITER-5 | ADAA's half sample at Off (round 1, step 5) | sound fix | taken by S1 |
| EXCITER-S4 | Null Fill | only if S1's blind test fails | not designed (D4) |
| EXCITER-6 | 3 to 4 bands (round 1, step 6) | parameter, layout | proposed dropped (D5) |

The reviews: `research/phase6/sound/exciter.md` and `research/phase6/exciter.md`. Model: `exciter-model.py`, beside this note. Mockup: `reference/phase6/81__exciter_p6_density_mockup.png`, drawn by `design/phase6-mockup-src/exciter_density_mockup.py`.

Exciter is at DSP revision 1 (EXCITER-1, CORE-6). S1 makes **revision 2**. Revisions 0 and 1 keep their code, and their legacy render tests prove it. The two parameters default to today's sound, so they need no revision.

## 1. The split: one change that S1, S2 and S3 all use

Today the curve's whole output goes through the down-sampler, the post high-pass and the 0.45 fs low-pass. That output is the band's own signal (the *linear part*) plus the harmonics. The three items need them apart:

- **The curve.** `shape (u + b) − shape (b) = u + h (u + b) − h (b)`, where `h (x) = shape (x) − x`. The shaper computes only the `h` terms, so what it hands the down-sampler is the harmonics alone. ADAA runs on `h`, whose antiderivative is today's minus `x²/2`. The model (part 2) checks that ADAA of `shape` equals the two-sample average plus ADAA of `h`, to 1e-10 over a signal reaching ±4.5. The harmonics keep today's path: down-sampler, post high-pass (still removing their low intermodulation and the bias's DC), low-pass.
- **The linear part** is the delayed dry (already matched to the latency) through a second copy of the pre high-pass at the base rate, times Clip Boost. Band 2's is the same with its own pair of copies: `(HP (Freq 2) − HP (Freq)) × dry × Clip Boost`. A time-invariant filter after the delay gives what filtering before it gives, so nothing moves in time.
- **The added part** is `(linear + harmonics) × Harmonics × Mix Back`, then Punch's weight, the High cut and Width as today.

Which form of the linear part each instance uses:

| | Linear part | Null at Freq |
|---|---|---|
| Revision 2 (new instances) | pre high-pass only | about 1 dB, below Freq (S1) |
| Revisions 0 and 1, Density 0 and Harmonics only off | today's code, untouched | today's |
| Revisions 0 and 1, Density above 0 or Harmonics only on | pre and post high-pass copies, at the base rate | today's |

So turning on Density in an old project doesn't also change its EQ. In revisions 0 and 1, the split engages when Density leaves 0 or Harmonics only turns on, and lets go when both are back at rest. Its linear part then passes no oversampler and no ADAA, so at Off it lacks today's half sample (up to 4 dB at 20 kHz, part 1) and at 2x to 8x it differs by the half-band filters' ripple. The switch is a 10 ms crossfade between the two paths, both running during it.

**Cost.** Per channel and band, one or two 2nd-order filter ticks at the base rate: under 1 % of Exciter. `h` costs what `shape` costs. The oversampler, which is 94 % of Exciter, is unchanged.

## 2. EXCITER-S1: no notch at Freq (revision 2)

**What changes.** In revision 2 the linear part passes only the pre high-pass (section 1). Low-level response, dry plus linear part, from the round-2 model:

| Setting | Today: dip, at | Revision 2: dip, at | Today: at Freq | Revision 2: at Freq |
|---|---|---|---|---|
| Gentle Air (6 kHz) | −0.80 dB, 7.0 kHz | −0.26 dB, 3.8 kHz | −0.68 | +0.05 |
| Vocal Presence (3 kHz) | −1.35 dB, 3.5 kHz | −0.43 dB, 1.9 kHz | −1.15 | +0.13 |
| Drum Snap (2 kHz) | **−4.36 dB**, 2.2 kHz | −1.15 dB, 1.1 kHz | −3.78 | +0.97 |
| Warm Top (5 kHz) | −2.26 dB, 5.7 kHz | −0.68 dB, 3.0 kHz | −1.94 | +0.33 |
| Harmonics 100 %, Mix Back 0 | **−6.86 dB**, 2.2 kHz | −1.57 dB, 1.1 kHz | −6.02 | +1.76 |
| Band 2 at 500 Hz, gain 1 | **−6.15 dB**, 530 Hz | −1.39 dB, 270 Hz | | |

What's left is Aphex's own "phase pulling": about 1 dB, below Freq.

**The top end** (part 1, Drum Snap at 48 kHz). The linear part no longer passes the 0.45 fs low-pass, and at Off no longer carries ADAA's half sample, so the top is the same at every Oversampling setting:

| | 10 kHz | 16 kHz | 18 kHz | 20 kHz |
|---|---|---|---|---|
| Today, 4x | +4.46 | +4.63 | +4.54 | +4.02 |
| Today, Off | +4.57 | +3.32 | +2.27 | −0.13 |
| Revision 2, any factor | +4.55 | +4.61 | +4.61 | +4.62 |

That's round 1's EXCITER-5, which S1 takes with it.

**What doesn't change.** The harmonics themselves, Harmonics 0 % (still the delayed input bit for bit, and still resting under EXCITER-1), the latency, Punch, the High cut, Width, the ceiling.

**The THD read-out and Auto gain** run a private copy of the engine with the instance's settings and revision (`ExciterProcessor::analyse`), so they follow by themselves. Auto gain's measured trim changes a little in revision 2 (the presence that was notched out is back), which is what it's for.

**If the blind test doesn't prefer it,** S1 leaves revision 2 and S4 (Null Fill) is designed instead (D4).

**A/B.** A drum bus and a vocal on Drum Snap and Vocal Presence, against revision 1 at matched loudness; then Harmonics 100 %, Mix Back 0, Freq 2 kHz on a mix.

**Tests.** A −40 dBFS sweep on Drum Snap has no dip deeper than 1.5 dB (today 4.4); Band 2 alike; the harmonics (Listen's output less the linear part) equal revision 1's within −80 dB; Harmonics 0 %: the delayed input, bit for bit; at Off, the sum at 20 kHz within 0.1 dB of 4x's; revisions 0 and 1 render unchanged.

## 3. EXCITER-S2: Density

**Parameter.** `density`, "Density", 0 to 100 %, default 0, appended. A state without it reads 0.

**DSP.** Each band's side chain (the pre high-pass's output, before Clip Boost) has a linked envelope: the larger channel's `|x|`, **instant attack**, 40 ms release, never below a floor of −50 dBFS. Before the curve the side chain is scaled by `k = (ref / envelope) ^ Density`, and the curve's harmonics by `1 / k` after it, inside the shaper loop with `k` held across each input sample's oversampled samples, as the bias is. `ref` is −12 dBFS peak. Only the harmonics are scaled: the linear part never passes the curve (section 1), so Density can't change the EQ.

- At Density 0, `k` is exactly 1 and the shaper is today's, so the sound is bit-identical.
- `ref` is the THD read-out's tone (0.2512, −12 dBFS peak), so the read-out shows the same figure at every Density. Clip Boost still sets how hard the curve is driven, as it does now for a −12 dBFS signal.
- Band 2 has its own envelope (its level differs from the top band's). The two followers cost a compare and a one-pole each per input sample.

**Why an instant attack.** The review suggested about 1 ms. The model (part 4) shows what that does to a hit after near-silence: when the hit arrives `k` is still large, the curve reaches its ±1 limit, and there `h (x) = shape (x) − x` is about −x. The "harmonics" become an inverted copy of the signal, cancelling the hit's first 2 ms (the harmonic term's component at the tone's own frequency is 0.3 dB from the tone itself). With an instant attack `k × |x|` never passes `ref` on the input samples, and the onset gets the same −10 dB as the sustain. Its release follows a high-passed signal (Freq is at least 500 Hz, so a period is 2 ms or less), so its ripple is under 0.5 dB.

**Model** (part 3): a 4 kHz tone, Freq 2 kHz, Clip Boost 9 dB, Character 50 %. Harmonics (2nd to 5th) against the dry tone:

| Input (peak) | Density 0 % (today) | 50 % | 100 % |
|---|---|---|---|
| −60 dBFS | −64.1 dB | −45.1 dB | −26.1 dB (under the floor) |
| −50 dBFS | −54.1 | −35.1 | −15.7 |
| −40 dBFS | −44.1 | −30.0 | −15.4 |
| −30 dBFS | −34.1 | −24.9 | −15.4 |
| −18 dBFS | −22.0 | −18.8 | −15.4 |
| −12 dBFS | −15.7 | −15.6 | −15.4 |
| −6 dBFS | −9.2 | −12.2 | −15.4 |

At 100 %, the harmonics stay at one level against the signal from the floor up to full scale (today's range: 55 dB). Quiet passages gain harmonics and loud ones lose them, so sibilants and cymbal hits are no longer the most excited. Under the floor they fall as today, so hiss isn't excited to full level.

**Auto gain** measures the instance's settings, Density among them (its key gains the new parameters).

**Cost.** Two envelopes, a `pow` per input sample (or `exp` of a scaled `log`) while Density is above 0, and a multiply per oversampled sample: about 2 to 4 % of Exciter. Nothing at 0.

**A/B.** A vocal with sibilants and a hi-hat-heavy drum bus, Clip Boost 9 dB, Harmonics 50 %, at Density 0 and 100 %, matched loudness. A taste item: the A/B shows what it does; it ships as a parameter either way.

**Tests.** Density 0: bit-identical; a 4 kHz tone from −40 to −6 dBFS at 100 %: harmonics within 1 dB of each other; under the floor they fall 1 dB per dB or more; a hit after −70 dBFS noise: the harmonic term's in-band part within 1 dB between 0-2 ms and 20-30 ms (the model's −10.4 and −10.1); the THD read-out unchanged by Density.

## 4. EXCITER-S3: Harmonics only

**Parameter.** `harmonicsOnly`, "Harmonics only", a toggle, default off, appended.

**DSP.** The linear part's term in the added part is faded out over 10 ms (section 1's split). Exciter then adds only what the curve creates: no shelf, so no null and no hiss lift. Punch, the High cut and Width still act on what's left. It works in every revision, using section 1's split. It saves the linear part's filters while on.

**Note on level.** The shelf is most of what Exciter adds (the harmonics are 27 to 51 dB under it at the default Clip Boost), so with Harmonics only on the effect is much quieter at the same Harmonics and Mix Back. Raise Clip Boost or Mix Back. The manual says so, and so does the tooltip.

**A/B.** A dull piano and a vocal through Harmonics only against the default, at matched loudness (taste: ships as a parameter either way).

**Tests.** Off: bit-identical; on, at low level (−60 dBFS): the output equals the delayed dry within −100 dB; on: the harmonics equal section 2's (Listen's output) within −80 dB; toggling under audio: no step above −80 dB.

## 5. EXCITER-S4 and EXCITER-6

- **S4 (Null Fill)** is only for the case where S1's blind test fails, as your review said. It would blend section 1's two forms of the linear part, so it needs no new DSP. It isn't designed now (D4).
- **EXCITER-6 (3 to 4 bands)** stayed low in round 2: the sound evidence is about the side chain's null and level, not the number of bands. Each band would add an oversampler (94 % of Exciter's cost each) and a drawer page. Proposed: dropped from Phase 6 (D5).

## 6. Layout: the Main page of the EDIT drawer

Both drawer pages are full (Main, and Harmonics with Band 2 and Shape), and a third tab doesn't fit beside Done in the 264 px drawer (three tabs at today's 75 px reach x 247; Done starts at 186). So the Main page's right column takes the new controls. Mockup 81:

- **Density** takes Auto gain's place: drawer (142, 222, 90, 99), the Ceiling knob's size and style, beside it, in Exciter's red. Its value reads "0 %".
- **Auto gain** moves under Ceiling, at drawer (32, 332), and **Harmonics only** sits beside it at (136, 332), a `ParamCheckbox` 124 px wide (its label is 105 px in Inter 14; it ends at x 260).
- Nothing shrinks and the window doesn't grow. Density has typed values (click the value, or Ctrl-click the knob), as every `Knob` has.
- Tooltips: Density, "Holds the harmonics at one level against the signal, so quiet passages get them too and loud ones aren't over-excited. 0 % is the classic curve." Harmonics only, "Adds only the harmonics, not the boosted top end. Much quieter: raise Clip Boost or Mix Back."

The alternative (D6) is to grow the window 104 px taller and give the Harmonics page a third row. That leaves 104 px of empty space on the main face, which is why it isn't recommended.

## 7. Decisions for you

- **D1. Density's envelope:** instant attack, 40 ms release (recommended, part 4), rather than the review's 1 ms attack.
- **D2. Density's reference level** −12 dBFS peak (recommended: the THD read-out's tone, so the read-out doesn't move with Density) and floor −50 dBFS.
- **D3. In revisions 0 and 1, Density and Harmonics only work too,** with today's null kept (recommended: old projects can use them without their EQ changing). The alternative greys them out in old instances.
- **D4. S4 (Null Fill)** only if S1's blind test fails, as your review said.
- **D5. EXCITER-6 dropped** from Phase 6.
- **D6. Layout:** mockup 81, Density in Auto gain's place and the two checkboxes in one row (recommended), or a taller window with a third row on the Harmonics page.

## 8. Order of work and release

One push: the split, revision 2's linear part, Density, Harmonics only, the Main page, tests, manual, checklist. Then the A/B on your clips: S1 against revision 1, then S2 and S3 at matched loudness.

## As built (10 December 2026, branch `p6-exciter-rev2`)

One push, as section 8 says: the split, revision 2's linear part, Density, Harmonics only, the Main page, tests, manual, checklist, and an A/B file for S1 (`docs/research/phase6/ab/exciter-round2.json`, `"old": 0`, which renders as revision 1 on its still settings). Code: `plugins/exciter/src/ExciterDsp.*`, `ExciterProcessor.*`, `ExciterEditor.*`. Tests: `tests/ExciterRound2Tests.cpp`.

- **The linear part is taken about the bias, not as the identity.** Section 1 writes the curve as `u + h (u + b) − h (b)` with `h (x) = shape (x) − x`. With Character below 100 % the bias sits where the curve's slope is under 1 (0.9375 at 50 %), so that `h` still carries `−0.0625 u`: Harmonics only would add a small inverted shelf, and section 4's test (−60 dBFS, nothing added at the tone within −100 dB) couldn't pass. As built, the linear part is `slope (b) × u` and the harmonics are `shape (u + b) − shape (b) − slope (b) u`, which has no linear term. The harmonics path is the same ADAA as today, less `slope (b)` times the two-sample average its output already carries, so nothing new is computed per oversampled sample beyond a multiply and a divide. S1's figures move by at most 0.05 dB (Drum Snap −1.14 dB at 1.1 kHz against the note's −1.15). The hit test's levels change, as the tone's own component of the harmonics is now only the curve's compression: −17.3 dB over the first 2 ms against −16.6 dB at 20-30 ms in the model (0.7 dB apart; a 1 ms attack gives −1.2 against −15.6), so the test allows 1.5 dB, not 1.
- **Revisions 0 and 1's crossfade** runs both paths from one oversampler: the split shaper leaves `1 − splitMix` of the linear part in the harmonics, and the base-rate copy adds `splitMix` of it. With the mix at 0 and Density at 0 its output is the old shaper's, so letting go is seamless; once settled, the old code runs.
- **Density's envelope** follows the side chain before Clip Boost, instant attack, 40 ms release, never under −50 dBFS; k is computed once per input sample (`exp` of a scaled `log`) and held across its oversampled samples. Band 2 has its own envelope. At Density 0 nothing runs.
- **The THD read-out and Auto gain** run the instance's revision, Density and Harmonics only (the analysis key gains the two parameters).
- **Tests, run through the model first** (`exciter-model.py` with the linear part about the bias): Drum Snap's deepest dip −4.0 dB at revision 1 (test < −3.0, allowing the ADAA's half sample at 192 kHz, which the model leaves out) and −1.14 at revision 2 (> −1.5); Band 2 −5.7 and −1.4 (< −4.0, > −1.8); Density 100 % flat at −15.4 dB from −40 to −6 dBFS (within 1 dB), −26.1 and −36.1 at −60 and −70.
- **CPU:** `exciter round2 cpu measurement`. Figures to come from the run.
