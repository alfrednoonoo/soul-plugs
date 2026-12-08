# Soul EQ: Phase 6 sound review

Round 2 of Phase 6 (`../BRIEF.md`, "Round 2"): sound first, then performance and efficiency. Round 1 (`../eq.md`) is reused for CPU, the hot spots and the list of leaders, and its items are referred to by number. Step 3 built EQ-1, 2, 3, 4 and 11, and checked EQ-8 (the filter form stays). None of them changed the sound, so EQ has no DSP revision yet. EQ-5 is step 4; EQ-6, 7, 9 and 10 wait for steps 5 and 6. Notes only: nothing here is approved or built.

The band filters themselves are as good as the leaders' (§2): matched to the analog curves up to Nyquist, in double, smoothed without zipper noise. What colours the sound is in the stages around them. The three findings that matter most:

1. **Character dulls the top end** (§2, P6-EQ-S1). Subtle and Warm run first-order ADAA on the whole signal at the base rate (`EqDsp.cpp:1210-1222`). For anything quieter than the curve's knee, that ADAA output is just the average of two neighbouring samples, a low-pass of cos(ω/2) (Holters [1]: it "acts as a low-pass filter in the audio band"). At 48 kHz that's −2.0 dB at 10 kHz, −6.0 dB at 16 kHz and −11.7 dB at 20 kHz. At 44.1 kHz it's −2.4, −7.6 and −16.7 dB. On pink noise at −18 dBFS, the 8-16 kHz octave loses 2.8 dB and 16-22 kHz loses 9.3 dB. Linear phase mode has the same loss, since Character runs after the FIR at the base rate. 2x still loses 2.0 dB at 20 kHz, and only 4x brings it down to 0.5 dB. Soul Comp's Character already avoids this: it adds only what the curve changes (`CompDsp.cpp:113-135`). The same split in EQ is flat to 0.00 dB at 20 kHz, and its harmonics are the same to 0.1 dB.
2. **Dynamic bands follow the bass waveform** (§2, P6-EQ-S2). The detector's 5 ms mean square (`EqDsp.cpp:30`, `:368`) ripples at twice a bass note's frequency, and a short Attack follows the ripple. At the defaults it's mild: a 40 Hz tone 6 dB past Threshold comes out with −58 dB of THD, and 60 Hz with −65 dB. At fast settings it isn't mild: Attack 0.1 ms, Release 20 ms, Reach 3 and Range −12 give −32.5 dB (2.4 %) at 40 Hz and −38 dB at 60 Hz. A hold of half the period of the detector's lower edge, as P6-MULTICOMP-S1 proposes, takes every case under −100 dB. Onset and release change by at most 5 ms, and it costs no CPU.
3. **Auto gain matches power, not loudness** (§2, P6-EQ-S3). The trim cancels the curve's pink-weighted power (`EqDsp.cpp:1282-1337`), which counts 20-40 Hz as much as 2-4 kHz. The ear doesn't. Measured with BS.1770's K-weighting, a +6 dB low shelf at 100 Hz on pink noise comes out 1.5 LU quieter than the input after the trim. A +6 dB high shelf at 8 kHz comes out 0.8 LU louder, and so does a 100 Hz high pass (0.9). So auto gain makes bass boosts sound weaker and treble boosts stronger than they are, which defeats its purpose. Weighting the same average by K-weighting leaves at most 0.44 LU on a mix-like spectrum, against today's 1.1. It costs nothing on the audio thread.

Python checks are in `eq-sound-model.py`, beside this file. It ports EQ's matched filters, the Character stage (both ways), the dynamic band's detector, gain computer and 16-sample ramped bell, the spectral stage's per-bin gain computer, auto gain's average, and the linear-phase design. The ports reproduce the design note's Character figures exactly: THD 0.025 / 0.098 / 0.385 % for Subtle and 0.108 / 0.425 / 1.60 % for Warm (`docs/eq.md` §Character).

## 1. What shapes the sound

In signal order. `plugins/eq/src/EqDsp.cpp` unless named. Round 1 §1 has the full block list with costs.

| Block | What it does to the sound | Code |
|---|---|---|
| Spectral stage (only with a spectral band) | per-bin dynamics in a 1024-point STFT. Each bin's level is the 3-bin power of one frame, with no time average. Attack and Release run per 256-sample hop | `EqSpectral.cpp:243-249`, `:253-384` |
| Detectors (dynamic bands) | a 4th-order band pass at the band's Freq and Q (low pass or high pass for shelves), a 5 ms mean square, a gain computer every 8 samples, Attack and Release on the change | `:265-410` |
| Bell | Vicanek matched boost, cut as its inverse. Q is RBJ's: the bandwidth at half the gain in dB, the same at any gain | `MatchedFilters.cpp:84-97`, `:374-381` |
| Shelves, Tilt | Butterworth shelves of order 1-8, matched at DC, Freq and Nyquist. Q raises the last pair's resonance (a bump and a dip, Pultec-like) | `MatchedFilters.cpp:171-204`, `:244-294` |
| Low and high pass, Brickwall | Butterworth of order 1-16. Q sets the last pair | `MatchedFilters.cpp:296-309` |
| Notch, band pass, all pass | matched sections | `MatchedFilters.cpp:138-169` |
| Coefficient updates | 20 ms smoothing in log-frequency, dB and log-Q. A redesign every 16 samples, ramped linearly. The dynamic change is added to the gain | `:600-660`, `:208-235` |
| Oversampling 2x, 4x | JUCE polyphase IIR half-bands. The bands and Character run at the higher rate | `:76-93`, `:1105-1131` |
| Linear phase | the bands' magnitude sampled at L/2+1 bins, centred, Blackman over L (2048-16384), then partitioned convolution | `LinearPhase.cpp:251-277` |
| Character | Subtle: symmetric soft curve at −9 dB drive. Warm: asymmetric (negative limit 4) at −3 dB, then a 5 Hz DC blocker on the whole signal. Both use first-order ADAA on the whole signal, after the bands | `:46-66`, `:1210-1270` |
| Gain, Output, auto gain | 20 ms smoothing. Auto gain is the static curve's pink-weighted power, smoothed over 200 ms | `:1282-1337` |

## 2. Best-sounding methods

CPU is against Soul Comp at its defaults (48 kHz, 128 samples) where round 1 measured it. Round 1's figures for EQ: 8 bells 0.257 %, 24 bells 0.646 %, 8 dynamic bells 1.082 %, and Character Warm adds 0.196 % (run 46554131758, Windows).

| Block | Ours | Method judged best for sound | Why (who says so) | CPU against ours | Verdict | Source |
|---|---|---|---|---|---|---|
| Bell and shelf shapes | matched to analog up to Nyquist, double precision | the same: "analog-matched" curves without cramping | a 16 kHz bell keeps its width and gain. Ours is within 0.42 dB of analog below 20 kHz at 44.1 kHz (round 1) | | best | round 1 [1], [3] |
| Phase of the minimum-phase bands | minimum phase of the matched magnitude | analog phase (Pro-Q's Natural Phase) | ours is within 4° of analog below 10 kHz for a 5 kHz bell, and 15° at 18 kHz for a 15 kHz +6 dB bell (model 5a). That's interchannel-identical, so it can't be heard as a stereo shift | | best (EQ-7 stays low) | [18], model |
| Bell bandwidth against gain | RBJ Q: same shape at every gain (Oxford's Type 1) | the console "proportional Q" (API 550, Oxford Types 3 and 4): wide at small gains, narrower as the gain rises, "an almost equal area under the curve" | it's a matter of preference. Oxford offers four types for different jobs, and Jobst notes that "this EQ sounds much better than the other" is often only a different Q definition | none (a mapping of Q) | **taste** (S5) | [10], [11], [19] |
| Shelf resonance | Q on the last pair: at Q 1.5 a 60 Hz +6 dB shelf peaks +1.6 dB at 40 Hz and dips −1.6 dB at 90 Hz | Pultec's boost-and-cut low end, a resonant shelf | the same shape in one band | | best | [12], model |
| Air band | a 6 dB/oct high shelf up to 0.48 fs | Maag's Air band, a shelf at up to 40 kHz whose audible part is a gentle rise, "top end with no harshness" | if it's a first-order analog shelf at 40 kHz +10 dB, our matched 6 dB/oct shelf matches it within 0.19 dB below 20 kHz at 48 kHz (22.25 kHz, +4 dB) and within 0.25 dB at 44.1 kHz (20.75 kHz, +3.75 dB) | none | fine; a preset (S7) | [13], [14], [15], model |
| Character's linear part | ADAA on the whole signal: a two-sample average, −2.0 dB at 10 kHz and −11.7 dB at 20 kHz (48 kHz) | the curve's change only, with the input passing straight through (Comp's Character, Sature's matched path, Exciter S1) | the averaging "acts as a low-pass filter in the audio band" | none (Comp's code: one add per sample) | **should change** (S1) | [1], model |
| Character's colour | Subtle symmetric (odd only), flat over frequency, at a fixed −9 dB drive | Pro-Q 4's Subtle: "different per frequency", "transformer-style", with "a quieter mix of extended odd and even harmonic components" | a transformer saturates more at low frequencies | an emphasis pair, as Comp's: about a third of Character's 0.196 % (estimate) | **taste** (S6) | [2], [3], [4] |
| Dynamic detector on bass | 5 ms mean square: ripple at 2f, followed by a short Attack | times that depend on the band's place in the spectrum (Pro-MB, Waves, in the MultiComp review). a forum answer: the fastest real settings do the job "without adding distortion and aliasing", which zero times would add | THD −58 dB at 40 Hz at the defaults, −32.5 dB at fast settings | none: a hold counter per band (S2) | **should change** (S2) | [5], [6], model |
| Spectral level | each bin's 3-bin power in one frame, no time or wider frequency average | gains smoothed in time and frequency: "musical noise (metallic, watery artifacts) appears when individual frequency bins are attenuated aggressively without temporal smoothing". 2D smoothing in the noise-reduction literature | on steady pink noise at Threshold, each bin's change swings 0.40 dB (std), a random part 26.7 dB under the signal. A 1/6-octave level gives 0.26 dB and 30.3 dB | a running sum over the bins per frame: under 1 % of the spectral stage (estimate) | **should change if the A/B agrees** (S4) | [7], [8], model |
| Spectral resolution | 1024 points (47 Hz bins) | Pro-Q 4's spectral bands are linear phase with about 100 ms of latency (round 1) | below about 200 Hz a spectral band acts as a whole band. This was decision 1, with B (a size setting) as the fallback | | fine (unchanged) | `docs/eq.md` §spectral |
| Linear-phase pre-ring | Blackman over L. 8192 by default in Linear | the same trade everywhere; minimum phase for transients | pre-ring is weakly masked before a hit. Narrow Q, low frequencies and drums make it worse. A 250 Hz Q 4 −4 dB cut puts a pre-ring from 10 ms before the hit (−38 dB of the energy); a 60 Hz Q 2 bell from 26 ms at 8192 | | fine (documented choice; EQ-6 note in §5) | [16], [17], model |
| Auto gain | pink-weighted power of the static curve | perceived loudness: BS.1770's K-weighting | on pink noise, a +6 dB low shelf at 100 Hz is 1.46 LU quieter after the trim, a +6 dB high shelf at 8 kHz 0.81 LU louder. A K-weighted trim leaves 0.00 on pink and at most 0.44 LU on a mix-like spectrum (4.5 dB/oct) | none (only when bands change) | **should change** (S3) | [9], model |
| Steep cuts | Butterworth to 48 dB/oct, Brickwall 96 | the same, or linear phase | a steep minimum-phase cut rings at its corner. Pro-Q has the same trade | | fine | round 1 |

**Character (should change, S1).** EQ runs `adaa.process` on the driven signal and divides by the drive (`EqDsp.cpp:1212-1216`), so its output is the antiderivative's difference quotient. For small signals the curve is the identity, its antiderivative is u²/2, and the quotient is (x[n] + x[n−1]) / 2. The design note recorded the half sample of delay (`docs/eq.md`, Character "As built"), but not the loss it brings with it. Its level and THD tests measured only 1 kHz, where the loss is 0.02 dB. From the model (−40 dBFS sine, Subtle; Warm is the same, since this part doesn't depend on the curve):

| Rate | 1 kHz | 5 kHz | 10 kHz | 15 kHz | 20 kHz |
|---|---|---|---|---|---|
| 44.1 kHz, Off or Linear phase | −0.02 | −0.56 | −2.42 | −6.35 | −16.74 |
| 48 kHz, Off or Linear phase | −0.02 | −0.47 | −2.01 | −5.11 | −11.74 |
| 4x (192 kHz) | 0.00 | −0.03 | −0.12 | −0.26 | −0.47 |
| S1, any rate | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 |

So picking Subtle "for colour" mostly buys a top-end cut of about 3 dB from 8 to 16 kHz, plus 0.03 % of H3 on a −18 dBFS signal. In an A/B that loss is easy to mistake for "warmth". A user who wants the cut can draw it with a band.

S1 is Comp's method: `y = x + (shaped − linear) / drive`, where `linear` is the same two-sample average the ADAA applies, so only the curve's change carries it. Warm's DC blocker moves onto that change too, so the 5 Hz high pass leaves the signal alone (today it takes 0.26 dB off 20 Hz). The harmonics stay as they are: THD 0.384 % against 0.385 % for Subtle at −6 dBFS, and H2 and H3 within 0.1 dB for both curves at every level in the table. The change is the same curve at heart, so it goes in as Character's revision for new instances. Saved projects keep today's stage.

**Dynamic bands (should change, S2).** The band's detector settles to a mean square that still swings at twice the tone's frequency: ±25 % at 60 Hz with a 5 ms window. The gain computer turns that into a few hundredths of a dB of gain swing at the defaults, which is enough for −58 dB of THD at 40 Hz. Fast settings follow it closely (THD of the output, a dynamic bell at the tone's frequency, Q 1):

| Settings | 40 Hz | 60 Hz | 100 Hz | 200 Hz |
|---|---|---|---|---|
| Defaults (Attack 5, Release 80, Reach 12, Range −6), 6 dB past Threshold | −58.2 | −65.3 | −74.5 | −87.6 |
| Same, mean square 20 ms | −70.2 | −77.4 | −86.7 | −99.6 |
| **Same, S2 hold** | **−133.5** | **−138.5** | **−157.5** | **−179.6** |
| Attack 1, Release 20 | | −52.8 | −62.0 | −75.1 |
| Same, S2 | | −157.5 | −102.1 | −116.6 |
| Attack 0.1, Release 20, Reach 3, Range −12, 3 dB past | −32.5 | −38.4 | −46.9 | −58.3 |
| Same, S2 | −149.3 | −157.5 | −167.2 | −179.9 |

S2 holds the change for half the period of the detector's lower −3 dB edge: f·(√(1 + 1/4Q²) − 1/2Q), 0.62 f at Q 1. For a low shelf, whose detector is a low pass, it uses half of Freq; for a high shelf, Freq. A 20 ms mean square instead would slow the onset (a 100 Hz burst reaches within 1 dB of its cut in 35 ms instead of 22.5) and still leave −70 dB at 40 Hz. The hold changes neither: the onset stays at 22.5 ms, and release to under 1 dB moves from 154.8 to 155.8 ms. One detail matters: the hold has to restart whenever the target reaches the change, with ≥ and not >. With a strict test, a target pinned at the full Range never restarts it, and the hardest row stays at −48 dB at 60 Hz (found in the model). The low shelf with its default 80 Hz detector, on a 50 Hz tone, goes from −64.2 dB to −136.0 dB.

**Auto gain (should change, S3).** Pink weighting is the right weighting for power on pink noise, but it isn't loudness. The table gives the loudness change left after the trim, in LU (BS.1770 K-weighting at 48 kHz):

| Curve | Trim today | Pink noise, today | Pink, K-weighted trim | Mix-like (4.5 dB/oct), today | Mix-like, K-weighted |
|---|---|---|---|---|---|
| Low shelf 100 Hz +6 | −2.10 | −1.46 | 0.00 | −1.10 | +0.36 |
| Low shelf 100 Hz −6 | +0.93 | +0.67 | 0.00 | +0.50 | −0.17 |
| High shelf 8 kHz +6 | −1.23 | +0.81 | 0.00 | +0.37 | −0.44 |
| High shelf 12 kHz +3 (the Air preset) | −0.28 | +0.22 | 0.00 | +0.09 | −0.13 |
| Bell 3 kHz +6, Q 1 | −1.44 | +0.70 | 0.00 | +0.55 | −0.16 |
| Bell 250 Hz −6, Q 1 | +0.81 | +0.27 | 0.00 | +0.10 | −0.18 |
| High pass 100 Hz, 12 dB/oct | +1.15 | +0.86 | 0.00 | +0.67 | −0.19 |
| Bell 60 Hz +6, Q 1 | −1.40 | −0.82 | 0.00 | −0.51 | +0.31 |

The pink column is zero by construction. The mix-like column is the fair test, and there the K-weighted trim errs by a third to a half of today's, with the sign of the error no longer tied to bass against treble. Auto gain is off by default, and a saved project with it on keeps today's trim. S3 reaches new instances through EQ's revision.

**Spectral bands (should change if the A/B agrees, S4).** The design aims spectral bands at resonances, where a bin's level is steady. Set Threshold near a noisy bed (cymbals, breath, a harsh guitar), though, and each bin's single-frame level jumps by a few dB from frame to frame. The fast Attack follows each jump and the slow Release holds it, so the cut jitters bin by bin. From the model (pink noise, a 2 kHz Q 1 bell, Threshold at the band's median bin level, Range −6, defaults otherwise):

| Level per bin | Mean cut | Per-bin swing (std) | Random part, under the signal |
|---|---|---|---|
| Today: 3-bin power, one frame | −1.13 dB | 0.40 dB | 26.7 dB |
| 1/6 octave (at least 3 bins), one frame | −0.82 | 0.26 | 30.3 |
| 1/6 octave and 20 ms | −0.54 | 0.17 | 33.6 |

The deeper mean cut today is the same jitter: Attack catches each peak and Release lets go slowly, so noise reads hotter than its average. S4 widens the level to 1/6 octave and keeps the single frame, so a resonance is still caught within one hop. A narrow resonance's level drops by the widening (a sine fills about 3 bins of the 5 at 2 kHz, 1/6 octave), so it needs a calibration on a sine as today's. Whether the jitter is heard at all is for the A/B. At −27 dB on noise it may well be masked.

## 3. The leaders' sound

Round 1's leaders (`../eq.md` §4), plus three praised mainly for their sound. "Ours" judges sound, not features.

| Plugin | What people hear | How it's made | Ours |
|---|---|---|---|
| FabFilter Pro-Q 4 | clean by default; Subtle and Warm "introduce vintage non-linearities and warmth" | documented: matched-response Zero Latency, Natural Phase and Linear Phase modes [18]. Subtle is "highly program dependent and is different per frequency and affected by EQ bands"; Warm is "tube-like" [2]. The measured Warm has a strong 2nd harmonic, Subtle "a quieter mix of extended odd and even" [3] | **equal** on the bands, slopes, dynamics and Match. **Worse** in Character: ours dulls the top (S1) and Subtle is odd-only and flat over frequency (S6). Natural Phase is barely missed (model 5a, EQ-7) |
| iZotope Ozone EQ | round 1: mastering standard | analog and digital modes, linear phase (round 1) | equal |
| Waves SSL E/G, Q10 | console curves | gain-Q interaction (round 1) | different job; S5 would cover the proportional bell |
| Logic Channel EQ, Pro Tools EQ3, Ableton EQ Eight | stock picks | not documented; EQ Eight has a Hi-Quality oversampled mode (round 1) | not judged by sound; ours needs no oversampling to keep its top-octave curves (round 1) |
| TDR Nova | the free dynamic EQ | parallel bands (round 1) | equal in dynamics (its bass ripple not measured) |
| TDR SlickEQ | three console curve models, output saturation (round 1) | | missing the curve models (S5); Character as its saturation, after S1 |
| **Mäag EQ4** (sound) | the Air band "adds top end with no harshness" [13]; Tape Op's reviewer starts "with Air Band active" [14] | documented: an Air band selectable at 2.5, 5, 10, 20 or 40 kHz, up to +20 dB [15] | **equal** in the audible band: a 6 dB/oct shelf at 22.25 kHz +4 dB matches a 40 kHz first-order shelf within 0.19 dB (if that's its order; it isn't documented). Missing only as a preset (S7) |
| **Sonnox Oxford EQ** (sound) | "musical-sounding results without fuss ... clean and controlled, but never sterile" [12] | documented: four EQ types. Type 1 has "minimal Gain / Q dependency", Type 2 asymmetric cuts, Types 3 and 4 increasing gain-Q dependency, Type 4 keeping "an almost equal area under the curve" [10] | **equal** to Type 1; **missing** Types 3 and 4 (S5) |
| **Pultec-style EQs** (Ignite PTEq-X, UAD Pultec) (sound) | "Musical Pultec-style curves that are great for sweetening" [12] | passive boost and cut on the same frequency: a resonant shelf with a dip above (documented in outline) | **equal** in shape: our shelf's Q gives the bump and dip in one band (§2) |

## 4. Sound mistakes

Only those round 1 didn't list.

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| First-order ADAA on the whole signal at the base rate | a two-sample average on everything: −2 dB at 10 kHz, −12 to −17 dB at 20 kHz | **MISTAKE** `EqDsp.cpp:1210-1222` (Comp does it right, `CompDsp.cpp:113-135`) | [1], model |
| A DC blocker on the whole signal after an asymmetric curve | 0.26 dB off 20 Hz and a phase turn on the lows, when only the added part makes DC | **minor** `EqDsp.cpp:1217-1219` (goes with S1) | model |
| A level detector faster than the band's waveform | the gain follows the bass's own cycle: distortion | **MISTAKE** at fast settings (−32.5 dB THD), mild at the defaults (−58 dB) `EqDsp.cpp:368`, `:392` | [5], model |
| Loudness matching by flat or pink power | bass moves are over-trimmed, treble moves under-trimmed | **MISTAKE** `EqDsp.cpp:1282-1337` | [9], model |
| Per-bin gains from single-frame levels | musical noise on noisy material | **minor** `EqSpectral.cpp:243-249`, `:315-341` | [7], [8], model |
| Character tests only at 1 kHz | the top-end loss went unseen | the Character tests (`docs/eq.md` §Character, test 2) | model |

## 5. Proposed items

All are new-instance changes through EQ's first DSP revision (revision 1; P6-CORE-1) unless they add a parameter. Each goes through section 5 of `docs/phase6.md` (A/B, then blind ABX). Clean, the default, isn't touched by S1 or S6, and static bands aren't touched by S2.

**P6-EQ-S1. Character adds only what the curve changes.** Better for everyone. Priority: high. Effort: S (Comp's `CharacterStage::process`, minus its emphasis; the DC blocker on the added part). CPU: one add and one multiply per sample per channel, nothing measurable. No parameter. Subtle and Warm at every rate and in Linear phase.
- A/B: a full mix and a vocal with air, Subtle and Warm at Oversampling Off, today against S1, matched in loudness. Today's will sound darker. If the user prefers that, the darkness becomes a band, not a reason to keep the averaging.
- Tests: a −40 dBFS sweep through Subtle and Warm at 44.1 and 48 kHz stays within 0.05 dB of the input to 20 kHz (today −16.7 dB at 20 kHz at 44.1); THD, H2 and H3 at 1 kHz at −18, −12 and −6 dBFS within 0.1 dB of today's table; Warm's DC under −80 dBFS on a full-scale asymmetric input; a 20 Hz sine through Warm within 0.02 dB; Clean bit-exact; revision 0 renders as v1.7.4.

**P6-EQ-S2. Dynamic bands hold through their lowest cycle.** Better for everyone. Priority: medium (fast settings on bass: kick, 808, bass guitar). Effort: S. CPU: a counter per dynamic band, every 8 samples. No parameter. The change holds for half the period of the detector's lower edge (bells and notches: 0.62 f at Q 1, from Freq and Q; low shelves: Freq/2; high shelves and Tilt: Freq). The hold restarts whenever the target reaches the change (≥). Spectral bands aren't affected; S4 covers them. This shares MULTICOMP-S1's design.
- A/B: an 808 or a bass guitar with a dynamic bell at its fundamental (60-100 Hz), Attack 1 ms, Release 20 ms, Range −6, at 3-6 dB past Threshold; and band 1's dynamic low shelf on a kick at the defaults.
- Tests: the rows of §2's table under −100 dB; the 100 Hz burst's onset within 1 ms of today and its release within 5 ms; a 1 kHz band's timing unchanged within 0.5 ms; revision 0 as v1.7.4.

**P6-EQ-S3. Auto gain matches loudness.** Better for everyone. Priority: medium. Effort: S (the K-weighting's power response at each of the 96 points, in `updateAutoGain`). CPU: none on the audio path. No parameter; only instances with Auto gain on hear it.
- A/B: Auto gain on, a mix with a +6 dB low shelf at 100 Hz, then a +6 dB high shelf at 8 kHz, toggling the band. The question is whether the level stays put. Today's should drop with the bass shelf and rise with the treble one.
- Tests: on pink noise, each curve of §2's table within 0.1 LU (BS.1770) after the trim; on a 4.5 dB/oct spectrum within 0.5 LU; revision 0's trim as v1.7.4.

**P6-EQ-S4. Spectral levels over 1/6 octave.** Better for everyone if the A/B agrees. Priority: low. Effort: S (a running sum over the bins per frame and domain, at least 3 bins, calibrated on a sine as today's). CPU: under 1 % of the spectral stage (estimate). No parameter.
- A/B: a spectral band on a cymbal-heavy drum bus and on a breathy vocal, Threshold just under the bed (a few dB of cut on the noise), today against S4. Listen for a watery or metallic shimmer in the cut region.
- Tests: the jitter figures of §2 (swing under 0.3 dB, random part over 29 dB under); the design note's resonance test unchanged (tone −9.0 dB, noise round it 0.0 dB); a sine reads its RMS within 0.1 dB.

**P6-EQ-S5. A proportional bell (Oxford's Type 3 and 4, API).** Taste. Priority: low. Effort: S for the curve, M with the UI. CPU: none (Q mapped from gain before the design). Needs approval (a parameter: a per-instance or per-band Bell shape, Constant or Proportional). In Proportional, the band's Q is scaled with |gain| so that small moves are wide and large ones narrow, at the same peak gain. The mapping is to be fitted so a Q 1 bell at 12 dB is today's, while at 3 dB it's about twice as wide (Oxford keeps the area under the curve nearly constant [10]).
- A/B: broad tone shaping on a mix and a vocal, 2-3 dB moves, Constant against Proportional at the same Freq and nominal Q.

**P6-EQ-S6. A frequency-dependent Subtle.** Taste. Priority: low (after S1). Effort: S (Comp's emphasis pair before and after the curve, tilted to drive the lows harder, as a transformer does, with a small bias for some H2). CPU: about a third of Character's 0.196 % (estimate). Needs approval (it changes what Subtle means for new instances). Only worth modelling once S1 is heard: much of today's "Subtle" sound may be S1's top-end loss.
- A/B: a mix bus and a bass, S1's Subtle against S6's, matched in loudness.

**P6-EQ-S7. An "Air 40k" factory preset.** Taste. Priority: low. Effort: S. CPU: none. Needs approval (a factory preset). A 6 dB/oct high shelf at 22.25 kHz, +4 dB: within 0.19 dB of a 40 kHz first-order air shelf below 20 kHz at 48 kHz, and within 0.25 dB at 44.1 kHz (the clamp to 0.48 fs; 20.75 kHz +3.75 would be exact there).
- A/B: none needed. It's a starting point, compared by ear with the existing Air preset (12 kHz +3, 12 dB/oct).

**Changes to round 1's items from the sound view.**
- EQ-6 (longer linear-phase lengths, a lighter window): stays in step 6, and its note should add that pre-ring grows with the length. A 60 Hz Q 2 bell's pre-ring starts 10 ms before the hit at 2048 and 26 ms at 8192 (model 5b), which on drums is heard as a softer attack [16]. Longer lengths are for low cuts on sustained material and masters, not for drums.
- EQ-7 (Natural Phase): stays low. The matched minimum-phase bands are already within a few degrees of analog phase where it can matter (§2).
- EQ-8 (the filter form): unchanged. S2 removes the remaining bass distortion in the detector, not in the filter.
- EQ-9 (analyzer power averaging): not a sound item; unchanged.

## 7. The user's review (8 December 2026)

All seven approved: S1 (Character adds only the curve's change), S2 (dynamic hold), S3 (K-weighted Auto gain), S4 (spectral levels over 1/6 octave, if the A/B agrees), S5 (a proportional bell, as a parameter), S6 (frequency-dependent Subtle, after S1 is heard) and S7 (the Air 40k preset). Each gets its design note first; the sound changes go through section 5's A/B and ABX.

## 6. Sources

1. M. Holters, "Antiderivative Antialiasing for Stateful Systems", Applied Sciences 10(1), 2020, §2: first-order ADAA "introduces a half-sample delay and attenuates signal components not only above the Nyquist limit, but also at high frequencies below it, i.e., it acts as a low-pass filter in the audio band": https://www.mdpi.com/2076-3417/10/1/20
2. FabFilter, Pro-Q 4 help, Character modes (Subtle "highly program dependent and is different per frequency and affected by EQ bands"; Warm "tube-like"): https://www.fabfilter.com/help/pro-q/using/character-mode
3. Production Expert, "FabFilter Pro-Q 4: Features You Might Be Overlooking" (harmonic analysis: Warm "a strong 2nd harmonic", Subtle "a quieter mix of extended odd and even harmonic components"): https://www.production-expert.com/production-expert-1/fabfilter-pro-q-4-features-you-might-be-overlooking
4. Gearspace, "FabFilter releases Pro-Q 4 EQ plug-in" (Subtle "gentle program- and frequency-dependent, transformer-style saturation"): https://gearspace.com/threads/fabfilter-releases-pro-q-4-eq-plug-in.1439778/
5. `multicomp.md` in this folder, §2 and its sources [1], [2] (Pro-MB's times "depend on the placement of the band in the frequency spectrum"; Waves scales them to each band's wavelength), and P6-MULTICOMP-S1.
6. Reddit r/audioengineering, "Dynamic EQs with a zero attack and release times?" (fast settings in a dynamic EQ and "adding distortion"): https://www.reddit.com/r/audioengineering/comments/1vytdth/dynamic_eqs_with_a_zero_attack_and_release_times/
7. KERN audio, "How spectral processing works" ("musical noise (metallic, watery artifacts) appears when individual frequency bins are attenuated aggressively without temporal smoothing"): https://kernaudio.io/guides/resonance/spectral-processing
8. A. Lukin, J. Todd, "Suppression of Musical Noise Artifacts in Audio Noise Reduction by Adaptive 2D Filtering", AES 123rd Convention, 2007: http://audio.rightmark.org/lukin/pub/LukinTodd07.pdf
9. ITU-R BS.1770, "Algorithms to measure audio programme loudness and true-peak audio level" (K-weighting): https://www.itu.int/rec/R-REC-BS.1770
10. Sony Oxford EQ System Overview (Type 1 "minimal Gain / Q dependency"; Type 3 "moderate"; Type 4 "far greater"), and the Oxford R3 EQ plug-in manual (Type 4 "maintains an almost equal area under the curve in the boosted region with gain"): http://pdf.textfiles.com/manuals/STARINMANUALS/Sonnox%20-%20Oxford%20Plugins/Oxford%20-%20EQ%20Overview.PDF and https://barryrudolph.com/recall/manuals/sonypthreqg2.pdf
11. API 550B overview ("Proportional Q" design "which adjusts the Q of the filter automatically based on the amount of cut or boost applied"): https://fr.scribd.com/document/110072933/API-550B
12. LANDR, "The 15 Best EQ Plugins in 2026" (Oxford EQ "musical-sounding results without fuss"; Ignite PTEq-X "Musical Pultec-style curves"): https://blog.landr.com/best-eq-plugins/
13. Meshplugins, "10 Best EQ Plugins 2026" (Mäag EQ4: "the Air Band everyone copies ... up at 40 kHz that adds top end with no harshness"): https://shop.meshplugins.com/blogs/the-hidden-sauce/best-eq-plugins
14. Tape Op, F. Reid Shippen, Maag EQ4 review ("it works better for me to start with Air Band active"): https://tapeop.com/reviews/gear/88/eq4-equalizer
15. Mäag EQ2-500 manual (Air band 2.5k, 5k, 10k, 15k, 20k, 40k Hz, up to +20 dB): https://manuals.plus/m/13a46fbc2e1cce862ab4285de8697aa1e0536078fb03378d5f1d665a6a43e9a1
16. SoundGym, "Your Linear Phase EQ Rings Before the Drum Hits" (16 October 2026: pre-ringing is weakly masked; narrow Q, low frequencies and transients make it worse): https://www.soundgym.co/blog/item?id=linear-phase-eq-pre-ringing
17. Gearshoot, "Linear vs Natural Phase on Low End" ("the natural phase EQ setting has more punch in the low end than the linear phase EQ"): https://gearshoot.com/reviews/linear-vs-natural-phase-on-low-end/
18. FabFilter, Pro-Q 4 help, Processing mode (Zero Latency "nearly perfect, except for a small deviation above 18 kHz"; Natural Phase): https://www.fabfilter.com/help/pro-q/using/processingmode
19. Jobst Audio, "Equalizer types, their varieties, and the Q-factor simply explained" (makers define Q differently; "this EQ sounds much better than the other" is often that): https://www.jobst-audio.de/en/articles/general/eqtypes
