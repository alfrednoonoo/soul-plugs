# Soul Harmony: Phase 6 DSP review

Reviewed 29 November 2026 against `plugins/harmony/src/HarmonyDsp.cpp` and `.h` (the whole engine), `HarmonyProcessor.cpp`, `docs/harmony.md` (with its "As built") and `docs/research/harmony-survey.md`, which this note builds on and does not repeat. CPU figures are from `docs/harmony.md` "As built" (run 46204115341): defaults 1.59 x Soul Comp on Windows and on the Mac; Quality High + Snap 2.15 x and 2.30 x; Low range + High + Snap 2.95 x and 3.35 x. The detector alone (Normal) is about 0.6 x Comp.

## 1. What ours does

All of it runs per sample, inside one loop (`HarmonyDsp::process`, `HarmonyDsp.cpp:1392-1623`), on an analysis clock `n`; the output for time `n - latency` is produced at `n`.

| # | Block | Where | Cost, latency |
|---|---|---|---|
| 1 | Parameter read: `readTargets()` looks up about 30 parameters by string ID every block | `HarmonyProcessor.cpp:265-313` | per block, small |
| 2 | Input ring: left, right and mono sum written per sample | `HarmonyDsp.cpp:449-455` | trivial |
| 3 | Decimation for the detector (Quality Normal): windowed-sinc FIR, 32 d + 1 taps, Blackman, cut-off 0.45 of the new Nyquist, symmetric taps paired, four float accumulators, computed only at the decimated rate | `HarmonyDsp.cpp:298-320`, `457-511` | about 0.08 x Comp; 16 d samples delay, inside the latency |
| 4 | Detector, every 2 ms hop: window of two periods of the range's lowest note, level gate at -50 dBFS, mean removed, autocorrelation by a real FFT of size `window + lagCount` (no wrap at the lags read), NSDF with a running-energy prefix sum, McLeod's peak choice (first key maximum above 0.9 x the highest), parabolic refinement, clarity threshold from Sensitivity | `HarmonyDsp.cpp:534-683` | about 0.55 x Comp at Normal; 1.1 x at High |
| 5 | Voicing hysteresis (two frames agree), octave guard (jump > 9 st must hold 3 frames), median of three | `HarmonyDsp.cpp:685-765` | per hop, trivial |
| 6 | Centre: 200 ms running mean of the pitch; Scale chooser with 20-cent hysteresis; per-voice target; Glide one-pole on the hop clock; vibrato and Humanize drift; Snap offset | `HarmonyDsp.cpp:767-891`, `916-930` | per hop |
| 7 | Run detection on the per-sample voicing | `HarmonyDsp.cpp:1006-1034` | per sample, one division |
| 8 | Pitch marks: largest sample (fixed sign per run) within +-1/4 period of one period on, refined by a parabola to a fraction of a sample | `HarmonyDsp.cpp:1036-1180` | per period |
| 9 | Four TD-PSOLA shifters (three voices and Snap): synthesis position counted in input cycles, grain of the nearest analysis mark, two periods long, Hann (by rotation, not per-sample `cos`), read with **linear** interpolation, power-normalised by sqrt(g / ratio), overlap-added into a ring | `HarmonyDsp.cpp:1184-1337`, `440-447` | the largest share of the remaining ~1 x Comp |
| 10 | Output: voiced/unvoiced 10 ms crossfade to the Breaths path, MIDI active envelope, Level, Lag + Humanize timing as a linear-interpolated fractional delay, Pan (constant power, trig only when Pan moves), Low cut and High cut (TPT SVF, coefficients every 16 samples while moving), Wet, Dry (or the Snap shifter on the lead), Output, soft bypass, reconfigure fade | `HarmonyDsp.cpp:1491-1619` | per sample |

Latency: two periods of the range's lowest note plus one hop: 35.3, 27.0, 15.3 ms (Low, Mid, High), `HarmonyDsp.cpp:81-85`; reported from `HarmonyProcessor.cpp:315-319` and the Dry path is the delayed input.

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| Pitch detector | McLeod NSDF by FFT, 0.9 x peak rule | Autocorrelation or YIN | YIN / MPM for real time; pYIN (HMM over YIN candidates) for voicing offline; CREPE-style networks most accurate but far heavier | best for real time at this cost | [McLeod 2005], [de Cheveigné 2002], [Mauch 2014], [Kim 2018] |
| Detector rate | decimated to 16-24 kHz (Normal) | full rate | decimate to 8-16 kHz for the lag search, refine at full rate | fine | [McLeod 2005] |
| Autocorrelation FFT | real FFT of `window + lagCount`, zero padded | 2 x window complex FFT | real FFT of minimal non-wrapping size | best | `HarmonyDsp.cpp:288-294` |
| Voicing | clarity threshold + 2-frame hysteresis + level gate | clarity or periodicity threshold | HMM voicing (pYIN) | fine (pYIN needs look-ahead we don't have) | [Mauch 2014] |
| Octave errors | McLeod 0.9 rule, 9-st guard, median of 3 | median filter | the same plus a tracking cost (Viterbi) | fine | [McLeod 2005], [Mauch 2014] |
| Pitch marks | signed peak picking within +-T/4, sub-sample parabola | peak picking or GCI detection | glottal closure instants (DYPSA, SEDREAMS) | fine for singing; GCI methods cost more and need LPC | [Moulines 1990], [Naylor 2007] |
| Shifter | TD-PSOLA, 2-period Hann grains | TD-PSOLA (harmonizers), phase vocoder (general shifters) | for monophonic voice TD-PSOLA is still the reference for quality per CPU; PV with phase locking for polyphonic | best for the task | [Moulines 1990], [Laroche 1999] |
| Grain read | linear interpolation | linear or cubic | 4-point cubic (Hermite or Lagrange), or windowed sinc | **should change** | [Niemitalo], [Laroche 1999] |
| Formant shift | resample each grain by 2^(-F/12) | grain resampling (PSOLA), envelope warping (PV) | spectral envelope by "true envelope" cepstrum or LPC, then warp | fine at small shifts; worse at large ones (see 4) | [Röbel 2005], [Valbret 1992] |
| Unvoiced | delayed input scaled by Breaths, 10 ms crossfade | pass-through | pass-through or noise-excited envelope | best (simple and clean) | [harmony-survey.md] |
| Lag / Humanize delay | linear fractional delay on the hop clock | linear or allpass | linear is fine for slowly moving delays (5-50 ms) | fine | |
| Filters | TPT SVF, recalculated every 16 samples while moving | biquad | TPT SVF | best | [Simper] |

**Grain read (should change).** Every grain sample is read at a fractional position (`HarmonyDsp.cpp:1310-1331` through `inputAt`, `440-447`), even with Keep formants on and Formant 0, because the analysis marks are fractional (`HarmonyDsp.cpp:1128-1140`). Linear interpolation is a two-tap lowpass whose response at a half-sample offset is cos(pi f / fs): -1.25 dB at 8 kHz and -3 dB at 12 kHz at 48 kHz, varying grain to grain with the fraction, so it also adds a small noise-like modulation of the top octave. The design note says "cubic interpolation" (`docs/harmony.md:39`) but the code and the model (`harmony-model.py:339`, `np.interp`) are linear: the note and the build disagree. A 4-point Hermite read costs about two more multiply-adds per tap pair and keeps the top octave within 0.5 dB to 12 kHz. Changes output.

## 3. Performance

| # | Hot spot | path:line | Estimated gain | Exactness |
|---|---|---|---|---|
| H1 | Per-sample divisions to find the hop: `roundHalfEven((double) outputTime / hop)` in the output stage and `roundHalfEven((double) scanPos / hop)` in the voicing scan, each a double divide, `floor` and compares | `HarmonyDsp.cpp:1493`, `1011` | 1-3 % of the plugin; replace by counters that step at hop boundaries (the hop clock already does this, `1474-1479`) | bit-exact (same integer results) |
| H2 | `inputAt` calls `inputSample` twice, each with a range check, plus `floor`, for every grain sample; 3 voices x about 2 overlapping grains x (1 or 2 channels), and Snap | `HarmonyDsp.cpp:432-447`, `1318-1331` | 5-10 %; check the grain's source range once per grain (already partly done at `1318`), then read the ring with a mask | bit-exact |
| H3 | High quality at high sample rates: the detector runs at the full rate, so its window and FFT grow with the rate and its hops per second too; cost grows with the square of the rate. Low range at 384 kHz: window 12 800, FFT 32 768 every 768 samples | `HarmonyDsp.cpp:87-98`, `221-235`, `281-294` | at 192-384 kHz, several x on High; cap High's detector rate at 48 kHz (decimate by rate / 48 k) | changes output, only for High above 48 kHz |
| H4 | `readTargets()` looks up ~30 parameters by string every block (APVTS map lookup, string compares) | `HarmonyProcessor.cpp:255-258`, `265-313` | small (per block); cache the pointers as the voice parameters already are (`HarmonyProcessor.h:47-49`) | bit-exact |
| H5 | 17 `Smoother::next()` calls per sample, most settled; each tests `current != target` | `HarmonyDsp.cpp:1492-1603` | under 1 % | bit-exact |
| H6 | Fully bypassed, the whole engine still runs (needed so un-bypass is clean) | `HarmonyDsp.cpp:1601-1616` | none worth taking | n.a. |

No per-sample transcendental calls remain in the hot path: the Hann window is rotated (`1300-1316`), pan trig runs only when Pan moves (`1567-1573`), filter `tan` every 16 samples only while moving (`1504-1510`), Breaths `pow` once per block (`1433`). No virtual calls in inner loops. Denormals: `ScopedNoDenormals` at `HarmonyProcessor.cpp:347`; the SVFs and accumulators are the only recursive state. The detector works in double (`segment`, `prefix`, `nsdfValues`), which the prefix sum needs for accuracy; it's per hop, not per sample.

## 4. The leaders

Who leads: the 2026 round-ups cited in the survey (pluginerds, Antares blog, Piruz Labs) list the same names; they are used only to pick the leaders.

### Paid

| Plugin | Why it counts | What sets it apart | How (documented / inferred) | Ours |
|---|---|---|---|---|
| **Antares Harmony Engine Evo** | the long-standing harmony plugin of the Auto-Tune maker, in every round-up ([Antares blog]) | 4 voices; "Throat Modeling" per voice; Choir (each voice x 2, 4, 8); MIDI Omni and one MIDI channel per voice; Freeze of pitch and formant; 5 separate outputs ([KVR news]) | documented: "a physical model of the human vocal tract" per voice; detection by Antares' "Evo" technology. The method is not public; inferred to be an LPC-style source-filter model | **worse** on character (one global Formant, no vocal-tract model); **missing** Choir, Freeze, per-voice MIDI channels, separate outputs. Equal on scale/MIDI/humanize/vibrato |
| **Waves Harmony** | Waves' harmonizer (2022), heavily promoted with artist presets ([Waves]) | up to 8 voices; Automatic (chord presets), MIDI, Graphic (drawn) modes; per-voice formant, delay, filter, modulation | documented features only; engine not published | **missing** per-voice formant (decision 6A chose one knob) and per-voice filter; others covered or declined in the survey |
| **iZotope Nectar 4 (Voices)** | part of the best-known vocal suite ([Nectar 4 help]) | Voices matrix of styles, MIDI mode, Variation in time and pitch, Auto-Level of the voices | documented controls; algorithm not published | equal (Humanize, Lag); **missing** auto-levelling the voices to the lead |
| **Eventide H910 / Quadravox** | the original Harmonizer, still sold as a plugin ([Eventide H910]) | the hardware's delay-line splice ("the glitch is back"), feedback, envelope-follower pitch | documented: "the pitch change splicing method is the same as the hardware's" ([H910 guide]); a continuously varying delay over ~30 ms | ours is better for clean vocal harmony (pitch-synchronous, no splice glitch); the splice character is an effect we don't aim for |
| **FL Studio Pitcher** (stock) | the harmonizer shipped in FL Studio | 4 MIDI-driven voices, Formant preservation switch, Gender (formant) control, Stereo spread ([Pitcher manual]) | documented controls | equal; ours adds Scale mode and Snap |

### Free

| Plugin | Why it counts | What sets it apart | How | Ours |
|---|---|---|---|---|
| **Auburn Sounds Graillon 3 (free edition)** | one of the most downloaded free vocal plugins; free edition has the pitch shifter | three engines (G2, G3, I1), formant shift with "formant contour" scaled 0-100 %, "Snap Min" to keep vibrato ([Graillon 3 blog]) | documented: G3 has "better and faster pitch detection, with some stickyness"; I1 uses a different shifter "about 7x slower". Algorithms not published | equal on vibrato keeping (our centre and `p - c`); Graillon's detector "stickyness" is the same idea as our hysteresis |
| **Aegean Pitchproof** | the free harmonizer most round-ups name ([Pitchproof specs]) | classic pedal-style interval shifting, "works best with monophonic signals" | documented as a simple shifter | ours is better (scale, MIDI, formants) |
| **MeldaProduction MAutoPitch** | free, widely listed | correction with formant shift and stereo width | documented features | equal on Snap; no harmony there |
| **Kilohearts Pitch Shifter** (free snap-in) | free, in many chains | simple, low-latency shifter | inferred delay-line based | n.a. (not a harmonizer) |
| Celemony Melodyne (reference, offline) | the reference for pitch editing | note objects, formant per note, offline analysis of the whole file | documented as non-real-time analysis | n.a. (offline); it sets the quality bar for formants at large shifts |

Conclusions: our real-time engine choice matches the category. The two places where leaders are documented to do more are (a) vocal character at large intervals (Antares' throat model; Waves' and Pitcher's per-voice formant/gender) and (b) ensemble size (Antares' Choir, Waves' 8 voices). Both were already weighed in the survey (decisions 4 and 6); Phase 6 only re-proposes the cheap parts.

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Octave errors from picking the highest autocorrelation peak | wrong voice an octave off | OK: McLeod 0.9 rule `HarmonyDsp.cpp:663-673`, guard `712-732`, median `737-760` | [McLeod 2005] |
| Detecting on a decimated signal without an anti-alias filter | aliased partials make false peaks | OK: Blackman sinc `298-320` | |
| Biased lag from unnormalised autocorrelation (taper with lag) | flat notes, octave-down errors | OK: NSDF with m(tau) `617-621` | [McLeod 2005] |
| Integer pitch marks | jitter of several cents | OK: parabola refinement `1128-1140` | `docs/harmony.md:32` |
| Marks jumping between positive and negative peaks | rough, buzzy voices | OK: sign fixed per run `1090-1099` | |
| Grain length not tied to the period | phasiness or echo | OK: two periods `1247-1262` | [Moulines 1990] |
| Loudness changing with the ratio | voices louder up, quieter down | OK: sqrt(g / ratio) `1297` | |
| Shifting breaths and consonants | robotic "s" and breath noise | OK: unvoiced pass-through, crossfaded `1496`, `1529-1535` | survey row 16 |
| Linear interpolation for grain reads | top-octave loss and grain-to-grain HF modulation | **MISTAKE** `HarmonyDsp.cpp:440-447`, used at `1325-1330`; the note says cubic (`docs/harmony.md:39`) | [Niemitalo] |
| Hop or results depending on block size | renders differ by buffer size | OK: analysis clock, hop clock `1474-1479`; Lag on the hop clock `1422-1431` | `docs/harmony.md` As built |
| Latency not updated when it changes | misaligned dry and wet | OK: `HarmonyProcessor.cpp:315-319`, `362` | |
| Clicks when range or quality changes | discontinuity | OK: fade, reset, fade in `1448-1462` | |
| Bypassed output faded by a reconfiguration | with Bypass on, changing Range still dips the bypassed audio for ~10 ms plus the latency | **MISTAKE** (minor): `channels[c][i] = out * switchAmount` applies to the bypass mix too, `HarmonyDsp.cpp:1615-1618` | |
| MIDI events dropped in a block with 0 samples, or past its end | stuck or missed notes in some hosts | **MISTAKE** (minor): events are read only inside the sample loop `1439-1445`; a 0-sample block, or events at `samplePosition >= numSamples`, are never applied | [JUCE forum: zero-length blocks] |
| Sustain pedal (CC 64) ignored in MIDI mode | voices stop when the player lifts the key with the pedal down | not handled: `handleMidi` `1341-1366` (feature gap, not a bug) | |
| Tail not reported | hosts may cut the Lag/Humanize tail at render end | `getTailLengthSeconds` is 0 (`FancyProcessor.h:40`); after the input stops the voices continue up to 50 ms Lag + 10 ms Humanize past the latency | |
| Allocation on the audio thread | glitches | OK: all buffers sized in `prepare` `195-267`; MIDI list on the stack | |
| Detector cost exploding at high rates | CPU spikes at 192-384 kHz | partly: Normal decimates; **High** runs at the full rate (H3) | |
| Stereo input with opposite polarity cancelling in the mono sum | detector deaf | n.a. for vocals; the note says the detector uses the mono sum | |

## 6. Proposed Phase 6 items

**P6-HARMONY-1: Cubic (Hermite) grain reads.** Quality / correctness. Priority high. Effort S. **Changes output** (old linear path kept for saved projects by `stateVersion`). No approval needed for parameters or layout. Gain: top octave within 0.5 dB to 12 kHz instead of -3 dB at worst; removes grain-to-grain HF modulation; makes code match the design note. Cost about +0.05 x Comp. Test: Fixed 0, Keep formants on, white-noise-excited vowel at 220 Hz; ratio of output to input spectrum 8-12 kHz within 0.5 dB; old path bit-identical for an old state.

*Step 5* (it changes the sound).

**P6-HARMONY-2: Exact speed-ups (H1, H2, H4).** Performance. Priority high. Effort S. **Bit-exact.** No approval. Gain: an estimated 8-15 % of the plugin's CPU (about 0.15-0.25 x Comp at defaults). Test: the existing bit-identical render tests at every block size; bench five runs, median.

*As built* (1 December 2026, every project), in part: a grain's source is already checked to lie from 0 to below the newest sample, so its two ring reads skip their range checks (`inputAtInRange`: the cast for the floor, two masked reads, the same arithmetic). Left for later: H1 (counters in place of the per-sample hop divisions) and H4 (cached parameter pointers, a per-block saving). Test: the existing Harmony render tests, identical.

**P6-HARMONY-3: Cap Quality High's detector at 48 kHz.** Performance. Priority medium. Effort S. **Changes output** at 88.2 kHz and above with High only (old path by `stateVersion`). Gain: at 96 kHz High about 2-4 x less detector CPU, at 192-384 kHz much more; removes the CPU spike risk. Test: detector tests 1 at 96 and 192 kHz within 0.2 cents; bench at 96 kHz.

*Step 5* (it changes the sound at 88.2 kHz and above).

**P6-HARMONY-4: Bypass not faded by a reconfiguration.** Correctness. Priority low. Effort S. **Bit-exact** when not bypassed; changes only the bypassed output during a Range/Quality/Input change. Test: Bypass on, switch Range: output equals the input delayed by the (old then new) latency, no dip beyond the latency change itself.

*As built* (1 December 2026, Harmony's **revision 1**, `HarmonyDsp::latestDspRevision`): a reconfiguration's 10 ms fade scales the processed signal before the bypass mix, so a bypassed track doesn't dip; not bypassed, the output is the same to the bit. Test: `tests/HarmonyP6Tests.cpp`: a Range change not bypassed is v1.7.4's to the bit; bypassed, the quietest 5 ms after it is no quieter at revision 1.

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): Bypass on, Lead voice range switching Mid and High every 3 s: **may be heard** on all eight; whole clip −21.8 to −51.7 dB, worst window −11.3 to −40.5 dB, levels within 0.06 dB. The difference is the old engine's fade dipping the bypassed signal at each switch, the fault this item removes. Latency 1190 samples on both. Steps 2 and 3 (`difference.wav`, then ABX) are the user's.

*A/B steps 2 and 3* (6 December 2026, the user, Lacinato ABX, `old.wav` against `new-matched.wav`, 16 trials, 12 or more right = heard): the bass: **16/16, heard** (p < 0.0001). Preference: one blind shootout, the old one, which the user confirmed as the choice (6 December 2026: the blind test made them surer, though one trial isn't the rule's 16). **Taken out of revision 1**: Harmony's `latestDspRevision` is 0 again, its revision-1 branch and test removed, so new instances keep v1.7.4's sound. Not a step-6 choice for now.

**P6-HARMONY-5: Apply MIDI in 0-sample blocks and past the block end.** Correctness. Priority low. Effort S. Bit-exact for normal hosts. Test: a 0-sample block carrying a note-on, then audio: the voice sounds.

*As built* (1 December 2026, every project): MIDI events left after a block's samples (a block with no samples, or events timed past its end) are applied at its end instead of being dropped. Test: a note-on in a 0-sample block renders exactly as one at the next block's first sample, and a note-off timed past a block's end as one at the next block's start.

**P6-HARMONY-6: Report the tail.** Correctness. Priority low. Effort S. Bit-exact. `getTailLengthSeconds` = (maxLag x 1.2 + Humanize timing) / 1000, about 0.07 s. Test: host harness reads it.

*As built* (1 December 2026): `HarmonyProcessor::getTailLengthSeconds` is (50 x 1.2 + 10) ms = 0.07 s, the voices' longest lag. Audio unchanged. Test: `tests/HarmonyP6Tests.cpp` reads it.

**P6-HARMONY-7: Sustain pedal in MIDI mode.** Feature. Priority low. Effort S. Bit-exact for projects without CC 64. Test: note on, pedal down, note off: voice holds until pedal up.

*Deferred* (a feature; step 6).

**P6-HARMONY-8: Per-voice formant offset (drawer).** Feature. Priority low. Effort M. Bit-exact at its default 0. **Needs approval: parameters** (three new, appended) **and layout** (drawer). Answers Waves Harmony and Pitcher's per-voice character, which decision 6A deferred. Test: formant factor test 2 per voice.

*Deferred to step 6* (parameter and layout).

**P6-HARMONY-9: Spectral-envelope engine for large shifts (later).** Quality. Priority low. Effort L. Changes output (new option). Needs approval (parameter). True-envelope or LPC envelope, divided out before PSOLA and re-applied after, so +-12 st keeps vowels as well as +-4. Test: the model's formant-factor test at +-12 st within 3 % (today's target is 8 %).

*Deferred to step 6* (parameter).

Not proposed: replacing MPM by pYIN or a neural detector (pYIN needs look-ahead beyond our latency; CREPE-class models cost far more than the whole plugin); a phase-vocoder shifter (worse on a single voice, more latency).

## 7. Sources

- [McLeod 2005] P. McLeod, G. Wyvill, "A smarter way to find pitch", ICMC 2005. https://www.cs.otago.ac.nz/research/publications/oucs-2008-03.pdf
- [de Cheveigné 2002] A. de Cheveigné, H. Kawahara, "YIN, a fundamental frequency estimator for speech and music", JASA 111(4). http://audition.ens.fr/adc/pdf/2002_JASA_YIN.pdf
- [Mauch 2014] M. Mauch, S. Dixon, "pYIN: a fundamental frequency estimator using probabilistic threshold distributions", ICASSP 2014. https://www.eecs.qmul.ac.uk/~simond/pub/2014/MauchDixon-PYIN-ICASSP2014.pdf
- [Kim 2018] J. W. Kim et al., "CREPE: a convolutional representation for pitch estimation", ICASSP 2018. https://arxiv.org/abs/1802.06182
- [Moulines 1990] E. Moulines, F. Charpentier, "Pitch-synchronous waveform processing techniques for text-to-speech synthesis using diphones", Speech Communication 9. https://doi.org/10.1016/0167-6393(90)90021-Z
- [Valbret 1992] H. Valbret, E. Moulines, J. P. Tubach, "Voice transformation using PSOLA technique", Speech Communication 11. https://doi.org/10.1016/0167-6393(92)90034-Z
- [Laroche 1999] J. Laroche, M. Dolson, "New phase-vocoder techniques for real-time pitch shifting, chorusing, harmonizing", JAES 47(11). https://www.aes.org/e-lib/browse.cfm?elib=12095
- [Röbel 2005] A. Röbel, X. Rodet, "Efficient spectral envelope estimation and its application to pitch shifting and envelope preservation", DAFx 2005. https://www.dafx.de/paper-archive/2005/P_030.pdf
- [Naylor 2007] P. Naylor et al., "Estimation of glottal closure instants in voiced speech using the DYPSA algorithm", IEEE TASLP 15(1). https://doi.org/10.1109/TASL.2006.876878
- [Niemitalo] O. Niemitalo, "Polynomial interpolators for high-quality resampling of oversampled audio". http://yehar.com/blog/wp-content/uploads/2009/08/deip.pdf
- [Simper] A. Simper, "Linear trapezoidal integrated SVF". https://cytomic.com/files/dsp/SvfLinearTrapOptimised2.pdf
- [KVR news] Antares Harmony Engine Evo release. https://www.kvraudio.com/news/antares_audio_technologies_releases_harmony_engine_evo_vocal_modeling_harmony_generator_12058
- [Antares blog] https://www.antarestech.com/blog/best-vocal-harmonization-plugins-2026
- [Waves] https://www.waves.com/plugins/waves-harmony
- [Nectar 4 help] https://www.bhphotovideo.com/lit_files/1073199.pdf
- [Eventide H910] https://www.eventideaudio.com/plug-ins/h910-harmonizer/ ; [H910 guide] https://downloads.eventide.com/audio/manuals/plug-ins/H910+Single+and+Dual+Harmonizer+User+Guide.pdf
- [Pitcher manual] https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Pitcher.htm
- [Graillon 3 blog] https://www.auburnsounds.com/blog/Introducing-Graillon-3.html
- [Pitchproof specs] https://aegeanmusic.com/pitchproof-specs
- [JUCE forum: zero-length blocks] processBlock may be called with 0 samples to deliver MIDI or parameter changes, e.g. https://forum.juce.com/t/processblock-with-zero-samples/
- Round-ups used only to pick leaders: https://pluginerds.com/6-best-harmonizer-plugins/ , https://piruzlabs.com/guides/best-vocal-harmonizer-plugins
