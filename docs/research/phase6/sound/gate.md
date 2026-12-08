# Soul Gate: Phase 6 sound review

Round 2 of Phase 6 (`../BRIEF.md`, "Round 2"): sound first, then performance and efficiency. Round 1 (`../gate.md`) is reused for CPU, the hot spots and the list of leaders; its items are referred to by number. Revision 1 already holds GATE-2 (the machine hears a 25 ms held level), GATE-3 (Hold in the expander), GATE-12 (CORE-6) and CORE-8. Notes only: nothing here is approved or built.

The three findings that matter most:

1. **The opening is much faster than Attack says, and clicks more** (§2, P6-GATE-S1). The gain curve is a raised cosine *in dB*, from −120 dB at Range −inf (`GateDsp.cpp:513-519`). So the gain stays under −40 dB for the first 61 % of Attack, and almost all of the rise happens in the last third. At Attack 5 ms the first 3.0 ms of a kick are muted, and a 60 Hz tone opened at Attack 2 ms puts −43 dB of its energy above 1 kHz. The same raised cosine in linear gain gives −67 dB and lets the hit through from 0.3 ms. Lookahead is off by default, so this is the default sound on drums.
2. **Noise outlasts the sound it's meant to follow** (§2, S2). Noise is multiplied by the open amount, linear in gain (`:1305`, `:1335`), while the audio closes in dB. Half-way through a 100 ms release at Range −inf, the gated audio is at −60 dB and the Noise is still at −6 dB. The Noise falls 20 dB 53 ms after the audio does, so it's heard as a separate hiss tail, not as part of the hit.
3. **Release means a different time at every Range, with a jump at −80 dB** (§2, S3). A 100 ms release reaches −40 dB after 100 ms at Range −40, 50 ms at −79 and 39 ms at −inf. The step from −79 to −inf (one knob position, `GateDsp.h:27-28`) shortens the audible release by a fifth.

Python checks are in `gate-sound-model.py`, beside this file: the curve exactly as `gainFor` builds it, at 48 kHz.

## 1. What shapes the sound

In signal order. `plugins/gate/src/GateDsp.cpp` unless named. Round 1 §1 has the full block list with costs.

| Block | What it does to the sound | Code |
|---|---|---|
| Detector filters, De-bleed | what opens the gate: 12 dB/oct HP and LP; De-bleed raises Threshold by the level outside the band | `:948`, `:1030-1047`; GATE-8, GATE-11 |
| Level | mean square (RMS size, 0 = peak), held over 25 ms at revision 1, compared at Threshold and Threshold + Hysteresis | `:1078-1101`, GATE-2 |
| Machine | closed, opening, open, hold, closing; Hold 20 ms; position moves linearly over Attack (0.5 ms default and minimum) or Release (100 ms) | `:50-128`, `:698-700` |
| Gain curve | `shaped = 0.5 − 0.5 cos(π·position)`; gain in dB = Range × (1 − shaped), Range −inf running to −120 dB; exact 0 when shut | `:498-524`, `GateDsp.h:27-28` |
| Expander (Ratio < ∞) | hard knee, one-pole in dB, Hold at revision 1 | `:1139-1177` |
| Upward | boost above Threshold, held for Hold | `:1183-1222` |
| Lookahead, Pre-open | audio delayed 50 ms (off by default), gain read Pre-open (5 ms) early | `:1280-1283` |
| Noise | white, × the open amount `shaped` (linear in gain), × Noise | `:1255`, `:1305`, `:1335` |
| Multiband | compensated LR split; each band gated, then summed | `:962-990`, `:1312-1337` |

## 2. Best-sounding methods

CPU is against Soul Comp at its defaults (48 kHz, 128 samples).

| Block | Ours | Method judged best for sound | Why (who says so) | CPU against ours | Verdict | Source |
|---|---|---|---|---|---|---|
| Opening curve | raised cosine in dB from −120 dB (−inf): under −40 dB for the first 61 % of Attack | a ramp that lets the transient through from the start and rises smoothly; lookahead for the fastest settings | "the attack should be set as fast as possible without causing a click"; a steep rise "generates high frequencies, the shorter the attack the higher"; a gate "is most likely to reshape" a kick's first cycle | none (one `pow` fewer during the attack) | **should change** (S1) | [1], [2], model |
| Noise envelope | × the open amount (linear): −6 dB when the audio is at −60 dB | the same envelope as the gated sound, as the manual promises ("only while the gate is open") | | none | **should change** (S2) | model |
| Release against Range | fixed time to the floor; the −inf floor is −120 dB, the last finite Range −79 dB | either a fixed time (Pro-G: "the time … to close and reach maximum gain reduction") or a rate (SSL: release "interacts with the Range"; attack "1.5 ms per 40 dB"). No leader's audible time jumps at one knob step | | none | **should change** (S3) | [3], [4], [2] |
| Release shape | raised cosine in dB: no step at the start, steepest in the middle | linear in dB, matching a natural decay; SSL's E gate "a logarithmic release curve" | | | best | [4], [5] |
| Decay after the hit | Release fixed for every hit | Drum Gate 2's Adaptive Decay: "softer hits ring naturally and harder hits are controlled proportionally"; reviewers: on toms it "works beautifully", a longer decay "a more natural-sounding sustain" | | GATE-10's estimate | **taste**, raised to medium (GATE-10) | [6], [7] |
| Expander knee | hard | Pro-G's Knee: "react more gradually when sound drops below the threshold"; SSL's Expand is a plain 2:1 | | none | **taste** (S5) | [3], [4] |
| Styles | one curve for all | Pro-G: Classic (vintage channel strips, "especially well on drums"), Clean ("minimize flutter and distortion"), Vocal ("opening the gate gently when the singer breathes in"), Guitar ("follows the natural decay"), program-dependent attack and release | | | fine; S1 to S3 first. How Pro-G's styles are made isn't documented | [3] |
| Hysteresis, Hold | −6 dB and 20 ms, on a held level since revision 1 | the same: SSL, "allows instruments to decay more naturally" | | | best (after GATE-2) | [4] |
| Lookahead | 50 ms, Pre-open 5 ms | 10 ms (Pro-G), "an excellent way to preserve transients … avoiding ultra-fast attack times" | | | fine (GATE-14 for latency) | [3] |
| Detector filters, De-bleed | 12 dB/oct; De-bleed's "outside" is `input − filtered` | steeper sidechain filters; complementary outputs | | | as round 1: GATE-8 matters to the sound (a wanted tone near the corner counts as bleed) and stays medium; GATE-11 low | round 1 |

**The opening curve (should change, S1).** `gainFor` shapes the position with a raised cosine and applies it in dB (`:513-519`). With Range −inf the curve runs from −120 dB, so the opening (from the model, ms after the start of the attack):

| Attack | Curve | −40 dB | −20 dB | −6 dB | −1 dB |
|---|---|---|---|---|---|
| 0.5 ms (default) | ours, Range −inf | 0.31 | 0.38 | 0.44 | 0.48 |
| 0.5 ms | raised cosine in linear gain | 0.04 | 0.10 | 0.27 | 0.40 |
| 5 ms | ours, Range −inf | 3.04 | 3.67 | 4.29 | 4.73 |
| 5 ms | raised cosine in linear gain | 0.33 | 1.04 | 2.52 | 3.94 |

The curve does two things wrong at once. It cuts the front of the hit, since at Attack 5 ms the first 3 ms of a kick or snare stay under −40 dB, and that's where its click and impact are [2]. And it opens with almost all of its rise in the last third, which is a steeper edge than the knob says. Opening on a 60 Hz tone at its peak, the energy above 1 kHz in the 30 ms that follow is −36.5 dB (Attack 0.5 ms) and −43.1 dB (2 ms) of the total with ours, against −41.7 and −66.7 dB with the raised cosine in linear gain. The candidate fix opens along `floor + (1 − floor) × shaped` in linear gain and keeps the release in dB (below). A retrigger during the release must then start the opening from the position whose opening gain equals the gain at that moment, or the gain would jump (today both directions share one curve, `:72-77`).

**Noise (should change, S2).** Noise takes `openRing`, the most open band's `shaped` (`:1255`), so it fades linearly in gain over Release while the audio fades in dB. At Release 100 ms and Range −inf, the audio is 20 dB down after 26.8 ms and the Noise after 79.5 ms; half-way, −60 dB against −6 dB. The fix multiplies the Noise by the gate's own gain (at more than one band, the most open band's), and in Duck mode by the depth of the duck, `(1 − gain) / (1 − Range gain)`, which is today's `shaped` on the same dB curve.

**Release against Range (should change, S3).** From the model, 100 ms of Release reaches:

| Range | −6 dB | −20 dB | −40 dB | −60 dB |
|---|---|---|---|---|
| −40 dB | 25.3 ms | 50.0 | 100.0 | |
| −60 dB | 20.5 | 39.2 | 60.8 | 100.0 |
| −79 dB | 17.8 | 33.6 | 50.4 | 67.4 |
| −inf (curve to −120 dB) | 14.4 | 26.8 | 39.2 | 50.0 |
| −inf, candidate | 17.7 | 33.3 | 50.0 | 66.1 |

Both conventions are used: Pro-G's fixed time to full reduction, and SSL's rate, where a deeper Range takes longer [1], [4]. Ours is Pro-G's, except at −inf, where the floor jumps from −79 to −120 dB and the release gets 22 % shorter to −40 dB. The candidate takes the −80 dB curve and subtracts its floor, `10^(−80(1−s)/20) − 10^(−4)(1 − s)`, so it still reaches exact 0 at the end: within 0.4 ms of the −79 dB curve to −40 dB, and silent at the end as now. Making Release a rate instead would change every saved setting's feel, so it isn't proposed.

## 3. The leaders' sound

Round 1's leaders (`../gate.md` §4), plus two praised mainly for their sound. "Ours" judges sound, not features.

| Plugin | What people hear | How it's made | Ours |
|---|---|---|---|
| FabFilter Pro-G | five styles: Classic for drums, Clean "to minimize flutter and distortion", Vocal "opening the gate gently", Guitar following "the natural decay" | documented: styles, program-dependent attack and release, Knee, Hold, hysteresis built in "where needed", lookahead to 10 ms [3]. Inferred: each style is a curve and detector setting | **worse** on the opening (S1); no Knee (S5); no styles |
| Sonnox Oxford Drum Gate 2 | the reviewers' favourite gate; Adaptive Decay "works beautifully" on toms; a longer decay "more natural-sounding" | documented: ML hit detection; decay scaled by each hit's velocity; per-hit clipper (not liked: "I didn't love the sound of the clipping") [6], [7] | **missing** adaptive decay (GATE-10) |
| sonible smart:gate | as round 1 | as round 1 | as round 1 |
| Logic, Cubase, Ableton stock | plain, clean | round 1 | equal; Ableton's lookahead is shorter |
| Kilohearts Gate, GVST GGate | free, simple | round 1 | better |
| **SSL channel strip gate/expander** (sound) | the console drum gate: Pro-G's Classic style copies "vintage, high end mixer channel strips", for drums; a "punchy … fast gating" sound on the 4000 B | documented: attack 1.5 ms per 40 dB, Fast 100 µs per 40 dB (a rate, linear in dB); Release interacts with Range; Hold; hysteresis; Expand is 2:1 [4], [5] | equal in controls; our opening is in dB like SSL's but over a fixed time, not a rate; S1 makes the front of the hit audible sooner than either |
| **Acon Digital DeBleed:Drums** (sound) | "sounds better than a gate across that mortally wounded snare"; "very natural" | spectral bleed reduction in place of a gate [8], [9] | **missing**: a different tool (spectral); out of scope for Gate |

## 4. Sound mistakes

Only those round 1 didn't list.

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| An opening curve in dB over a 120 dB span | the hit's first 61 % of Attack is muted and the rise is steeper than set: clicks and lost impact | **MISTAKE** `GateDsp.cpp:513-519` | [1], [2], model |
| A noise or side signal on a different envelope from the gated sound | the noise is heard as a separate tail | **MISTAKE** `:1305`, `:1335` | model |
| A curve floor that jumps at the end of the Range knob | the audible release changes by a fifth across one knob step | **MISTAKE** `GateDsp.h:27-28`, `:495` | model |

## 5. Proposed items

All are new-instance changes through Gate's next DSP revision (revision 2; P6-CORE-1), unless they add a parameter. Each goes through section 5 of `docs/phase6.md` (A/B, then blind ABX).

**P6-GATE-S1. Open in linear gain.** Better for everyone if the A/B agrees. Priority: high (the default has Lookahead off). Effort: S, plus the retrigger mapping. CPU: none (the opening needs no `pow`). No parameter. The opening follows `floor + (1 − floor) × shaped` in linear gain; the release keeps today's dB curve. A retrigger during the release starts the opening at the position whose gain matches. Duck mode mirrors it (its ducking edge in linear gain, its recovery in dB). A/B: a close-miked kick and a snare with spill, Lookahead off, Attack 0.5, 2 and 5 ms, Range −inf, today against the fix. Test: a 60 Hz tone opened at its peak at Attack 2 ms, energy above 1 kHz under −60 dB (−43 dB today); at Attack 5 ms, −20 dB reached within 1.1 ms (3.7 ms today); no gain step on a retrigger half-way through a release.

**P6-GATE-S2. Noise follows the gate's gain.** Better for everyone if the A/B agrees. Priority: medium. Effort: S. CPU: none. Noise × the gain written to the ring (the most open band's), and in Duck mode × the duck's depth. A/B: a snare with Noise at −20 dB, Release 100 and 300 ms, Range −inf and −20 dB. Test: at Range −inf, Noise and audio 20 dB down within 1 ms of each other.

**P6-GATE-S3. −inf continuous with −79 dB.** Better for everyone. Priority: low. Effort: S. CPU: none. The −inf curve becomes the −80 dB curve less its floor (§2), still exact 0 when shut. Makes the audible release at −inf a fifth longer than today, as long as at −79. A/B: toms with cymbal spill, Release 100 ms, Range −inf, today against the fix. Test: time to −40 dB at Release 100 ms within 1 ms between Range −79 and −inf.

**P6-GATE-S4. Adaptive decay raised (GATE-10).** Taste. Priority: medium (from low). No new work here: the gate most praised for its sound in 2026 reviews is praised for exactly this [7]. A/B as in round 1, on toms.

**P6-GATE-S5. A soft knee for the expander.** Taste. Priority: low. Effort: S. Needs a parameter (Knee, appended; default 0 dB keeps today's). CPU: none (a quadratic in the knee region, as Soul Comp's knee). As Pro-G's Knee [3]. A/B: a vocal with breaths, Ratio 2:1 and 4:1, Range −20 dB, knee 0 against 10 dB.

**Changes to round 1's items from the sound view.**
- GATE-10 (adaptive decay) rises to medium (S4).
- GATE-8 (De-bleed from complementary outputs) stays medium and is a sound fix: today a wanted tone just above the Highpass counts as bleed.
- GATE-14 (a 10 ms lookahead) stays low, but S1 matters most without lookahead, which a shorter one would make easier to leave on.
- GATE-2, 3 (revision 1) are unchanged; S1 to S3 don't touch the detector.

## 7. The user's review (8 December 2026)

All five approved: S1 (open in linear gain), S2 (Noise follows the gain), S3 (−inf continuous with −79 dB), S4 (GATE-10 raised to medium) and S5 (expander Knee). Each gets its design note first; the sound changes go through section 5's A/B and ABX.

## 6. Sources

1. Sound On Sound, "Using Your DAW's Gates & Expanders" (attack "as fast as possible without causing a click"; slow-attack sounds distorted by abrupt opening): https://www.soundonsound.com/techniques/using-your-daws-gates-expanders
2. ProSoundWeb, "Audio Concepts: The Usage Of Gates Explained" (R. Izhaki; response times as a rate per 10 dB, so Range sets the time; steep rises generate high frequencies; a kick's character in its first cycle; lookahead keeps it): https://www.prosoundweb.com/audio-concepts-the-usage-of-gates-explained/
3. FabFilter, Pro-G help, "Time controls, style and knee" (styles, program-dependent attack and release, Release "to close and reach maximum gain reduction", Knee, lookahead): https://www.fabfilter.com/help/pro-g/using/timecontrols
4. Solid State Logic, Channel Strip 2 user guide (gate: hysteresis "allows instruments to decay more naturally", Release interacts with Range, attack 1.5 ms per 40 dB, Fast 100 µs per 40 dB, Expand 2:1): https://support.solidstatelogic.com/hc/en-gb/articles/6887173070877-SSL-Channel-Strip-2-Plug-in-User-Guide
5. Solid State Logic, Channel Strip guide (4000 B "fast gating" for drums; a "logarithmic release curve"): https://solidstatelogic.com/channel-strip-guide
6. Sonnox, Oxford Drum Gate 2 (Adaptive Decay by hit velocity): https://sonnox.com/products/oxford-drum-gate-2
7. Production Expert, "Sonnox Drum Gate 2 Review" (three engineers; adaptive decay on toms; the clipper): https://www.production-expert.com/production-expert-1/sonnox-oxford-drum-gate-2-expert-review
8. Production Expert, "If You're Struggling To Mix Real Drum Recordings You Have To Hear This!" (DeBleed:Drums against a gate): https://www.production-expert.com/production-expert-1/if-youre-struggling-to-mix-real-drum-recordings-you-have-to-hear-this
9. Real Gear Online forum, Acon Digital Drum Production Suite ("very natural"): https://realgearonline.com/thread/19022/acon-digital-drum-production-suite
