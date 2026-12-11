# Phase 6 design note: Soul Kicker

**Status: approved (user, 8 December 2026): every recommendation, the layouts and the proposed drops** (`README.md`). No code before it's approved.

This note covers everything approved for Kicker that still needs a design:

| Item | What | Kind | How it reaches you |
|---|---|---|---|
| KICKER-S1 | Each hit gets its own sub | sound fix | revision 2 |
| KICKER-1 | A ripple-free sub envelope (the band's peak over 25 ms) | sound fix | revision 2 |
| KICKER-S3 | Auto gain matches loudness | sound fix | revision 2 |
| KICKER-S4 | Sub length fades as a raised cosine | sound fix | revision 2 |
| KICKER-S2 | Sub lookahead | parameter, layout | appended, default Off |
| KICKER-S5 | Boost length | parameter, layout | appended, default Off |

The reviews: `research/phase6/sound/kicker.md` (round 2) and `research/phase6/kicker.md` (round 1). Model: `kicker-model.py`, beside this note, for S1's onset rule, KICKER-1's choice, S2 with S1 and S5; round 2's model (`sound/kicker-sound-model.py`) has the figures quoted for S3 and S4. Mockup: `reference/phase6/96__kicker_p6_lookahead_length_mockup.png`, drawn by `design/phase6-mockup-src/kicker_lookahead_length_mockup.py`.

Kicker's revision 1 holds P6-CORE-6 (the true-peak ceiling). S1, KICKER-1, S3 and S4 make **revision 2**; revisions 0 and 1 keep today's sub, and legacy render tests prove it. S1, KICKER-1 and S4 change Sub mode only; S3 changes Auto gain's trim in both modes. KICKER-3 and 5 (step 5) are rounding or opt-in and need no design here; KICKER-6 (a pitch detector) is step 6, and S1 and S2 take most of what it would give.

## 1. KICKER-S1: each hit gets its own sub (revision 2)

**Today** the tracker keeps the period, the trend and the divider's count from the previous hit's tail (`SubGenerator.h:150-188`). On a pitch-falling kick the sub starts each hit at the tail's pitch (25 Hz where 55-60 is right) and then overshoots (62 Hz where 38 is right): a median 818 cents off over 5-40 ms. And at 120-200 BPM, which half of the sub's cycle meets a new kick depends on how the last one ended, so kick plus sub varies by 1.4 dB from hit to hit, or flips polarity every other hit at 160 BPM.

Round 2's first fix (variant C) found the new hit by Sub length's rule, the envelope over 1.6 times its 30 ms average. That fires 14 to 36 ms into the kick, one to three crossings in, so the sub's polarity came out right at 120 BPM and wrong at 160 and 200. The review asked for a rule on the input's rise; this is it.

**The design.**
- **Finding the hit.** A peak follower of the detector band (below Cutoff), 0.5 ms up and 10 ms down, against its own 40 ms average: a hit is the follower passing twice that average (6 dB) while above Sensitivity, at least 40 ms after the last. It's found 2.5 to 5 ms into the kick at every tempo the model tried.
- **Restarting the sub.** By then the band has already crossed zero upward once, at the kick's start. The generator keeps the time of the band's last upward crossing, and at a hit restarts the sub's phase as if it had begun there, with a 2 ms crossfade from the old phase. The divider's count starts again from that crossing, so the sub's first half-cycle always goes with the kick's.
- **Its pitch.** The old period and trend are cleared. The sub starts at Cutoff's pitch (half of it at −1 oct, a quarter at −2), and the period is measured from the next two crossings, not from the backdated one: the detector's 4th-order low-pass stretches the band's first cycle, and a period from it read 37.6 Hz where 46 was right. The trend then works as today. A start from silence (the gate closed between hits) does the same, with the first crossing counting (round 2's A).

Model part 1, the reference kick (120 Hz falling to 50, Cutoff 100, −1 oct), against an ideal sub (half the kick's own phase, at its level):

| Kicks | Rule | First 10 / 20 / 40 / 100 ms | Polarity per hit | Pitch error, median / worst | Spread |
|---|---|---|---|---|---|
| 1 s apart | today | −17.2 / −10.4 / −4.4 / −2.7 dB | 0 0 | 818 / 1353 cents | 0.01 dB |
| | C (round 2) | −21.7 / −9.1 / −4.4 / −2.2 | + + | 270 / 540 | 0.00 |
| | **S1** | −25.2 / −9.5 / −3.9 / −2.2 | + + | **151 / 535** | 0.00 |
| 120 BPM | today | −11.9 / −10.1 / −4.3 / −2.6 | 0 0 0 0 0 0 0 | 809 / 1353 | 1.40 |
| | C | −11.9 / −8.7 / −4.8 / −2.2 | + + + + + + + | 193 / 1353 | 0.01 |
| | **S1** | −21.2 / −11.4 / −4.1 / −2.3 | + + + + + + + | **151 / 534** | 0.00 |
| 160 BPM | today | −11.2 / −8.5 / −4.8 / −2.4 | + − + − + − + | 557 / 859 | 0.26 |
| | C | −11.2 / −11.6 / −4.0 / −2.1 | − − − − − − − | 370 / 859 | 0.04 |
| | **S1** | −18.0 / −9.1 / −3.8 / −2.2 | + + + + + + + | **151 / 531** | 0.00 |
| 200 BPM | today | −6.9 / −8.7 / −4.0 / −2.5 | 0 0 0 0 0 0 0 | 802 / 1353 | 1.36 |
| | C | −6.9 / −10.7 / −3.6 / −1.9 | − − − − − − − | 369 / 1353 | 0.03 |
| | **S1** | −8.4 / −10.9 / −3.9 / −2.2 | + + + + + + + | **151 / 530** | 0.00 |

("0" is a correlation under 0.3 either way: the sub too far off in pitch to line up with the ideal at all.)

So every hit sounds the same at every tempo, with the sub in phase with the kick, and the pitch is right five times more closely. The price is the first 10 ms, which is quieter than today's at 120-200 BPM: today the old tail's sub is still sounding there, at the wrong pitch, and S1 restarts it. A zero-latency tracker can't do better in the first cycle; S2's lookahead is the way to (section 5).

Robustness: a held 808 gives one onset (its start); the 120 BPM kicks with 16ths of hi-hat bleed at −20 dBFS give exactly one per kick, since the rule watches the band below Cutoff. An 808 from silence starts its sub at 3.0 ms, as round 2's A; its first 20 ms are −6.8 dB of the ideal against A's −4.2, because the start pitch is Cutoff's rather than the 808's lower one, for one period.

**CPU.** A follower and a comparison per sample and generator, and a second `sin` for 2 ms per hit.

**A/B.** The pitch-drop kick and the kick loop at 120 and 160 BPM, Sub at −6 dB, Cutoff 100, −1 oct; then the 808 line with glides. Revision 1 against 2, matched in loudness.

**Tests.** On the reference kick, the pitch error over 5-40 ms under 200 cents median at 1 s, 120, 160 and 200 BPM; every hit the same polarity, +, at each; the hit-to-hit spread under 0.05 dB; one onset per hit with the hi-hat bleed, one on a held 808; a steady 55 Hz tone gives the same sub as revision 1 once settled (within 0.1 dB).

## 2. KICKER-1: a ripple-free sub envelope (revision 2)

**Today** the sub's level follows the band's peak with 1 ms up and 30 ms down, so it ripples at the band's frequency and the sub carries that as distortion: −31.4 dB at 55 Hz on an 808, −28.1 at 45 Hz. Round 1's sketch (a hold that restarts only on a rise) never restarts on a decaying 808.

The review left two candidates for this note to choose between: the band's peak over a 25 ms window, then today's 1 ms / 30 ms; or Plinth's 5 ms / 80 ms follower. Model part 2:

| Envelope | Steady 55 Hz | 808 at 55 Hz | 808 at 45 Hz | Against the 808's level | Kick's first 10 ms | Sub after the note (to −40 dB) |
|---|---|---|---|---|---|---|
| today, 1 / 30 ms | −30.9 dB | −31.4 | −28.1 | −0.62 dB, swinging 0.79 | −17.1 dB | 110 ms |
| **peak over 25 ms, then 1 / 30 ms** | −126.2 | −75.8 | −71.3 | +0.52, swinging 0.00 | −16.8 | 144 ms |
| Plinth, 5 / 80 ms | −39.6 | −41.1 | −37.7 | −0.74, swinging 0.25 | −26.3 | 269 ms |

**The choice: the peak over 25 ms.** It removes the ripple 35 to 45 dB further than Plinth's follower, keeps the 1 ms attack (Plinth's 5 ms costs the kick's first 10 ms 9 dB), and the sub ends 34 ms later than today rather than 159. 25 ms holds a full cycle down to 40 Hz and most of one at 30 Hz (the 45 Hz 808 at −71 dB shows it). It's a running maximum over the window (a monotonic queue of at most a window's samples, allocated at prepare), a few operations a sample: 2 to 4 % of the Sub engine.

**Level.** The envelope now reads the band's peak, where today's sagged between peaks: a held sub comes out about 1.1 dB louder at the same Sub setting, on new instances only. Auto gain, when on, takes it out; the manual says so.

**Tests.** Sub distortion under −70 dB on the 808 at 55 and 45 Hz and under −100 dB steady; the envelope's swing on the 808 under 0.1 dB; the kick's first 10 ms within 1 dB of revision 1's; the sub after the note under 160 ms to −40 dB.

## 3. KICKER-S3: Auto gain matches loudness (revision 2)

As EQ-S3. `measureGainDb` (`KickerProcessor.cpp:594-639`) measures its reference kick through BS.1770's K-weighting (its two filters on the analysis copy) instead of plain RMS. Nothing changes on the audio thread. From round 2's model, the loudness left after the trim on the reference kick: Sub: Deep 808 −1.27 LU and Safe Boom −0.45 today; 0.00 for every preset after.

**A/B.** Auto gain on, toggling Bypass on the 808 line with Sub: Deep 808.

**Tests.** Every factory preset within 0.1 LU on the reference kick after the trim.

## 4. KICKER-S4: Sub length fades as a raised cosine (revision 2)

Sub length's 20 ms fade (`KickerDsp.h:245-272`) is an exponential in dB, applied after the sub's low-pass, so its corner at the start spreads the sub upward: energy above 200 Hz over the fade is −44.0 dB of the sub's. A raised cosine over the same 20 ms gives −66.8 (no fade at all: −67.6), and it's worked out by a recursive cosine instead of a `pow` per sample. Only instances with Sub length on hear it. The onset that starts Sub length stays its own rule (the envelope against its average), since S1's rule finds hits 10 to 30 ms sooner and that would shorten every sub already set by ear; the rule could be shared later if you want it (D6).

**A/B.** The 808 line at Sub length 150 ms.

**Tests.** Above 200 Hz over the fade at least 15 dB under today's; the fade reaches −60 dB at 20 ms, as today.

## 5. KICKER-S2: Sub lookahead

**Parameter.** `subLookahead` ("Lookahead"), a choice of Off, 5, 10 and 20 ms, default Off, appended, not automatable, since it sets the latency (as Clip oversampling). Off is S1's sound to the bit.

**DSP.** The dry path, the Boost path and the bypass are delayed by the lookahead; the sub's generator takes the input undelayed, so it sees each kick that much early. The latency is reported (`setLatencySamples`, plus Clip oversampling's and the ceiling's), and changes only when you change the choice. In Boost mode it does nothing and adds no latency, so a Boost instance with it left set isn't delayed. Duck's key is the delayed signal, so Duck stays where it was against the kick.

Model part 3, with S1, energy against the ideal over the first 10 / 20 / 40 ms (round 2's figures for today's tracker beside them):

| Lookahead | Kicks 1 s apart, S1 | 120 BPM, S1 | 1 s apart, today's tracker |
|---|---|---|---|
| Off | −25.2 / −9.5 / −3.9 dB | −21.2 / −11.4 / −4.1 | −17.2 / −10.4 / −4.4 |
| 5 ms | −8.3 / −8.0 / −3.5 | −7.0 / −8.3 / −3.7 | −7.1 / −5.5 / −3.6 |
| 10 ms | −3.1 / −4.4 / −3.2 | −4.9 / −5.3 / −3.4 | −4.3 / −3.8 / −3.4 |
| 20 ms | +0.4 / −1.8 / −2.5 | +0.2 / −1.8 / −2.4 | +1.6 / −2.3 / −3.7 |

10 ms brings the first 10 ms within 5 dB of the ideal; 20 ms matches it, and with S1 the next 30 ms too. SubCulture defaults to 46 ms.

**CPU.** A delay line per channel for the dry, the Boost path and the bypass (20 ms at 384 kHz is 7680 samples, allocated at prepare): about 1 % of Kicker.

**Layout (mockup 96, left).** In Sub mode, a "Lookahead" label and dropdown on Mono sub's row, label at drawer (150, 190), dropdown at (222, 190, 70, 24), styled as Clip oversampling's. Mono sub's bounds shrink to the width of its own text (32, 192, 110, 20), which is all it draws; its look doesn't change. Hidden in Boost mode, as Sensitivity and Low-pass are. Tooltip: "Delays the kick so the sub can start with it. Latency is reported."

**A/B.** The pitch-drop kick and the 120 BPM loop, Off against 10 and 20 ms, after S1's A/B.

**Tests.** With 10 ms, the sub's first 10 ms within 6 dB of the ideal; Off bit-identical with S1; the latency reported at each choice and in Boost mode (0); a mode switch with Lookahead set doesn't click (the latency change is a host event, as Clip oversampling's).

## 6. KICKER-S5: Boost length

**Parameter.** `boostLen` ("Boost length"), 20 ms to 2 s, Off at the top, default Off, appended, automatable: the same range, skew and "Off" as Sub length (`subLen`), so the shared knob feels the same in both modes. Off is today's Boost to the bit.

**DSP.** At each hit, found by S1's rule on the input's band below 150 Hz (4th-order low-pass, the floor at −40 dBFS), the Boost path's added band fades in over 2 ms (raised cosine, from wherever it was), holds for Boost length, then fades out over 20 ms (raised cosine). The band-pass keeps running underneath, so the next hit's boost comes back with the filter already settled; only its share in the output is faded. Dry, Mono below Freq and the rest of the chain are as today.

Model part 4, the reference kick every 0.5 s, the low end (below 150 Hz) against the input, its first 100 ms and 150-450 ms after the hit:

| Preset | Off | 60 ms | 120 ms |
|---|---|---|---|
| default (50 Hz, Q 2, Wet −12) | +1.0 / +2.0 dB | +0.7 / +0.0 | +1.0 / +0.0 |
| Deep Sub (42 Hz, Q 3, Wet −6) | +0.9 / +2.5 | +0.6 / +0.0 | +0.9 / +0.0 |
| Safe Boom (50 Hz, Q 2, Wet 0, Dry −3) | +1.8 / +5.0 | +0.6 / −3.0 | +1.8 / −3.0 |

(Safe Boom's tail is its Dry, −3 dB.) The fade-in adds nothing above 1 kHz: the hit's first 10 ms carry 0.2 to 0.7 dB less there than with Off. 120 ms keeps the whole punch and takes the boom out of the tail; 60 ms starts to trim the punch.

**CPU.** The follower, a 4th-order low-pass and a gain per sample: about 0.02x Comp.

**Layout (mockup 96, right).** In Boost mode the drawer's Length knob, dimmed today with the rest of the Sub group, is Boost length, at full brightness; Make-room, its knob and Invert sub stay dimmed. The knob swaps its parameter with the mode, as Freq and Cutoff do on the main page; its label stays "Length". Tooltip in Boost: "Ends the boost this long after each hit, with a short fade, so the boom doesn't hang on. Off at the top."

**A/B.** An acoustic kick with bleed and a long electronic kick at Deep Sub and Safe Boom, Off against 60 and 120 ms.

**Tests.** At 120 ms the low end from 150 ms on within 0.5 dB of the input (Dry's level for Safe Boom), and the first 100 ms within 0.2 dB of Off; Off bit-identical; the fade-in adds nothing above 1 kHz.

## 7. Decisions for you

- **D1. S1's onset on the band's own rise, the sub's phase from the band's last crossing,** its pitch starting at Cutoff's.
- **D2. KICKER-1 by the band's peak over 25 ms** (not Plinth's follower), with the held sub about 1.1 dB louder on new instances.
- **D3. Lookahead Off / 5 / 10 / 20 ms beside Mono sub,** Sub mode only, Off by default (mockup 96). Mono sub's click area narrows to its own text to make room; nothing visible moves or shrinks.
- **D4. Boost length on the Length knob in Boost mode,** with Sub length's range, 20 ms to 2 s, rather than the review's 20 to 500 (mockup 96).
- **D5. S3 and S4 in revision 2,** as reviewed.
- **D6. Sub length keeps its own onset rule;** S1's isn't shared with it.

## 8. Order of work and release

One push: revision 2 (S1, KICKER-1, S3, S4), Lookahead and Boost length, the drawer's two changes, tests (legacy renders for revisions 0 and 1, the parameter count in the host harness and legacy-state tests, the latency test), manual and checklist. Then the A/Bs on your clips, S1 first, then S2 on top of it.

## As built (11 December 2026, branch `p6-kicker-rev`)

One push, as section 8 says. Code: `plugins/kicker/src/SubGenerator.h` (`processPerHit`, revision 2), `KickerDsp.h`, `KickerProcessor.*`, `KickerEditor.*`. Tests: `tests/KickerRound2Tests.cpp`, with `tests/LegacyKickerV175Dsp.h` (the engine before round 2, for revisions 0 and 1). A/B file: `docs/research/phase6/ab/kicker-round2.json` (`"old": 1`). Check model: the design model's variant E with the 25 ms window, measured as the tests measure.

- **S1** is the model's variant E line for line (`SubGenerator::processPerHit`, `isOnset`, `restartAtHit`); a gate that closes re-arms the tracker, as round 2's A. The generator's revision comes from `KickerDsp::Targets::dspRevision`.
- **KICKER-1** is a monotonic queue over `int (0.025 * rate)` samples, allocated at prepare.
- **S1 with KICKER-1** (both are revision 2, so the tests measure them together): every hit +, median pitch error 151 cents at 1 s, 120, 160 and 200 BPM (revision 1: 557-818), spread 0.00 dB, one onset per hit, one on a held 808, eight for eight with hi-hat bleed; the largest step through note-offs and re-triggers 1.27x the body's (revision 1: 1.42x). Distortion -126.2 dB steady, -75.8 on the 808 at 55 Hz, -71.3 at 45 Hz; the envelope's swing on the 808 0.004 dB; the sub ends 144 ms after the note. **Not tested:** section 2's "kick's first 10 ms within 1 dB of revision 1", which was the window alone; with S1 in the same revision a kick from silence has S1's first 10 ms (-12.4 dB against revision 1's -4.4, the start at Cutoff's pitch). A steady 55 Hz comes out 0.66 dB louder than revision 1 (section 2's 1.1 dB is the envelope's own lift; the sub low-pass's smoothing takes part of it), not "the same within 0.1 dB" as section 1's test said, so that test checks the pitch (27.5 Hz) and a lift of 0.4-0.9 dB.
- **S2:** with revision 2, Lookahead 10 ms gives -2.4 dB (1 s apart), -4.3 (120 BPM), -0.9 (160), -4.9 (200) against the ideal over the first 10 ms; 20 ms +1.0 to +2.3. Duck's gain goes through its own delay line, so Duck stays where it was against the kick. A change of delay (the choice, or the mode with a Lookahead chosen) fades the output out over 5 ms, moves the read point and fades back in; Boost mode takes its plain path only once that's done. While a Lookahead is chosen the Boost path keeps the delay lines filled, so Sub mode starts with them full. The engine now hands the processor the input its bypass mixes back (`KickerDsp::Deferred::input`), delayed with the dry path; at Lookahead Off it's the input itself, to the bit.
- **S3:** `measureGainDb` K-weights its input and output copies (BS.1770-4's 48 kHz coefficients; the measure always runs at 48 kHz) from revision 2; the analysis key gains the revision and Boost length.
- **S4:** a rotation by pi/N per sample, so the gain is 0.5 + 0.5 cos; above 200 Hz from 25 ms before the fade to 30 ms after it, -44.3 dB against revision 1's -24.5 (8th-order high-pass, as the test).
- **S5:** the hit finder is S1's rule on L+R below 150 Hz (floor -40 dBFS). Turned on, it starts holding as if a hit had just been found; turned Off, the share returns to 1 over 20 ms and the plain path takes over. Model, Off against 120 ms: the first 100 ms +1.00 / +0.98 dB (default), +0.90 / +0.88 (Deep Sub), +1.83 / +1.76 (Safe Boom, no clip); the tail +0.00, +0.00 and -3.00; above 1 kHz in the hit's first 10 ms 0.17 to 0.70 dB less.
