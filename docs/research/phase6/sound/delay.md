# Soul Delay: Phase 6 sound review

Round 2 of Phase 6 (`../BRIEF.md`, "Round 2"): sound first, then performance and efficiency. Round 1 (`../delay.md`) is reused for CPU, the hot spots and the list of leaders; its items are referred to by number. Notes only: nothing here is approved or built.

The findings that matter most:

1. **Motion's Random part moves the pitch in jumps.** The random walk follows a new target 4 × Rate times a second through one one-pole. The pitch is the read's slope, so each new target changes the pitch at once: at Random 100 %, Depth 10 cents, the pitch jumps by up to 18 cents in one sample and peaks at 16 cents, past the Depth it was asked for. Two one-poles in series give the same rms pitch with no jumps (largest turn 365 cents a second, against the sine's own 50), and 0.2 % of the pitch's energy above 10 Hz instead of 6.5 % (S1). Random defaults to 30 %, so every tap with Motion on has it.
2. **Round 1's sound items keep their verdicts.** Tape glide's speed cap (P6-DELAY-5), ADAA on Tape and Saturate (P6-DELAY-7), separate flutter (P6-DELAY-8) and the BBD clock (P6-DELAY-9) are still the right fixes; the sound view raises P6-DELAY-8, because once S1 smooths the walk, fast flutter has to come from its own component.
3. **Taps on the beat grid stack their repeats.** Four taps at 1/8 to 1/2 with feedback land 10 of their 15 arrival times on the same sample in the first 4 s, up to four at once. EchoBoy's Prime Numbers nudges repeats apart for this reason [1]. A taste item (S2).

The model is `delay-sound-model.py`, beside this file.

## 1. What shapes the sound

In signal order, per tap. `plugins/delay/src/DelayDsp.cpp` unless named.

| Block | What it does to the sound | Code |
|---|---|---|
| Read | whole samples while still; 4-point Hermite while Motion or tape glide moves it | `:103-110`, `:592-606` |
| Time change | two heads crossfaded linearly over 30 ms, or one head gliding (150 ms one-pole) | `:1046-1110` |
| Motion | a sine (or rounded triangle) at Rate, sized so its peak pitch is Depth, mixed with a random walk by Random | `:960-1043` |
| Pitch | the shared two-head shifter with a WSOLA-style match | `:1121`, `fancy-core/include/fancy/dsp/PitchShifter.h` |
| Filters | Lowpass and Highpass, 12 dB/oct, in the loop by default | round 1 §1 |
| Character | Tape: `u/√(1+u²)` at drive 1 + 2 × Amount, +2 dB × Amount at 90 Hz, a one-pole 14 → 5 kHz; BBD: a mild curve, two low-passes at the clock's cutoff, noise riding the level | `:613-680` |
| Shaping | the safety curve above 0.9, Saturate's `tanh` | `:26-41`, `:1165-1174` |
| Diffusion | four all-passes, 7.3-23.7 ms, g up to 0.65, in the loop | `:682-697`, `:1181` |
| Reverse | one backwards head, 5 ms fades | round 1 §1 |
| Ducking | input peak, threshold, Amount over 6 dB | `:1360-1380` |

## 2. Best-sounding methods

Numbers from the model (48 kHz).

**Motion's Random** (Rate 0.8 Hz, Depth 10 cents, Random 100 %): ours, one one-pole: rms 4.0 cents, peak 16.2, the pitch jumps by up to 18 cents in a sample, 6.5 % of the pitch's energy above 10 Hz. Two one-poles in series at twice the corner, scaled to the same rms: peak 12.1, largest turn 365 cents/s, 0.2 % above 10 Hz. The sine alone turns at most 50 cents/s. At Random 30 % (the default) ours has rms 1.2 cents and jumps of about 5 cents.

**The modulated read in the loop.** Hermite loses, averaged over the fraction, per repeat: 10 kHz −0.27 dB, 15 kHz −1.16 dB at 48 kHz (−1.6 and −7.0 dB by the sixth repeat); at 96 kHz −0.02 and −0.09 dB. A 6-point Lagrange read only brings 10 kHz to −0.10 dB and 15 kHz to −0.83 dB a repeat at 48 kHz.

**Tape's curve**, one pass, THD at −18 / −12 / −6 dBFS: Amount 25 % 0.44 / 1.65 / 5.4 %; 50 % (the default) 0.77 / 2.8 / 8.3 %; 100 % 1.65 / 5.5 / 13.6 %. Each repeat passes again.

CPU against Soul Delay's own (round 1, after P6-DELAY-3: 1 plain tap 0.155 % on Windows) or Soul Comp at its defaults.

| Block | Ours | Method judged best for sound | Why (who says so) | CPU against ours | Verdict | Source |
|---|---|---|---|---|---|---|
| Static read | whole samples | same | no colouring at any repeat | | best | round 1 |
| Modulated read | Hermite | Hermite; Colour Copy is praised for "the smoothest possible pitch effects" [2] | the loss builds up over repeats only with Motion on and only at 48 kHz and below; a 6-point read halves it at 10 kHz but costs 1.5x the reads | | fine | [2], model |
| Motion's random part | a step target through one one-pole: the pitch jumps 4 × Rate times a second, and can pass Depth | band-limited random drift whose pitch changes smoothly: two poles in series, or filtered noise | tape's speed changes are continuous: a motor and a capstan can't change speed in a sample; Valhalla models them as wow and flutter with rates tied to the delay [4]; the jumps are the model's finding | one more one-pole per tap per sample with Motion on: under +0.005x Comp a tap | **should change** (S1) | [4], model |
| Wow and flutter | one rate plus the walk | separate wow (0.5-3 Hz) and flutter (5-15 Hz) | as round 1 | | round 1's P6-DELAY-8, raised (below) | [3], [4] |
| Tape character | fixed curve, bump, loss; 2.8 % THD at −12 dBFS per pass at Amount 50 % | the same family; the record and playback emphasis Sature's review proposes makes the loss depend on level | `sature.md` S1 | | fine; taste with `sature.md` S1 | `sature.md` |
| BBD character | curve, clock-tied filter (1.6x too bright, round 1), noise riding the level | Colour Copy: "warm ... BBD without the low quality aspects" [5] | | | fine (round 1's P6-DELAY-9 unchanged) | [5] |
| Time change | linear crossfade of two heads | equal-power for unrelated material; linear sums correlated material flat | a 30 ms fade dips at most 3 dB for 15 ms on unrelated content | | fine | |
| Taps on a grid | exact multiples, so repeats coincide | repeats nudged apart: EchoBoy's Prime Numbers "keeps the repeating echoes from building up resonance" [1] | | none | taste (S2) | [1], model |
| Diffusion | four fixed all-passes in the loop | the same, sized to the delay (round 1: Valhalla's DIFF Size) | | | fine | round 1 |
| Pitch taps | two heads with a match | same; with Diffusion before a pitched loop the input is diffuse, where the match can't align the heads and `verb.md` S3's dip applies | `verb.md` S3 | | fine; use `verb.md` S3's four-head mode only if an A/B with Diffusion and Pitch shows the dip | `verb.md` |
| Reverse, ducking, saturation | as round 1 | same | | | fine (P6-DELAY-7 for ADAA) | round 1 |

## 3. The leaders' sound

Round 1's leaders (`../delay.md` §4), plus one praised for its sound. "Ours" judges sound.

| Plugin | What people hear | How it's made | Ours |
|---|---|---|---|
| Soundtoys EchoBoy | styles with their own saturation, wobble and diffusion; Prime Numbers to keep repeats from resonating [1] | manual [1] | **equal** on taps and diffusion; **worse** on wobble until S1; Prime Numbers **missing** (S2) |
| FabFilter Timeless 3 | clean, flexible | round 1 | equal |
| Valhalla Delay | Tape mode's separate wow and flutter, rates tied to the delay time [4] | documented [4] | **worse** on modulation until S1 and P6-DELAY-8 |
| UAD Galaxy Tape Echo | tape speed glides, multi-head | round 1 | **worse** on glides (P6-DELAY-5) |
| Ableton Echo, Logic Tape Delay, Valhalla Freq Echo, Supermassive, H-Delay | stock and free | round 1 | equal for their use |
| **u-he Colour Copy** (sound) | "a very unique warm sound ... kind of an 'ultimate quality' BBD sound" [5]; "the smoothest analog delay" with "the smoothest possible pitch effects" [2] | a BBD-style model grown from the Repro synth's delay, with colour morphing and saturation [2], [6] | **worse** on BBD smoothness: our BBD mode is stylised (round 1), and its Motion has S1's jumps |

## 4. Sound mistakes

Only those round 1 didn't list.

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| A random LFO made of steps through one pole | the pitch jumps at every step, 4 × Rate times a second, and its peak passes the Depth asked for (16 cents at Depth 10) | **MISTAKE** `DelayDsp.cpp:990-996` | model, [4] |

## 5. Proposed items

All are new-instance changes through Delay's next DSP revision (P6-CORE-1), unless they add a parameter. Each goes through section 5 of `docs/phase6.md`.

**P6-DELAY-S1. A smooth random drift.** Better for everyone. Priority: high. Effort: S (a second one-pole after the walk, both at twice today's corner, scaled so Random 100 % and the sine reach the same rms pitch; the peak held to Depth; modelled first). CPU: one more one-pole per tap per sample with Motion on, under +0.005x Comp a tap. No parameter. A/B: a sustained synth pad and a vocal through the Tape Echo preset (Depth 12 cents, Rate 0.6 Hz, Random 30 %) and again at Random 100 %. Tests: no sample-to-sample pitch step over 1 cent at Random 100 %, Depth 10; the peak pitch within 10 % of Depth; Random 0 bit-identical; revision 0 bit-identical.

**P6-DELAY-S2. Nudge repeats off the grid.** Taste. Priority: low. Effort: S (each tap's loop length moved by a few samples to the nearest prime count, never more than 1 ms, so the tap time still reads as on the grid). CPU: none. Needs a parameter (a global toggle, like EchoBoy's switch; approval). A/B: a snare through four taps at 1/8, 1/4, 3/8, 1/2 with Feedback 50 %, and a short 30 ms tap with Feedback 80 %. Tests: no two taps' repeats on the same sample in the first 4 s; off bit-identical.

**Changes to round 1's items from the sound view.**
- P6-DELAY-8 (separate flutter): raised from low to medium. With S1 the walk no longer adds the stepped fast motion it now gives, so the fast part of tape motion needs its own band-limited flutter (5-15 Hz, round 1's figure from [3]) [4]. Still a parameter, so still step 6.
- P6-DELAY-7 (ADAA): unchanged, with a reason: at Amount 50 % Tape's curve gives 2.8 % THD at −12 dBFS on every pass, so its aliases recirculate on each repeat.
- P6-DELAY-5 (tape glide cap) and P6-DELAY-9 (BBD clock): unchanged.

## 7. The user's review (8 December 2026)

Approved: S1 (smooth random drift), with P6-DELAY-8 (separate flutter, a parameter) raised to medium, and S2 (a global "nudge off the grid" toggle, off by default). Each gets its design note first; the sound changes go through section 5's A/B and ABX.

## 6. Sources

1. Soundtoys, EchoBoy manual (Prime Numbers: "delay repeats are slightly altered in time ... to minimize resonance effects"): https://www.soundtoys.com/wp-content/uploads/EchoBoy-Manual.pdf
2. u-he, "Colour Copy: the smoothest analog delay" (2018): https://u-he.com/news/2018/08/colourcopy/
3. J. Chowdhury, "Real-time Physical Modelling for Analog Tape Machines", DAFx 2019 (round 1's source for flutter at 5-15 Hz): https://www.dafx.de/paper-archive/2019/DAFx2019_paper_3.pdf
4. Valhalla DSP, "ValhallaDelay: the controls" (wow and flutter, rates a factor of the delay time; Diffusion Size): https://valhalladsp.com/2019/04/16/valhalladelay-the-controls/
5. KVR forum, "Looking for opinion re: U-He Colour Copy": https://www.kvraudio.com/forum/viewtopic.php?t=513290
6. u-he, Colour Copy user guide (grown out of the Repro synths' Lyrebird delay): https://uhe-dl.b-cdn.net/manuals/plugins/colourcopy/ColourCopy-user-guide.pdf
