# Phase 6 design note: Soul Verb

**Status: approved (user, 8 December 2026): every recommendation, the layouts and the proposed drops** (`README.md`). No code before it's approved.

This note covers everything approved for Verb that still needs a design:

| Item | What | Kind | How it reaches you |
|---|---|---|---|
| VERB-S1 | Air: high frequencies die away as air absorbs them | setting | stored with each module; new modules at 100 % (Plate 0 %) |
| VERB-S2 | Freeze with frames four times longer | sound fix | revision 2 |
| VERB-S3 | Shimmer: a crossfade that keeps the power flat | sound fix | revision 2 (Room's in its own note) |
| VERB-S4 | Softer early reflections | sound fix | revision 2, generator modules |
| VERB-11 | Source position (round 1, step 6) | parameter, layout | proposed dropped (D7) |

The reviews: `research/phase6/sound/verb.md` and `research/phase6/verb.md`. Model: `verb-model.py`, beside this note; it reuses round 2's generator replica. Mockups: `reference/phase6/82__verb_p6_air_generator_mockup.png` and `83__verb_p6_air_library_mockup.png`, drawn by `design/phase6-mockup-src/verb_air_mockup.py`.

Verb is at DSP revision 0. Step 4 (`core.md`) makes revision 1 (VERB-1, VERB-5). S2, S3 and S4 make **revision 2**; if this note's push lands first, they share one revision with step 4's. S1 needs no revision (section 1).

**One change from the review.** The model shows that S3 as reviewed (four heads a quarter grain apart) combs tonal tails: a 440 Hz tone through it comes out 15 dB down and 1 kHz 3 dB up. Section 3 keeps two heads and changes the crossfade instead, which fixes the dip without the comb.

## 1. VERB-S1: Air

### What it does

An "Air" setting on the Reverb Generator, 0 to 100 %. At 100 %, every frequency decays faster by what air absorbs: `343 × α (f)` dB per second, α from ISO 9613-1 at 20 °C and 50 % RH. That's 10 dB/s at 4 kHz, 36 at 8 kHz and 125 at 16 kHz, on top of Decay, High RT and Damping. At 0 % the tail is today's, to the bit.

### How

A pass over the generator's finished output, before the next module in the chain: an STFT of 1024 points at 48 kHz (scaled with the rate as Freeze's is), hop 256, Hann windows, normalised overlap-add. Each bin of the frame centred at time t is multiplied by `10 ^ (−Air × 343 × α (f) × t / 20)`. The early reflections pass it too, so each loses highs by its own time of flight, which is the physics. It runs where the IR is built, off the audio thread: a 20 s IR at 48 kHz is about 3,750 frames of 1024 points, tens of milliseconds. **No playing CPU.** Equal loudness's trim is measured on the finished IR, so it follows.

### Model (part 1): octave-band T30 against 1 kHz

Brick-wall octave bands. Round 2's Butterworth bands let the slower 8 kHz octave leak into the 16 kHz octave's late decay, which reads long once the top decays fast. Only 2 to 16 kHz are shown: at 1 kHz and below air takes under 2 dB/s, and the lower octaves' T30 isn't reliable with brick-wall bands on short IRs.

| IR | | 2k | 4k | 8k | 16k | 1 kHz T30 | Level |
|---|---|---|---|---|---|---|---|
| Concert Hall | Air 0 % (today) | 1.01 | 0.95 | 0.65 | 0.61 | 2.19 s | |
| | Air 50 % | 0.98 | 0.85 | 0.49 | 0.31 | 2.13 s | −0.33 dB |
| | **Air 100 %** | 0.95 | 0.79 | 0.41 | 0.22 | 2.07 s | −0.51 dB |
| | a real hall of that RT and volume (round 2) | 0.94 | 0.76 | 0.44 | 0.18 | | |
| Cathedral | today | 0.98 | 0.94 | 0.57 | 0.51 | 4.23 s | |
| | Air 100 % | 0.88 | 0.68 | 0.31 | 0.15 | 3.81 s | −0.67 dB |
| | real | 0.89 | 0.62 | 0.29 | 0.10 | | |
| Bright Hall | today | 0.97 | 0.97 | 0.97 | 0.94 | 1.94 s | |
| | Air 100 % | 0.92 | 0.79 | 0.55 | 0.27 | 1.84 s | −0.99 dB |
| | real | 0.95 | 0.78 | 0.47 | 0.20 | | |
| Small Room | today | 0.90 | 0.81 | 0.61 | 0.57 | 0.56 s | |
| | Air 100 % | 0.89 | 0.77 | 0.53 | 0.39 | 0.56 s | −0.24 dB |
| | real | 0.98 | 0.93 | 0.75 | 0.46 | | |

At 100 % each hall lands within 0.08 of its physical figure from 2 to 16 kHz (today: up to 0.77 away). "Real" assumes walls with flat absorption, so real halls fall faster still. Bright Hall stays the brightest. The long IRs lose about 5 % of their 1 kHz T30, which is air too. The level (pink weighted, as Equal loudness reads it) falls 0.2 to 1.0 dB, all of it in the top octaves.

### Where it's stored: no DSP revision needed

The setting is stored with each module, as every other module setting is, so it reaches new modules without a revision:

- **Reverb Generator.** `air`, appended to the module's settings, 0 to 100 %. A module saved without it (every project and preset to date) reads **0**: today's tail. A new module is made with **100**, and its knob's reset value is 100. `maxSettings` goes from 12 to 13.
- **Plate.** Choosing Early = Plate sets Air to 0, and leaving Plate sets it back to 100 (D2). A plate has no air path. The user can still set any value.
- **Library IRs.** The library is rendered at build time and packed as audio, so a library IR can't take Air inside its recipe without packing a second library. So Air is applied after loading, as the same pass on the library IR's audio. Each recipe in `recipes.json` gets an `air` value: 100 for Rooms, Halls and Chambers, and for Gated Room, Nonlinear, Slap Room and Endless Cloud; 0 for Plates, Metal Ping (a plate) and Reverse Swell (reversed, so time runs backwards in it) (D3). Choosing a library IR writes the recipe's value onto the File module (`air`, 0 or 100); a File module saved without it reads 0. After the pass, a library IR is scaled back to the library's reference loudness, so the library stays level-matched. Air isn't offered for a user's own files: a recorded IR already holds its room's air.
- The factory presets pick library IRs, so they take the recipes' values.

So old projects, old presets and old library choices sound as they did. A new instance, a new generator and a newly chosen library IR get Air.

### Layout (mockups 82 and 83)

- **Generator (82).** The Reverb Generator card grows by one 66 px column, from 356 to 422 px. Air takes row 1's new sixth place, beside Spread, as the same small knob. The cards after it move along the rack, which already scrolls. Row 2's sixth place stays empty. Tooltip: "High frequencies die away faster, as air absorbs them in a real space. 100 % is real air; 0 % is the brighter tail of older Verb versions. A plate has none."
- **Library IR (83).** A File module playing a library IR shows an "Air" checkbox beside Mix to mono, at card (152, 225). It's hidden for a user's own file. Tooltip: "Lets the highs die away as air absorbs them. Off is the IR as older Verb versions played it."

### Tests

A generator with no `air` property builds today's IR bit for bit; a library IR with no `air` loads today's audio bit for bit; Air 100 %, Concert Hall: T30 ratios at 4, 8 and 16 kHz within 10 % of the model's; at 1 kHz within 6 %; the pass alone on a 1 s impulse at Air 0 is skipped (bit-exact); a library IR with Air on has the library's reference loudness within 0.1 dB; the host harness's module-settings count updated (12 to 13).

## 2. VERB-S2: Freeze with longer frames (revision 2)

**What changes.** In revision 2, `SpectralFreeze` uses 16384-point frames at 48 kHz (341 ms, scaled with the rate as now), hop 4096, eight frames: the capture reads the last 1.2 s of the wet. Round 2's model: on a held 440 Hz tone, the envelope's fluctuation in 20-300 Hz (roughness) falls from 18.2 % to 1.3 %. Revisions 0 and 1 keep 4096.

**The capture, spread over callbacks.** Eight transforms of 16384 points in one callback would be four times today's spike. With VERB-5 (step 4: both channels in one complex transform per frame), revision 2 analyses one frame per 256 samples of each callback (at least one), reading at positions fixed at the moment Freeze was pressed. At a 128-sample block that's eight callbacks, 21 ms; at 1024, two callbacks, 43 ms; at 8192, one. The frozen sound starts, with today's fade, when the eighth frame is in. Until then the live wet plays on. The history ring grows to 2^17 samples per channel (1 MB in all), so a frame's samples can't be overwritten while it waits.

**Cost.** Resynthesis: one complex inverse transform of 16384 points per 4096 samples instead of 4096 per 1024: about +17 % of Freeze (round 2's estimate, +0.06x Comp on Windows). The capture: at most two transforms of 16384 per 512 samples.

**A/B.** A held piano chord and a pad, frozen in Concert Hall, revision 1 against 2.

**Tests.** On a held 440 Hz tone, fluctuation in 20-300 Hz under 3 %; Freeze's 60 s level test within its limit; Freeze pressed under 64-, 128-, 1024- and 8192-sample blocks: the frozen spectrum within 0.5 dB of a one-callback capture's; no allocation in capture or resynthesis (the counting `operator new`); revisions 0 and 1 unchanged.

## 3. VERB-S3: a shimmer crossfade that keeps the power flat (revision 2)

**The review's plan, and why not.** Two raised-cosine heads sum to 1 in amplitude. On a diffuse tail the heads are uncorrelated, so the power dips 3 dB at each crossing, 50 times a second at an octave up. Four heads a quarter grain apart would keep the power flat on noise. The model (part 3) shows what they do to a tonal tail: heads 10 ms apart are always three or four sounding at once, and they comb.

| Ratio 2, grain 40 ms: level (dB) / power ripple over a crossing (dB) | Noise | 110 Hz | 220 Hz | 440 Hz | 1 kHz | 3 kHz |
|---|---|---|---|---|---|---|
| Two heads (today) | −1.27 / 3.15 | −0.82 / 1.83 | −2.61 / **10.11** | −0.82 / 1.83 | 0.00 / 0.00 | 0.00 / 0.00 |
| Four heads | −1.27 / 0.49 | +2.10 / 0.06 | −0.74 / 0.12 | **−15.11** / 3.56 | +3.01 / 0.00 | +3.01 / 0.00 |
| **Two heads, correlation fade** | −0.03 / 0.40 | 0.00 / 0.18 | 0.00 / 0.22 | 0.00 / 0.03 | 0.00 / 0.00 | 0.00 / 0.00 |

Today's shifter already wavers on some tones (220 Hz: 10 dB). That's the same fault as the diffuse dip: the fade assumes the heads add in phase.

**The design: the crossfade follows the heads' correlation.** A new `PitchShifter` mode, `correlated`, used by Verb's shimmer loop in revision 2 (and by Room's, in Room's note). Two heads, as today, plain grain starts (no alignment search). While both sound, three one-pole averages (5 ms) of the two heads' product and squares, taken on the channels' sum so both channels share one fade and the image holds still, give their correlation ρ. The leading head (the one nearer its grain's middle) has gain `a = cos (π/2 × u)`, u running 0 to 1 as it fades; the other has `b = −ρ a + sqrt (1 − a² (1 − ρ²))`, the gain that keeps `a² + b² + 2ρab = 1`. With ρ = 1 that's today's amplitude-complementary fade; with ρ = 0, an equal-power one. The output's power is constant whatever the material.

**Loop gain.** Today's shifter averages −1.27 dB on a diffuse tail; the new one 0 dB. So the shimmer loop would run 1.27 dB hotter at the same Shimmer setting. Verb's loop multiplies the shifter's output by 0.864 (−1.27 dB), so its average gain is today's (D4). The guard is unchanged and its tests rerun.

**Cost.** Three one-poles, a square root and a few multiplies per sample, against today's per-head work: about +10 % of the shifter, far less than four heads' doubling.

**A/B.** A vocal and a guitar chord into Shimmer 50 %, an octave up, Concert Hall.

**Tests.** White noise at ratio 2: power ripple over a crossing under 0.5 dB (today 3.2); sines at 110 Hz to 3 kHz: under 0.3 dB and level within 0.1 dB of the input's; Delay's and Harmony's renders unchanged (they keep their modes); revisions 0 and 1 unchanged.

## 4. VERB-S4: softer early reflections (revision 2, generator modules)

**What changes.** In revision 2 the generator renders each early reflection as a short filtered burst instead of one full-band sample:

- **Per bounce, the walls take more highs.** A reflection of order k passes k first-order high shelves, each −3 dB from 2 kHz up (flat below; −3 dB at 8 kHz per bounce, as a wall reflecting 0.6 at 8 kHz against 0.85 at 1 kHz). Today's broadband wall factor per bounce (0.80 Room, 0.85 Hall) stays.
- **Some of it scatters.** A fraction s = 0.25 of each reflection's energy becomes a 1.5 ms burst of decaying noise starting at the reflection (seeded per module, so builds repeat), the rest stays a spike.
- The whole set is scaled so its energy equals today's, so the early-to-late balance doesn't move.

There's no setting (your review): it's the new-instance default unless the A/B says otherwise. Damping's sweep and Air (section 1) still apply on top.

**Library IRs.** Their reflections are in the packed audio, so S4 can't reach them without packing a second library for new instances. Recommended (D5): S4 for generator modules only; if the A/B prefers it clearly, the second library is its own item, with its size measured.

**Cost.** At build time only: a few hundred samples per reflection, 24 to 62 reflections.

**A/B.** A snare and a hand clap through a generator set as Small Room and as Drum Room (the recipes' settings), revision 1 against 2.

**Tests.** The reflection set's energy within 0.5 dB of today's; above 8 kHz, each second-order reflection at least 3 dB further down than a first-order one; revisions 0 and 1 build today's IR bit for bit.

## 5. VERB-11

Source position (round 1, step 6) stayed low in round 2: S4 is the cheaper step to better early reflections, and the IR library's rooms cover the common cases. Proposed: dropped from Phase 6 (D7).

## 6. Decisions for you

- **D1. Air's model:** ISO 9613-1 at 20 °C, 50 % RH, on top of the generator's own decay (recommended). Real halls fall faster still; Damping and High RT add that.
- **D2. Plate and Air:** choosing Early = Plate sets Air to 0 and leaving it sets 100 (recommended), or Air stays where it is and the manual says plates want 0.
- **D3. The library's Air values:** 100 for Rooms, Halls, Chambers, Gated Room, Nonlinear, Slap Room and Endless Cloud; 0 for Plates, Metal Ping and Reverse Swell, with the checkbox on the File card (mockup 83). The alternative is no Air for library IRs, which leaves the default IR (Concert Hall) without it.
- **D4. S3 as a correlation-following crossfade** (recommended) rather than four heads, with the loop scaled by −1.27 dB so Shimmer's amount means what it does today.
- **D5. S4 for generator modules only** for now (recommended); a second packed library only if the A/B clearly prefers S4.
- **D6. Freeze's capture spread over callbacks** (recommended), starting the frozen sound up to 43 ms later at usual block sizes, rather than one callback with a spike four times today's.
- **D7. VERB-11 dropped.**

## 7. Order of work and release

After step 4 (`core.md`), whose VERB-5 the longer capture needs. One push: Air (the pass, the settings, the recipes' values, both cards), revision 2's Freeze, the `correlated` shifter mode with Verb's loop on it, revision 2's reflections, tests, manual, checklist. Then the A/B on your clips: S2, S3 and S4 against revision 1; Air at 0 against 100 on a vocal and a snare through Concert Hall, Cathedral and Bright Hall.

## As built (10 December 2026, branch `p6-verb-rev2`)

One push, as section 7 says: Air (the pass, the setting, the recipes' values, both cards), revision 2's Freeze, the `correlated` shifter mode with Verb's loop on it, revision 2's reflections, tests, manual, checklist, and an A/B file for S2 and S3 (`docs/research/phase6/ab/verb-round2.json`, `"old": 1`). Code: `plugins/verb/src/IrBuilder.*` (Air, reflections), `VerbW3.*` and `VerbDsp.*` (Freeze, the loop), `VerbChain.*`, `VerbLibrary.*`, `VerbProcessor.cpp`, `ModuleRack.*`; the shifter in `fancy-core/include/fancy/dsp/PitchShifter.h`. Tests: `tests/VerbRound2Tests.cpp`.

- **S1, Air.** `verb::applyAir` is the model's pass to the line: 1024 points at 48 kHz (scaled with the rate), hop 256, Hann both ways, normalised overlap-add, frame centre times from the padded start. It runs two channels at a time as L + iR through `ComplexFft::performSplit`, since the gains are real and the same at +f and -f. The generator applies it after Attack, on its own output, before adding to the IR. So its unit-energy gain is set first, and Air costs level as the model's does.
  - The setting is the generator's 13th (`maxSettings` 12 to 13). It defaults to 0, which is what a saved module without it reads; `makeModule()` writes 100. The knob resets to 100. Choosing Early = Plate sets 0 and leaving Plate sets 100, on the card (D2). The factory preset "Plate" sets 0.
  - **Library IRs.** Each recipe's `air` sits beside its name, not in its chain, so the packed audio is unchanged. It's packed with the entry (library format `FVL2`). `loadLibrary()` and the factory presets write it to the File module as `air`; `loadFile()` removes it. The pass runs on the library audio at 48 kHz, then the IR is scaled back to its own `outputEnergy` (the library's loudness measure), so the library stays level-matched.
  - The host harness has no module-settings count, so there was nothing to update.
- **S2, Freeze.** The capture has its own buffers (`beginCapture`, `analyse`, `finishCapture`), so a sound still releasing plays on while it runs. Frames are analysed per chunk, not per callback: one per 256 samples of each chunk, at least one. VerbDsp's chunks are at most 2048 samples, so a block of 8192 still captures in its first chunk.
  - The history ring is 2^16 samples per channel at 48 kHz, not 2^17: eight long frames plus 8192 samples cover the at most eight chunks of under 512 samples a capture can span.
  - Revisions 0 and 1 run the old `capture()` in short frames, unchanged.
  - At 384 kHz the long frame is 2^17 points, one order past the range `performSplit`'s comment names; the Stockham engine has no limit there.
- **S3, the crossfade. Changed from section 3's formula.** Applied as written, the formula's gains jump when the heads swap roles (at u = 1/2 the arriving head's gain goes from b to a). In the model that's a step 67 times the input's largest on a 220 Hz tone, and 13 times at 110 Hz.
  - As built, each head's gain is e - c/2, where c is the cosine of its grain's phase and e = sqrt ((1 - c² (1 - ρ) / 2) / (2 (1 + ρ))). This is the same rule, g₁² + g₂² + 2ρ g₁g₂ = 1, written symmetrically. ρ = 1 gives today's raised cosines and ρ = 0 an equal-power fade, and a head still starts at 0 and ends at 1.
  - ρ is held to -0.9 to 1. At -0.5, 220 Hz loses 1.6 dB with 4.2 dB ripple, because the heads cancel there.
  - Model (8 s of noise): ripple 0.22 dB (today 3.10), level -0.02 dB. Sines from 110 Hz to 3 kHz: ripple at most 0.14 dB, level within 0.01 dB. No sample step larger than the input's twice.
  - The loop's trim is 0.86383 (-1.27 dB), applied before the guard, so the guard sees what it did.
- **S4, reflections.** `verb::earlyReflections()` and `softReflection()`. The scattered burst draws from its own seeded generator, so the tail's noise is drawn as before. The shelf is a first-order bilinear shelf with its corner at 2 kHz and high gain sqrt (7.5/16), so the analogue shelf is -3 dB at 8 kHz. Digitally at 48 kHz it is -0.48 dB at 1 kHz, -1.34 at 2 kHz and -3.05 at 8 kHz, and each bounce takes 3.17 dB off 8-20 kHz against below 250 Hz. The set is scaled to the impulses' energy, with impulses landing on the same sample summed as before.
- **Tests, checked against the model first:**
  - Air's T30 at 100 % against 0 % follows the model at 1, 4, 8 and 16 kHz (0.943, 0.78, 0.61, 0.35; seed to seed within 0.03), within 6 % and 10 %. This replaces section 1's ratios against 1 kHz: the C++ generator's noise isn't the model's, and Air's own effect varies far less from draw to draw.
  - Freeze roughness: under 6 %, against over 15 % in short frames. Section 2 said 3 %, but the model's 1.3 % was one draw. Over 20 draws long frames give 0.9 to 4.6 % (median 2.4) and short ones 18.0 to 26.5 %.
  - Freeze's held spectrum is compared with what revision 2 captures (its eight long frames), not the last 0.25 s as revision 0's test does. Each low third octave of the test chord holds one partial whose level wanders through a noise IR, so those two windows differ by 5 to 12.7 dB over ten IRs in the model. Against the frames the worst band is 0.7 to 1.6 dB; the limit stays 4 dB.
  - The S3 noise ripple test runs on 8 s of noise: on 2 s, the estimate's own noise is a large part of 0.5 dB.
- **CPU:** to come from the run (the existing `verb w3 cpu measurement` covers Freeze and Shimmer).
