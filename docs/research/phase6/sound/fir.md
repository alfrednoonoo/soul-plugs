# Soul FIR: Phase 6 sound review

Round 2 of Phase 6 (`../BRIEF.md`, "Round 2"): sound first, then performance and efficiency. Round 1 (`../fir.md`) is reused for CPU, the hot spots and the list of leaders, and its items are referred to by number.

- Step 3 built FIR-4 and FIR-6, both bit-exact, so FIR has no DSP revision yet.
- FIR-1, 2 and 3 are step 4, FIR-5 is step 5, and FIR-7 and 8 are step 6.
- Notes only: nothing here is approved or built.

The engine itself is clean. Its sqrt-Hann frames at 75 % overlap reconstruct exactly. A drawn EQ curve, even a 60 dB brickwall, leaves under −40 dB that the realised filter doesn't explain. What colours the sound is how each mode reads and smooths its levels. The four findings that matter most:

1. **Gate and Compressor read a tone from its loudest bin** (§2, P6-FIR-S1).
   - Each bin's detector takes the loudest of five bins (`SpectralEngine.cpp:25`, `:177-191`).
   - A steady tone between two bins reads up to 2.1 dB low. That is the analysis window's scalloping loss.
   - A tone with vibrato reads worse. A −20 dBFS note at 1 kHz with ±30 Hz of vibrato at 5.5 Hz (about ±50 cents, a sung note) reads anywhere from −24.7 to −20.4 dB, frame by frame.
   - Compressor at 4:1, threshold 6 dB under the note, cuts it by between 1.1 and 4.2 dB in time with the vibrato. That adds a 3 dB tremolo.
   - Gate with its threshold 1 dB under the note shuts on 90 % of frames.
   - A fix: the five bins' power summed and calibrated on a sine. It reads the same note at −20.3 to −20.0 dB, and a steady tone exactly, wherever it falls between bins. Its cut stays within 4.3 to 4.5 dB, and the gate never shuts.
2. **Subtract chirps at 4096 points and above** (§2, P6-FIR-S2).
   - The a priori SNR's time constant is set in ms, 10 + 190 × Smoothing (`:950`). At the default 35 % that's 76.5 ms, which is a weight of only 0.757 per frame at 4096 points.
   - Ephraim and Malah, and Cappé, used about 0.98 per frame [1], [2].
   - On white noise with its own profile, at the defaults: 23 isolated bins per second spring 10 dB or more out of the −18 dB floor. That's after Reduce artifacts.
   - Those chirps leave the noise at −15.5 dB rather than the −18 dB that Reduction promises.
   - At 1024 points the same 76.5 ms is a weight of 0.933, and the chirps drop to 4 per second. So the musical noise depends on the FFT size.
   - A time constant of at least 7 frames (150 ms at 4096) leaves 1.3 chirps per second and −17.4 dB.
   - The cost is the decision-directed rule's known bias against weak signals [3]. A tone just above the noise loses 9.2 dB rather than 6.5 dB.
   - So it's a taste item.
3. **Resonance acts later than its Attack says** (§2, P6-FIR-S3).
   - The detector has a fixed 80 ms smoothing of its own (`:1042`, `:1124-1137`), before Attack and Release.
   - A resonance 12 dB above the noise round it reaches 3 dB of cut 43 ms after its onset, and 5 dB after 128 ms, at Attack 5 ms.
   - The cut also lasts 192 ms after the resonance stops.
   - A snare's ring or a sibilant is mostly over before the cut arrives.
   - A detector that rises in 20 ms and falls in 40 ms reaches 5 dB in 21 ms and lets go 43 ms sooner.
   - On white and pink noise at Depth 24 dB and every Sharpness, it costs 0.11 dB at worst. The design's test allows 0.5 dB.
4. **EQ mode blurs a drawn curve twice** (§2, P6-FIR-S4).
   - A drawn −12 dB cut 1/6 octave wide at 60 Hz realises −3.3 dB at the default 4096 points, and at 120 Hz −4.9 dB.
   - Half of that loss is Reduce artifacts' [¼ ½ ¼] smoothing of the mask (`:1013-1018`). Without it, the cuts realise −6.9 and −8.1 dB.
   - For a static mask the smoothing buys nothing: what the realised filter can't explain stays at −42 dB either way, even for a drawn 60 dB brickwall.
   - The graph shows the drawn curve, not the one that's heard.

Python checks are in `fir-sound-model.py`, beside this file. It ports the engine's framing (sqrt-Hann, hop N/4, calibrated levels) and Subtract's decision-directed Wiener rule with its frequency smoothing, floor and release. It also ports Gate's and Compressor's detectors and ballistics, Resonance's detector, envelope (with its two clipped passes) and ballistics, and EQ mode with Reduce artifacts. The ports are mono. Its Subtract figure, a log variance of 37.6 dB², matches round 1's 37.4 dB² (`../fir.md` §5).

## 1. What shapes the sound

In signal order. `plugins/fir/src/SpectralEngine.cpp` unless named. Round 1 §1 has the full block list with costs.

| Block | What it does to the sound | Code |
|---|---|---|
| Analysis and synthesis | sqrt-Hann both ways at hop N/4, exact at unity. Low latency: an asymmetric pair whose product is an N/2 Hann. It smears more when the mask moves fast (`docs/fir.md` §Engine) | `fancy-core/include/fancy/dsp/StftFrames.h:28`, `:81` |
| Levels | calibrated so a sine on a bin reads its amplitude. Between bins it reads up to 2.1 dB low (the sine window's scalloping) | `:193-205` |
| EQ mode | the curve's gain per bin, zero phase: linear phase with latency N, so a narrow cut rings before a hit as well as after (as Soul EQ's Linear phase, EQ-6) | `:827-845` |
| Gate | the loudest of ±2 bins against the threshold's power. Open or Floor, Attack and Release on the gain per hop | `:25`, `:177-191`, `:846-892` |
| Compressor | the same detector in dB, hard knee, Attack and Release on the reduction in dB per hop, per-bin ratio curve | `:893-931` |
| Subtract | signal power averaged over ±Smoothing × 100 Hz (at most ±32 bins). A decision-directed a priori SNR with time constant 10 + 190 × Smoothing ms. Wiener gain, floor at Reduction, falls at Release, rises at once | `:936-1011` |
| Resonance | detector: ±1-bin power, smoothed over a fixed 80 ms. Envelope: the louder side's mean in dB without ±2 bins, clipped twice at +4 dB. Cut = min(Depth, excess − 4 dB). Attack and Release on the cut | `:1041-1212` |
| Reduce artifacts (on by default) | the mask smoothed across bins by [¼ ½ ¼], in every mode | `:1013-1018` |
| Listen | output `X × (1 − G)` | `:1021-1023` |
| Convolve L/R | left convolved with right per N-block. No normalisation | `:1228-1243` |

## 2. Best-sounding methods

| Area | Ours | Best-sounding known method | Measured here | Verdict |
|---|---|---|---|---|
| A bin's level in Gate and Compressor | the loudest of ±2 bins | the power summed over the main lobe, calibrated on a sine, so a tone reads the same wherever it falls between bins and however it moves (the same reasoning as Soul EQ's P6-EQ-S4) | a vibrato note reads −24.7 to −20.4 dB today, −20.3 to −20.0 summed. A steady tone half-way between bins: −2.10 dB today, 0.00 summed | **change** (S1) |
| Musical noise in Subtract | decision-directed Wiener, a weight of 0.757 per frame at 4096 at the defaults | the decision-directed rule with a weight near 0.98 per frame, as Ephraim and Malah set it; Cappé showed this is what removes musical noise [1], [2] | chirps per second after Reduce artifacts: 23 today, 1.3 at 150 ms, 0 at 300 ms. Residual noise −15.5, −17.4, −18.0 dB against the −18 dB floor | **taste** (S2): a slower SNR costs weak detail (below) |
| Weak detail in Subtract | as above | the same rule. Its known bias is that slow smoothing underestimates low SNRs [3] | 1 kHz tone at −60 dBFS in −40 dB rms noise: −6.5 dB today, −9.2 dB at 150 ms, −14.2 dB at 300 ms. At −56 dBFS: −2.3, −2.5, −2.6 dB. At −50 dBFS: −0.6 dB in all three | the price of S2; P6-FIR-7's log-MMSE is the way to lower both |
| Resonance's timing | a fixed 80 ms detector, then Attack and Release | soothe2 sets its cut by Sharpness, Selectivity and Depth and lets the timing controls decide the speed [4] | onset to 5 dB of cut: 128 ms today, 43 ms at 40 ms, 21 ms at rise 20 / fall 40. Noise cost at Depth 24 dB, worst octave: −0.02, −0.07, −0.11 dB | **change** (S3) |
| A drawn EQ curve | zero-phase per-bin gain, then Reduce artifacts' smoothing | the per-bin gain alone. For a static mask, sqrt-Hann synthesis already tapers the circular wrap | 1/6-octave −12 dB cut at 60 Hz, 4096: −3.3 dB with Reduce artifacts, −6.9 dB without. At 120 Hz: −4.9 and −8.1 dB. A drawn brickwall's unexplained part: −41.9 and −41.6 dB | **change** in EQ mode (S4) |
| What the graph shows in EQ mode | the drawn curve | the realised curve: the drawn one as the engine's bins and smoothing pass it | a 60 Hz cut drawn −12 dB is heard at −3.3 dB at the default size | **add** (S5) |
| Gate chatter on steady noise near Threshold | no hysteresis | hysteresis, or a smoothed detector | openings per bin per second, threshold 3 dB over the detector's median: 1.61 today, 1.45 with 3 dB hysteresis, 1.47 summed, 1.19 smoothed over 20 ms | **keep**. Chatter on steady noise is the nature of a per-bin gate; Floor and Release are the controls for it |
| Compressor's per-bin jitter on noise at Threshold | per-hop levels, hard knee | a knee, or the detector's power smoothed in time | per-bin swing 0.61 dB today; 0.58 summed, 0.53 summed with a 6 dB knee, 0.47 with 40 ms smoothing (which also slows Attack) | **keep** for now. S1 takes most of the gain that matters. A knee is a parameter for later |

Paragraphs:

- **S1, the detector.** The loudest of five bins was chosen so that a sine "opens or ducks as one" (`docs/fir.md` §Modes). It does that. But a sine window's main lobe drops 2.1 dB between bins, so the loudest bin depends on where the tone falls. When the tone moves within a frame, its energy spreads over more bins and the peak drops further: by 4.3 dB for a sung vibrato at 4096 points. The detector then follows the vibrato, not the level.
  - The summed detector adds the five bins' power. It is calibrated once so that a sine reads its amplitude, as today's does. It is flat to 0.3 dB through the same vibrato.
  - Steady noise reads 2.8 dB higher with it than today, because five bins' power is more than the loudest one's. Thresholds on noise-like material therefore bite 2.8 dB sooner. This is why S1 needs the DSP revision, so saved projects keep today's detector.
  - The sidechain's reach (±2 bins) doesn't change.
- **S2, the musical noise.** The time constant's floor of 7 frames changes nothing at 2048 points and below at the default Smoothing, where 7 frames is under 76.5 ms. At 4096 it's 149 ms, at 8192 299 ms.
  - Measured here only at 4096 and 1024. 8192 and above need the model run before approval, since their wider bins and smoothing change the weak-tone figures.
  - The trade-off is the one Cappé describes: the smoothing that removes the chirps also smooths, and biases low, the SNR of quiet real signal [2], [3]. The A/B decides.
  - P6-FIR-7 (log-MMSE) stays the way to get both.
- **S3, Resonance.** The 80 ms detector was chosen by the Q2.7 model, which reported up to 0.5 dB of loss on noise at 40 ms (`docs/fir.md` §Q2.7 1).
  - This port of today's code, with its two clipped passes, finds 0.07 dB at 40 ms and 0.11 dB at rise 20 / fall 40 ms, over every Sharpness, white and pink, at Depth 24 dB.
  - The C++ test 3 of Q2.7 (under 0.5 dB) decides between the two models before anything is built.
- **S4 and S5, EQ mode.** Reduce artifacts is there for masks that change: Gate's, Compressor's and Subtract's gains jump from frame to frame and from bin to bin.
  - EQ mode's mask is fixed. For a fixed mask, sqrt-Hann synthesis already tapers whatever wraps round the frame. The model's unexplained part is −42 dB for a 60 dB brickwall with or without the smoothing, and −55 to −64 dB for a narrow cut.
  - All the smoothing does there is widen the frequency resolution by a third of a bin each side.
  - The resolution itself (11.7 Hz per bin at 4096) is why narrow bass cuts need 16384 points. S5 would show that rather than leave it to be guessed.

## 3. The leaders' sound

Round 1's leaders (`../fir.md` §4: RX, Clarity Vx, soothe2/3, Trackspacer, Pro-Q 4's spectral dynamics, Bertom Denoiser Classic), plus two praised mainly for how they sound.

| Plugin | Praised for | What it does for the sound | Ours |
|---|---|---|---|
| iZotope RX Spectral De-noise | the standard [5] | algorithms of rising quality for rendering, and artifact control | S2 and P6-FIR-7 close on the musical noise. RX's top algorithms aren't documented in enough detail to compare |
| oeksound soothe2 | resonance control. Its manual says higher oversampling gives "smoother results" at high sharpness [4] | Sharpness sets how deep and narrow the cuts are. Selectivity acts "as a threshold". Delta lets you hear what's removed [4] | Resonance has Sharpness, Depth, Range and Listen. S3 makes Attack mean what it says |
| CEDAR DNS (One, 2, 8) | dialogue noise suppression. Users say others don't "come close" [6] | real time, no profile, built for live work [6] | Subtract with Adaptive is the nearest. S2 is about the residual, which is where DNS is praised |
| Soundtheory Gullfoss | tonal balance from an auditory model. Its "EQ algorithm is designed to avoid overshoots and audible ringing" [7] | a perceptual model drives a constantly moving EQ, at matched subjective level [7] | no equivalent mode. Resonance is the nearest (Tame). Noted only |

The 2025 dialogue shootout found no single denoiser best on every noise [8]. So FIR's choice of modes and sources (Learned, Adaptive, Both) stays right. The gains are in the residual (S2), not in more algorithms.

## 4. Sound mistakes

Only ones round 1 didn't list.

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| A tone's level read from its loudest bin | the level depends on where the tone falls between bins (2.1 dB) and wobbles with vibrato (4.3 dB): tremolo in Compressor, chopping in Gate | **MISTAKE** (S1) | §2, model 3 |
| A priori SNR smoothed in ms with a short constant | at large FFT sizes the per-frame weight is far below 0.98: musical noise, and the floor isn't reached (−15.5 against −18 dB) | **MISTAKE at 4096 and above**. Round 1 called Subtract's musical noise OK, measured against plain subtraction. Against clean noise it isn't | [1], [2], model 1 |
| A fixed detector slower than the Attack offered | Attack under 80 ms does nothing. Short resonances are over before the cut | **MISTAKE** (S3) | model 4 |
| A static mask smoothed as if it moved | resolution lost, nothing gained | **MISTAKE** in EQ mode (S4) | model 5 |
| The drawn curve shown, not the one heard | narrow bass cuts look done and aren't | **MISTAKE** in EQ mode (S5) | model 5 |

## 5. Proposed items

All are new-instance changes through FIR's first DSP revision (revision 1; P6-CORE-1) unless they add a parameter. Each goes through section 5 of `docs/phase6.md` (A/B, then blind ABX). Convolve L/R is untouched. S1 touches Gate and Compressor, S2 Subtract, S3 Resonance, and S4 and S5 EQ mode.

**P6-FIR-S1. Gate and Compressor read the main lobe's summed power.** Better for everyone. Priority: high (any sustained tonal source near Threshold: vocals, strings, winds). Effort: S. CPU: a running sum over five bins in place of a running max, the same per bin. No parameter.
- What changes: `measureLoudest` becomes a sum calibrated once per engine on a sine on a bin and one half-way (`:177-191`). Gate's thresholds are precomputed through the same measure (`smallestLoudestAt`, `:207`).
- What doesn't: the sidechain's reach.
- Steady noise reads 2.8 dB higher, so thresholds on noise bite sooner. The manual says so.
- A/B: a sung vocal with vibrato and a sustained violin, Compressor 4:1, Threshold 6 dB under the held notes; then Gate with Threshold a few dB under them, Floor −40. Today against S1, matched in loudness. Listen for tremolo and chopping on the held notes.
- Tests: a unit sine on a bin and half-way reads 0 ± 0.1 dB. The vibrato note of model 3 reads within 0.5 dB, its cut at 4:1 swings under 0.5 dB, and Gate at −21 dB never shuts. The "1 kHz sidechain reduces only bins near 1 kHz" test passes. Revision 0 renders as v1.7.4.

**P6-FIR-S2. Subtract's a priori SNR over at least 7 frames.** Taste (less musical noise, slightly more loss on detail at the noise floor). Priority: medium. Effort: S (a `max` on the time constant at `:950`). CPU: none. No parameter: Smoothing keeps its range and meaning, and the floor applies only where 7 frames is longer.
- A/B: tape hiss or room tone under a quiet acoustic guitar and under speech, Learn on the hiss, the defaults at 4096, today against S2, matched in loudness. Listen to the tails and pauses (twinkling against a smooth bed) and to the guitar's decays (whether they're cut short).
- Before approval: model 1 rerun at 8192 and 16384.
- Tests: model 1's white noise at the defaults, 4096: under 3 chirps per second after Reduce artifacts and the residual within 1 dB of Reduction. The −50 dBFS tone within 0.1 dB of today. 1024 and 2048 at the default Smoothing bit-exact with today. Revision 0 as v1.7.4.

**P6-FIR-S3. Resonance's detector rises in 20 ms and falls in 40 ms.** Better for everyone. Priority: medium. Effort: S (two coefficients for the one at `:1124`; rise when the ±1-bin power is above the state). CPU: none. No parameter. Attack and Release then set the speed, as their labels say.
- A/B: a snare with a ringing tone, the Harsh Vocal preset on a sibilant vocal, and Resonance Tamer on an acoustic guitar. Today against S3. Listen for the ring's first 100 ms and for dips after each sibilant.
- Tests: model 4's tone reaches 5 dB of cut within 30 ms and is under 1 dB within 160 ms of its end. Q2.7's tests 2 to 5 pass unchanged, test 3 (broadband under 0.5 dB) included. Revision 0 as v1.7.4.

**P6-FIR-S4. EQ mode without Reduce artifacts' smoothing.** Better for everyone. Priority: low. Effort: S (skip `:1013-1018` when the mode is EQ). CPU: a little less. No parameter. Reduce artifacts stays for the modes whose masks move, and greys in EQ mode with a tooltip, which is a UI change, to be approved with S5.
- A/B: a mix with a drawn 1/6-octave −12 dB cut at 80 Hz (a boomy room note), and a drawn brickwall at 18 kHz, at 4096 and 16384. Today against S4.
- Tests: model 5's 60 Hz cut realises −6.9 ± 0.3 dB at 4096. The unexplained part of the brickwall stays under −40 dB. Revision 0 as v1.7.4.

**P6-FIR-S5. EQ mode draws the realised curve.** Better for everyone. Priority: low. Effort: S (the curve, sampled at the engine's bins, convolved with the analysis-synthesis kernel and Reduce artifacts' if it's on, drawn in the display's resolution). CPU: none on the audio thread. Needs approval: a second line on the graph, the drawn curve stays editable.
- A/B: none. It's a display change. The check is that the realised line meets model 5's figures at 1024, 4096 and 16384.

**Changes to round 1's items from the sound view.**
- FIR-7 (log-MMSE, offline quality): stays in step 6. Its model should be compared with S2's 150 ms, not with today's, on model 1's weak tones. The point of log-MMSE here is to keep S2's quiet residual without its −9.2 dB on the −60 dBFS tone.
- FIR-8 (zero-latency Resonance): the detector's lag is all its delay, so S3 comes first and FIR-8's model should use S3's detector.
- FIR-1, 2, 3 and 5: rounding or latency only, no sound. Unchanged.
- Round 1's §5 row "Musical noise from plain spectral subtraction: OK" stays true against plain subtraction. §4 adds the large-size case.

## 7. The user's review (8 December 2026)

All five approved: S1 (summed detector), S2 (a priori SNR over at least 7 frames, with model 1 rerun at 8192 and 16384 in its design note), S3 (Resonance detector rising in 20 ms and falling in 40 ms), S4 (no Reduce artifacts smoothing in EQ mode, the option greyed there) and S5 (the realised curve drawn). Each gets its design note first, with a mockup for S4's and S5's UI; the sound changes go through section 5's A/B and ABX.

## 6. Sources

1. Y. Ephraim, D. Malah, "Speech enhancement using a minimum mean-square error short-time spectral amplitude estimator", IEEE TASSP 32(6), 1984 (round 1's [7]); the weight 0.98, as cited in Marzinzik's thesis ("both Ephraim and Malah (1984) and Cappé (1994) set the parameter α to 0.98"): https://d-nb.info/960643990/34
2. O. Cappé, "Elimination of the musical noise phenomenon with the Ephraim and Malah noise suppressor", IEEE TSAP 2(2), 1994 ("On the basis of simulations, the parameter α was set by the authors to about 0.98"; α trades the smoothing that removes musical noise against distortion of transients): https://www.di.ens.fr/olivier.cappe/Publications/Self-archive/ephma94.pdf
3. C. Plapous, C. Marro, P. Scalart, "Noise reduction using reliable a posteriori signal-to-noise ratio features", EUSIPCO 2006 ("The well-known decision-directed approach drastically limits the level of musical noise but the estimated a priori SNR is biased"): https://www.eurasip.org/Proceedings/Eusipco/Eusipco2006/papers/1568981573.pdf ; I. Cohen, "On the decision-directed estimation approach of Ephraim and Malah", ICASSP 2004: https://israelcohen.com/wp-content/uploads/2018/05/icassp04.pdf
4. oeksound, soothe2 user manual (Sharpness: "Higher sharpness results in deeper and narrower cuts"; Selectivity "acts as a threshold"; Oversample: "smoother results when using high sharpness values"; Delta): https://oeksound.com/manuals/soothe2/
5. Round 1's [9], [14]: https://musicproductionwiki.com/articles/best-noise-reduction-plugins ; https://s3.amazonaws.com/izotopedownloads/docs/rx9/en/spectral-de-noise/index.html
6. Gearspace, "2024 Dialogue Noise Removal?" ("it doesn't come close to Cedar DNS"): https://gearspace.com/threads/2024-dialogue-noise-removal.1424740/page-3 ; CEDAR Audio, DNS products: https://cedaraudio.com/
7. Sound On Sound, Soundtheory Gullfoss review ("The EQ algorithm is designed to avoid overshoots and audible ringing"; output matched to the input's subjective level): https://www.soundonsound.com/reviews/soundtheory-gullfoss
8. Production Expert, "Dialogue Noise Reduction Shootout 2025: The Results" (no single plugin best on every test): https://www.production-expert.com/production-expert-1/dialogue-noise-reduction-shootout-2025-the-results
