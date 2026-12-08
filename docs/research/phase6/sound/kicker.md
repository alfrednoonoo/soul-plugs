# Soul Kicker: Phase 6 sound review

Round 2 of Phase 6 (`../BRIEF.md`, "Round 2"): sound first, then performance and efficiency. Round 1 (`../kicker.md`) is reused for CPU, the hot spots and the list of leaders. Its items are referred to by number. Revision 1 holds P6-CORE-6 only (the ceiling). KICKER-1, 3 and 5 were left for step 5 and KICKER-6 for step 6. Notes only: nothing here is approved or built.

The four findings that matter most:

1. **On a pitch-falling kick, the sub plays the wrong pitch for the first 30 ms of each hit** (§2, P6-KICKER-S1). The tracker keeps the period and the trend it measured on the previous hit's tail (`SubGenerator.h:150-160`). Each new hit therefore starts its sub at the tail's pitch: 25 Hz, where the kick at 110-120 Hz wants 55-60. The trend then overshoots the other way (62 Hz at 25-30 ms, where 38-40 is right). On the reference kick that Auto gain uses (120 Hz falling to 50), the sub is a median 818 cents off over 5-40 ms, and 1353 at worst. Forgetting the old pitch at each new hit brings this to 193-370 cents.
2. **At 120-160 BPM, the sub's polarity against each hit depends on the previous tail** (§2, S1). The divider's count runs on through the tail (`:177`), so which half of the sub cycle meets a new kick is left to chance. At 160 BPM it alternates hit by hit. At 120 BPM, kick plus sub varies by 1.4 dB in its first 60 ms from one hit to the next. Restarting the count at each hit gives 0.01 dB.
3. **Round 1's fix for the sub's envelope ripple (P6-KICKER-1) only works on a steady tone** (§5). A hold that restarts only when the level rises never restarts on a decaying 808, since each peak is lower than the last. The sub's distortion goes from −31.4 to only −35.1 dB at 55 Hz. Holding the band's peak over a 25 ms window works on both: −126 dB steady, −75.8 dB on the 808 (−71.3 at 45 Hz).
4. **A zero-latency tracker can't follow a kick's first cycle; a short lookahead can** (§2, S2, taste). Today the sub's first 10 ms are 17 dB under an ideal sub's. With 10 ms of lookahead they are 4 dB under, and with 20 ms 1.6 dB over. SubCulture defaults to 46 ms of lookahead, and its zero-latency mode gives up pitch tracking.

Python checks are in `kicker-sound-model.py`, beside this file. They are line-by-line ports of `SubGenerator` (tracker, envelope, gate, oscillator, filters), Boost's SVF band-pass and 15 Hz high-pass, Sub length's fade, `KickerDucker`, and Auto gain's measurement on its own reference kick, all at 48 kHz. The "ideal sub" is a sine at half the source's own phase from the hit, scaled by the source's level and passed through the same Sub low-pass and 15 Hz high-pass. It is what a perfect zero-delay tracker would play.

## 1. What shapes the sound

In signal order. Paths are `plugins/kicker/src/` unless named. Round 1 §1 has the full block list with costs.

| Block | What it does to the sound | Code |
|---|---|---|
| Boost band-pass | a constant-peak TPT SVF at Freq (×Wet) added to the dry: a peaking EQ, minimum phase, rings for Q/(πf) | `KickerDsp.h:218`, `:223` |
| Wet 15 Hz high-pass | a subsonic guard on the added path. Its phase lead thins the sum at low Freq | `:218`, `docs/kicker.md` "Latency and phase" |
| Sub detector | the band below Cutoff (4th-order low-pass), with a 20 Hz high-pass | `SubGenerator.h:79-81` |
| Sub level | peak envelope of the band, 1 ms up and 30 ms down, multiplying the sine | `:84`, `:109` |
| Sub pitch and phase | interpolated zero crossings with 10 % hysteresis; the period from the last two crossings, with a trend clamped to 0.77-1.3; corrections spread over a period; a count across crossings for the octave | `:121-188` |
| Sub gate | opens above Sensitivity on a crossing, 5 ms fade | `:89-93`, `:167-174` |
| Sub filters | 4th-order low-pass at Sub low-pass, 15 Hz high-pass | `:112-114` |
| Sub length | a 20 ms fade of 60 dB, exponential, after the generator's filters | `KickerDsp.h:245-272`, `:318` |
| Make-room, Polarity | a 12 dB/oct high-pass on the source; a sign on the sub | `:349-352`, `:327-331` |
| Duck | the key's peak to a wanted duck (−24 to −12 dBFS), 1 ms attack and Release in dB, on the whole output | `KickerDucker.h:45-79` |
| Soft clip | linear to 0.7, a `tanh` knee to 1.0, at the base rate or 2x/4x | `KickerDsp.h:159-168` |
| Auto gain | a fixed trim by the RMS change on a reference kick | `KickerProcessor.cpp:594-639` |

## 2. Best-sounding methods

CPU is given against Soul Comp at its defaults (48 kHz, 128 samples). On that scale Kicker is 0.26x in Boost and 0.70x in Sub (`docs/measurements/kicker-sub.txt`).

| Block | Ours | Method judged best for sound | Why (who says so) | CPU against ours | Verdict | Source |
|---|---|---|---|---|---|---|
| Sub pitch at a new hit | the previous hit's period and trend carry over: median 818 cents off over 5-40 ms | each hit tracked from its own crossings; Plinth limits its locked steering to 10° a cycle but allows 80° while a note fades in | the punch is the first cycles | none | **should change** (S1) | [4], model |
| Sub polarity at a new hit | the divider's count runs across hits: chance polarity, hit-to-hit level spread 1.4 dB at 120 BPM | a phase locked to each note's start: the dbx 120 / divider relation "held without the jumps" | consistency hit to hit | none | **should change** (S1) | [4], model |
| Sub onset | zero latency: the first 10 ms are 17 dB under an ideal sub's | lookahead: SubCulture's Lookahead "gives the tracker a head start" (46 ms by default) | a sub that starts with the hit | a delay line; latency 10-20 ms | **taste** (S2) | [3], model |
| Sub level | peak envelope with a 30 ms release, rippling at twice the source | Plinth: level rising in 5 ms and falling over 80 ms; a peak over a window | ripple is distortion of a sine | about 2-4 % of the Sub engine | **should change**: round 1's KICKER-1, with a window (§5) | [4], model |
| Sub length's fade | exponential in dB, after the band-limit: −44 dB above 200 Hz | a raised cosine, or the fade before the Sub low-pass: −67 / −66 dB (no fade: −68) | a fade shouldn't add a thump | none (less than the `pow`) | **should change**, low (S4) | model |
| Boost over time | static: the kick's tail gets more than its hit (+2.0 dB from 150 ms on at the defaults, against +1.0 dB in the first 100 ms; Safe Boom +5.0 against +1.8) | bx_boom: the low boost "is applied only for around 50ms per hit, so the sound never gets messy" | | a per-hit envelope on Wet: about 5-10 % of Boost | **taste** (S5) | [2], model |
| Boost filter | TPT SVF band-pass, minimum phase | the same | | | best | round 1 [1] |
| Wet 15 Hz high-pass | the boost at Freq falls short of 1 + Wet by 1.1 dB at 20 Hz and 0.14 dB at 50 Hz (Wet −12) | the same: a guard is needed. The shortfall is its phase lead, as `docs/kicker.md` documents, plus its own cut (−1.2 dB at 20 Hz) | below 25 Hz only, where most systems roll off | | fine | model §7 |
| Duck's attack | 1 ms in dB: above 200 Hz the bass gets −36.8 dB of its level | slower attacks click less ("The clicking is caused by too fast of an attack") | under the kick it is masked: a kick with no click has −27 dB there, one with a click −12 dB | | fine | [5], model |
| Soft clip | `tanh` knee; 2x and 4x optional | as round 1 | | | fine; KICKER-5 stays low | round 1 |
| Auto gain | RMS change on the reference kick: Sub: Deep 808 ends 1.27 LU quieter after the trim, Boost presets within ±0.45 | loudness (BS.1770 K-weighting), as EQ-S3 | | none (background analysis) | **should change**, low (S3) | [8], model |

**The sub's pitch at a new hit (should change, S1).** The tracker updates its period at each confirmed upward crossing from the time since the last one, and adds a trend from the last two (`SubGenerator.h:142-160`). Between hits the tail is still crossing, so a new kick inherits the tail's period (about 960 samples, 50 Hz). The oscillator starts at 25 Hz, and the first period of the new hit is then measured against the tail's last crossing. Traced on the second of three kicks 1 s apart (sub frequency, then the ideal, at each time after the hit):

| | 4 ms | 8 | 12 | 15 | 20 | 25 | 30 | 40 | 60 |
|---|---|---|---|---|---|---|---|---|---|
| Ideal (half the kick's pitch) | 55.6 | 51.8 | 48.5 | 46.2 | 43.0 | 40.2 | 37.9 | 34.2 | 29.7 |
| Today | 25.0 | 25.0 | 25.0 | 48.6 | 48.6 | **62.6** | **62.6** | 35.2 | 30.6 |
| C: the old pitch forgotten at a new hit | 40.0 | 40.0 | 40.0 | 40.0 | 40.0 | 40.0 | 40.0 | 41.3 | 35.5 |

The overshoot at 25-30 ms is the trend clamp (1.3x) applied to two periods, one measured on the old tail and one on the new hit. The table below compares four variants over every hit. A arms the tracker after a reset, so the first crossing after silence counts. B restarts the divider's count at a new hit, found by Sub length's rule (the envelope over 1.6 times its 30 ms average) with a 2 ms crossfade from the old phase. C is B plus clearing the period and trend at that restart. The energy columns are against the ideal sub; the pitch error is over 5-40 ms; the spread is kick plus sub (Sub −9 dB) over the first 60 ms of each hit.

| Kicks | Variant | First 10 / 20 / 40 / 100 ms | Polarity per hit | Pitch error, median / worst | Spread |
|---|---|---|---|---|---|
| 1 s apart | today | −17.2 / −10.4 / −4.4 / −2.7 dB | 0 0 | 818 / 1353 cents | 0.01 dB |
| | C | −21.7 / −9.1 / −4.4 / −2.2 | + + | **270 / 540** | 0.00 |
| 0.5 s (120 BPM) | today | −11.9 / −10.1 / −4.3 / −2.6 | 0 0 0 0 0 0 0 | 809 / 1353 | **1.40** |
| | B | −11.9 / −9.2 / −7.0 / −3.1 | 0 0 0 0 0 0 0 | 809 / 1353 | 0.01 |
| | C | −11.9 / −8.7 / −4.8 / −2.2 | + + + + + + + | **193** / 1353 | 0.01 |
| 0.375 s (160 BPM) | today | −11.2 / −8.5 / −4.8 / −2.4 | **+ − + − + − +** | 557 / 859 | 0.26 |
| | C | −11.2 / −11.6 / −4.0 / −2.1 | − − − − − − − | 370 / 859 | 0.04 |

("0" is a correlation under 0.3 either way: the pitch is too far off for the sub to line up with the ideal at all.) C makes every hit sound the same and cuts the pitch error by two thirds or more. It can't make the first half-cycle right: a zero-latency tracker needs a crossing to measure. Estimating the first period from the first half-cycle (variant D in the model) did no better (288 cents), since the detector's 4th-order low-pass distorts the band's first cycle. The design note has to settle one thing: which polarity B lands on. C gives + (the sub's first half-cycle with the kick's) at 1 s and 120 BPM, but − at 160 BPM. The reason is that Sub length's onset rule compares the envelope with its own 30 ms average, so it fires 14 to 36 ms after the hit. The restart therefore lands one to three crossings into the kick, and which crossing depends on how loud the last hit still is. That is also why C doesn't improve the first 10 ms. An onset found on the input's rise, rather than on the band's envelope against its average, should land on the kick's first crossing every time. Model that before choosing. A itself only matters after a reset (the plugin's start, a switch into Sub, Mono sub): an 808 from silence then gets its sub at 3.0 ms instead of 18.6, and its first 20 ms at −4.2 dB of the ideal instead of −69. After a tail the tracker is already armed.

**A lookahead (taste, S2).** The leaders that track best take latency: SubCulture defaults to 46 ms, and its zero-latency mode "disables auto pitch detection entirely". Plinth's detector "needs several cycles before it has enough evidence to open a voice". Kicker's zero latency is a reason to choose it, so lookahead can only be an option. With today's tracker, delaying the dry path by L (the generator sees the kick L early) gives, over the first 10 / 20 / 40 ms against the ideal: 5 ms −7.1 / −5.5 / −3.6 dB, 10 ms −4.2 / −3.8 / −3.4, 20 ms +1.6 / −2.3 / −3.7 (today −17.2 / −10.4 / −4.4). With S1 the pitch under it would also be right sooner.

**Sub length's fade (should change, low, S4).** The fade is applied after the generator's low-pass (`KickerDsp.h:318`), and an exponential fade in dB starts with a corner. Over the fade, energy above 200 Hz is −44.0 dB of the sub's (−67.6 with no fade) and above 500 Hz −57.5 (−94.6). A raised cosine over the same 20 ms gives −66.8 / −94.1. Today's exponential applied before the Sub low-pass gives −65.9 / −96.7. At 150 ms the kick's tail probably masks it. The fix costs nothing, though, and it removes the per-sample `pow` (round 1 §3 f).

**Boost over time (taste, S5).** On the reference kick, whose pitch falls to 50 Hz, the defaults raise the low end (below 150 Hz) by +1.0 dB over the first 100 ms and by +2.0 dB from 150 to 450 ms. Deep Sub raises it +0.9 / +2.5 dB, Safe Boom +1.8 / +5.0, and Q 10 +0.5 / +3.9. A static band-pass at the tail's pitch lengthens the boom more than it adds punch. bx_boom, praised for "excellent results" on a kick with no weight, applies its boost for about 50 ms per hit. Some want the longer boom, so this is an option: **Boost length**, with Sub length's onset rule and a fade on Wet.

## 3. The leaders' sound

Round 1's leaders (`../kicker.md` §4), plus two praised for their sound or method. "Ours" judges sound, not features.

| Plugin | What people hear | How it's made | Ours |
|---|---|---|---|
| Waves MaxxBass | (round 1) | harmonics above the bass | missing by decision (Soul Sature) |
| Waves LoAir | "tested on some kicks and 808's and it blew me away"; "doesn't track pitch afaik" | a sub an octave below a chosen range (round 1) | equal in kind; not judged by ear |
| Waves Submarine | SOS: soloed it "may not always sound completely natural but once you mix it below the original signal it sounds very believable"; "far more natural than a conventional pitch-shifter"; artefacts on full mixes | documented: "Organic ReSynthesis", analysing "carrier, pitch, formant and envelope", steep filters setting the detection range, Drive and Dynamics on the sub [1] | **worse** at a falling kick's onset (S1); equal on the sustain once KICKER-1 is built |
| Baby Audio SubCulture | "reported instability on dense sustained sources"; latency criticised | documented: a pitch detector driving three engines; Lookahead, 46 ms by default; zero-latency mode drops the tracking [3] | **worse** at the onset (S2 is its lookahead); **better** at zero latency, where it still tracks |
| ujam Subcraft | (round 1) | sub with ducking | equal (Duck) |
| Logic SubBass, FL Bass Boost | stock | (round 1) | not judged by ear |
| **Brainworx bx_boom!** (sound) | SOS: "did a great job" on "a badly recorded kick drum with no real weight", "excellent results"; Gearspace: added "a little bit of weight" | documented: a dynamic EQ at 32, 48 or 64 Hz, with the boost "applied only for around 50ms per hit, so the sound never gets messy"; M/S [2] | **missing** the per-hit boost (S5) |
| **Vitric Plinth** (method) | its own notes: phase lock "held without the jumps"; onset "not instantaneous" | documented: autocorrelation pitch over 85 ms windows; steering spread over a cycle, at most 10° a cycle once locked and 80° while a note fades in; a guard against octave jumps (64 ms); level up in 5 ms, down over 80 ms; the sub mono [4] | equal on lock; **worse** on envelope ripple (KICKER-1); **better** at the onset (zero latency, starting on a crossing) |

## 4. Sound mistakes

Only those round 1 didn't list.

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| A tracker that carries the last note's period and trend into a new hit | the punch plays at the wrong pitch (818 cents, median, over 5-40 ms) | **MISTAKE** `SubGenerator.h:142-160` | model |
| A divider count that runs across hits | the sub's polarity against each hit is left to chance: alternating at 160 BPM, 1.4 dB of hit-to-hit spread at 120 | **MISTAKE** `:177` | [4], model |
| A fade with a corner, applied after the band-limit | a thump at the cut (−44 dB above 200 Hz) | `KickerDsp.h:271`, `:318` | model |
| A gain match by power where sub is added | the sub sounds weaker than it is after the trim (Deep 808 −1.27 LU) | `KickerProcessor.cpp:594-639` | [8], model |

## 5. Proposed items

All are new-instance changes, through Kicker's next DSP revision (revision 2; P6-CORE-1), unless they add a parameter. Each goes through section 5 of `docs/phase6.md` (A/B, then blind ABX). The A/B clips: an acoustic kick, an electronic kick with a pitch drop (909/808 style), an 808 bass line with glides, and a kick loop at 120 and 160 BPM.

**P6-KICKER-S1. Each hit gets its own sub.** Better for everyone. Priority: high. Effort: M (the onset rule modelled first, see §2). CPU: none worth counting (one comparison per sample, a second `sin` for 2 ms per hit). No parameter. At a new hit, found on the input's rise (to be modelled against Sub length's rule), the tracker clears its period and trend, re-arms, and restarts the divider's count with a 2 ms crossfade from the old phase. After a reset it starts armed (A). A/B: the pitch-drop kick and the kick loop at 120 and 160 BPM, Sub at −6 dB, Cutoff 100, −1 oct; then the 808 line. Tests: on the model's reference kick, the pitch error over 5-40 ms is under 300 cents median (818 today). At 160 BPM every hit has the same polarity (alternating today). At 120 BPM the hit-to-hit spread of kick plus sub over 60 ms is under 0.1 dB (1.40 today). A steady 55 Hz tone gives the same sub as revision 1 once it has settled.

**P6-KICKER-S2. Sub lookahead.** Taste. Priority: medium. Effort: S. Needs a parameter (appended: Lookahead Off / 5 / 10 / 20 ms, Off by default, not automatable since it sets the latency, as Clip oversampling). Approval needed. CPU: a delay line per channel for the dry, the Boost path and the bypass, about 1 % of Kicker; latency reported. A/B: the pitch-drop kick, Off against 10 and 20 ms, after S1. Test: with 10 ms, the sub's first 10 ms are within 6 dB of the ideal (−17.2 today); Off is S1's sound to the bit.

**P6-KICKER-S3. Auto gain matches loudness.** Better for everyone. Priority: low. Effort: S (BS.1770's two filters on the analysis copy, in `measureGainDb`). CPU: none on the audio thread. No parameter. It works as EQ-S3. On the reference kick the trim then leaves 0 LU, where today Sub: Deep 808 is −1.27 LU and Safe Boom −0.45. A/B: Auto gain on, toggling Bypass on the 808 line with Sub: Deep 808. Test: every preset within 0.1 LU on the reference kick after the trim.

**P6-KICKER-S4. Sub length fades as a raised cosine.** Better for everyone. Priority: low. Effort: S. CPU: none (a recursive cosine replaces the `pow`). No parameter. Only instances with Sub length on hear it. A/B: the 808 line at Sub length 150 ms. Test: above 200 Hz over the fade, at least 15 dB less than today (−44.0 dB of the sub; raised cosine −66.8).

**P6-KICKER-S5. Boost length.** Taste. Priority: low. Effort: M. Needs a parameter (appended: Boost length, Off by default, 20 to 500 ms, as Sub length). Approval needed. CPU: Sub length's onset rule on the input and a fade on Wet, about 5-10 % of Boost (about 0.02x Comp). A/B: an acoustic kick with bleed and a long electronic kick at Deep Sub and Safe Boom, Off against 60 and 120 ms. Test: at 60 ms, the low end from 150 ms on is within 0.5 dB of the input (+2.0 dB at the defaults today), with the first 50 ms as today.

**Changes to round 1's items from the sound view.**
- KICKER-1 (the sub's envelope) stays high, but its method changes. Round 1's "hold the envelope's peak for 25 ms before its 30 ms release" was checked on a steady tone only. With the hold restarted only when the level rises, a decaying 808 never restarts it: sub distortion −35.1 dB at 55 Hz and −36.7 at 45 Hz, against today's −31.4 and −28.1. The band's peak over a 25 ms window (a running maximum, then the 30 ms release once the sound stops) gives −126.2 steady, −75.8 and −71.3 dB. Its CPU is a running maximum per generator (a monotonic queue, a few operations a sample), about 2-4 % of the Sub engine. Plinth's 5 ms / 80 ms follower is the other candidate the design note should model.
- KICKER-3 (only the chosen path once settled) is unchanged: rounding only.
- KICKER-5 (ADAA at Clip oversampling Off) stays low: the clip is opt-in, and 2x/4x exist.
- KICKER-6 (a pitch detector, step 6) stays low. S1 removes most of the error a detector would fix at a hit's start, and S2 gives the lookahead such a detector would need.

## 7. The user's review (8 December 2026)

All approved: S1 (each hit's own sub, the onset rule modelled first), KICKER-1 by the new method (a peak over a 25 ms window, or Plinth's follower, chosen in its note), S2 (Sub lookahead), S3 (loudness Auto gain), S4 (raised-cosine Sub length fade) and S5 (Boost length). Each gets its design note first; the sound changes go through section 5's A/B and ABX.

## 6. Sources

1. Sound On Sound, Waves Submarine review (P. White: "Organic ReSynthesis … analysing the input signal's carrier, pitch, formant and envelope"; "once you mix it below the original signal it sounds very believable"; "far more natural than a conventional pitch-shifter"): https://www.soundonsound.com/reviews/waves-submarine
2. Sound On Sound, Brainworx BX_dynEQ & Boom review (P. White: Boom's "low boost is applied only for around 50ms per hit, so the sound never gets messy"; "excellent results"): https://www.soundonsound.com/reviews/brainworx-bxdyneq-boom ; Gearspace, "Brainworx bx boom!": https://gearspace.com/threads/brainworx-bx-boom.413207/
3. Future Music, Baby Audio SubCulture review (Lookahead "gives the tracker a head start at the cost of latency"; 46 ms at default settings; zero-latency mode "disables auto pitch detection entirely"; "reported instability on dense sustained sources"): https://futuremusic.com/2026/10/baby-audio-subculture-review/
4. Vitric Audio, "What a subharmonic synthesizer does, and how Plinth … follows your low end" (autocorrelation detector; steering spread over a cycle, 10° a cycle locked, 80° while fading in; level 5 ms up, 80 ms down; onset "not instantaneous"): https://vitricaudio.com/journal/keeping-a-generated-sub-in-phase
5. Gearspace, "Sidechaining My Kick Causes Clicking" ("The clicking is caused by too fast of an attack"): https://gearspace.com/threads/sidechaining-my-kick-causes-clicking.784543/
6. Sweetwater, Waves LoAir user reviews ("I got the LoAir to test on some kicks and 808's and it blew me away"): https://www.sweetwater.com/store/detail/LoAir--waves-loair-plug-in/reviews
7. KVR forum, "Really deep bass but still loud track -> Waves LoAir?" (LoAir "doesn't track pitch afaik"): https://www.kvraudio.com/forum/viewtopic.php?t=401763&start=15
8. ITU-R BS.1770, "Algorithms to measure audio programme loudness and true-peak audio level" (K-weighting): https://www.itu.int/rec/R-REC-BS.1770
