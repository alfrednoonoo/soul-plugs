# Soul TS: Phase 6 sound review

Round 2 of Phase 6 (`../BRIEF.md`, "Round 2"): sound first, then performance and efficiency. Round 1 (`../ts.md`) is reused for CPU, the hot spots and the list of leaders; its items are referred to by number. Revision 1 holds TS-5 (CORE-8) only; TS-1 (the 25 ms hold) and TS-6 (Dry's phase with Clip) were left for step 5. Notes only: nothing here is approved or built.

The three findings that matter most:

1. **A negative Sustain makes the tail hang, and with a short Length swell back** (§2, P6-TS-S1). The cut fades out over Length whatever the sound is doing (`TsDsp.cpp:197-204`). On a tom ringing 60 dB in 0.8 s, with Sustain −12 dB, at the default Length (180 ms) the output stops falling for about 100 ms (−16.7 dB at 150 ms, −17.1 dB at 200 ms). At Length 60 ms it rises again, by up to 1.0 dB in 20 ms. A cut held until the next hit makes the tail decay at the tom's own rate, 12 dB lower.
2. **The attack boost modulates the bass under it** (§2, S2). The boost is applied to the whole spectrum, so a bass note held under four kicks at Attack +12 dB gets energy over 200 Hz at −19.6 dB of the note, and the low end of each hit rises 6.4 dB. Applying the boost above 150 Hz through a 6 dB/oct split (`x + (g − 1)·HP(x)`, no band-splitting) gives −31.5 dB and +2.7 dB with the same click. This is what users praise in elysia nvelope ("keeps the weight and power of the low end where the SPL starts to get 'clicky'") and in Oxford Envolution's frequency weighting.
3. **Round 1's two step-5 items are sound items** (§5). TS-1 (bass ripple: −29 dB THD on a 20 Hz sub at the defaults) stays high. TS-6 (−10.5 dB at 18 kHz with Dry up and Clip at 2x) rises to medium, since parallel shaping is how the praised shapers are used.

Python checks are in `ts-sound-model.py`, beside this file: a line-by-line port of `gainDbFor` with Link on, TS's defaults (Speed 8 ms, Length 180 ms, Sensitivity 60 %, Dead band 1 dB, Medium), at 48 kHz.

## 1. What shapes the sound

In signal order. `plugins/ts/src/TsDsp.cpp` unless named. Round 1 §1 has the full block list with costs.

| Block | What it does to the sound | Code |
|---|---|---|
| Detector filters | what counts as a hit: 12 dB/oct HP and LP, off by default | `:229-240`, `:353-359`, CORE-8 |
| Level envelope | peak of |x|, instant up, 10 ms down | `:163`, `:146` |
| Followers | fast (0.1/20 ms) and slow (Speed/20 ms) in dB; peak memory falling 6 dB/s | `:166-168`, `:147-151` |
| Transient amount `a` | (fast − slow − Dead band) / span, span 12 dB at Sensitivity 0 % to 3 dB at 100 % | `:170-174` |
| Sustain amount `s` | (peak − fast − Dead band) / span, × a window falling to 0 over Length in Contour's shape | `:194-204` |
| Pump | a dip of up to 12 dB after each attack, decaying over Length | `:206-208` |
| Gain | Attack × a + Sustain × s − Pump, in dB, applied to the whole signal (or Mid or Side) | `:208`, `:381-383` |
| Clip output | linear to −6 dBFS, a quadratic knee reaching 0 dBFS at +3.5 dBFS, flat above; oversampled 2x or 4x | `:41-52` |
| Wet, Dry | Dry is a pure delay of the latency | round 1 TS-6 |

## 2. Best-sounding methods

CPU is against Soul Comp at its defaults (48 kHz, 128 samples), where TS is 0.59x at its defaults.

| Block | Ours | Method judged best for sound | Why (who says so) | CPU against ours | Verdict | Source |
|---|---|---|---|---|---|---|
| Negative Sustain over time | the cut fades out over Length regardless of the tail: the tail stalls (default) or swells (short Length) | SPL: a negative sustain shortens the decay; Envolution's sustain has its own hold and attack so "only the decay part of the waveform is treated" | a shortened tail should keep falling | none | **should change** (S1) | [1], [3], model |
| Where the boost applies | the whole spectrum (or Mid or Side) | weighted by frequency: nvelope's Dual Band (attack above Freq A, sustain below Freq S) and SC A; Envolution's Tilt (6 dB/oct by default) and Focus "without the usual band-splitting" | nvelope "very clean, doesn't choke or get artefact-sy", "keeps the weight and power of the low end"; Envolution's Tilt minimises "side-effects on cymbals" | one 1st-order filter per channel: under 3 % of TS | **taste** (S2), medium | [2], [3], [4], model |
| Gain edge at a hit | the boost rises in 0.17 ms (8 samples), no smoothing | Envolution: a transient attack that lets "some of the existing transient … pass through"; a speed control on the boost | | | fine: the edge adds −67 dB of high end to a bass under the kick; smoothing the rise over 1 ms only loses 2 dB of click | [3], model |
| Level envelope on bass | 10 ms release, no hold | a hold of a bass period | | | **should change**, as round 1 (TS-1, high) | round 1 |
| Clip output | knee from −6 dBFS, flat (hard) from +3.5 dBFS | Envolution's Warmth: saturation that takes "peak input signals up to +6dBFS … without the sound of hard clipping"; nvelope's Auto Gain | a raised attack routinely passes +3.5 dBFS (a −6 dBFS kick at Attack +12) | none | **taste** (S3), with LIMIT-S6 | [3], [5], [2] |
| Dry with Clip oversampled | a pure delay against the IIR half-bands' phase: −10.5 dB at 18 kHz at 2x | Dry through the same phase; Envolution runs "in a parallel routing configuration without … phase cancellation" | | | **should change**, as round 1 (TS-6, raised to medium) | [3], round 1 |
| Detection | fast minus slow follower in dB, level-independent | the same (SPL's differential envelopes) | | | best | round 1 [1] |
| Contour, Speed, Length, Pump | as built | Envolution: separate attack, hold and release for the transient envelope; hold and attack for the sustain envelope | | | fine; S1 adds what matters for negative Sustain | [3] |
| Multiband | none | Neutron, Punctuate (critical bands); a KVR user: "Multiband shapers are weird to me.. unnatural" | | | as round 1 (TS-7, step 6); S2 gets most of it without bands | [6] |

**Negative Sustain (should change, S1).** `s` is the decay depth (peak memory minus the fast follower, over the span) times a window that falls to 0 over Length (`:194-204`). For a positive Sustain the window is what stops it lifting the noise between hits (`docs/ts-manual.md`, SUSTAIN). For a negative one it lets the cut go while the tail is still sounding. From the model, a tom (110 Hz, 60 dB in 0.8 s), Sustain −12 dB, output level relative to the hit:

| Time after the hit | 20 ms | 50 | 100 | 150 | 200 | 300 | 400 | Largest 20 ms change from 30 ms on |
|---|---|---|---|---|---|---|---|---|
| Length 180 ms (default) | −1.5 | −6.1 | −13.7 | −16.7 | −17.1 | −22.5 | −30.0 | −0.17 dB (the tom alone falls 1.50) |
| Length 60 ms | −1.5 | −6.1 | −9.2 | −11.2 | −15.0 | −22.5 | −30.0 | **+0.99 dB** |
| A: the cut lets go no faster than the level falls, 60 ms | −1.5 | −6.1 | −9.4 | −11.2 | −15.0 | −22.5 | −30.0 | +0.04 dB |
| B: the cut held to the next hit | −1.5 | −6.1 | −16.0 | −23.2 | −27.0 | −34.5 | −42.0 | −1.50 dB |

A removes the swell but keeps the stall; it keeps Length's meaning. B gives the tail its own decay, 12 dB lower, which is what a shorter sustain sounds like on SPL's design [1]. With B Length has no role for a negative Sustain, unless it becomes how long the cut takes to grow in, as Envolution's sustain attack. B must also let the cut go over a short time at the next hit (about 1 ms, under the new attack), not in one sample. The design note should A/B both. The Room tame preset (Sustain −8, Length 300 ms) is the main user.

**Frequency-weighted boost (taste, S2).** `out = x + (g − 1)·HP(x)` sums back to the input exactly at `g = 1`, needs no crossover and adds no latency. A 1st-order high-pass is required: a 2nd-order one at 150 Hz turns the boost into a −2.0 dB cut under 150 Hz through its phase, where a 1st-order gives +2.7 dB (full range +6.4 dB). The model's bass note held under four kicks, Attack +12 dB: energy over 200 Hz −19.6 dB of the note full range, −31.5 dB above 150 Hz. The kick's click over 2 kHz rises by +11.9 dB in all three. Round 1's TS-1 doesn't touch this: it removes the ripple of a steady bass, not the modulation by each hit. The same weighting the other way (Sustain below a frequency, as nvelope's Freq S) is the matching half; one control with a choice is the design note's question.

## 3. The leaders' sound

Round 1's leaders (`../ts.md` §4), plus three praised mainly for their sound. "Ours" judges sound, not features.

| Plugin | What people hear | How it's made | Ours |
|---|---|---|---|
| SPL Transient Designer | the classic; on the low end it "starts to get 'clicky'" next to nvelope | differential envelopes, full range [1] | equal in principle; **worse** on negative Sustain (S1) |
| NI Transient Master | "something musical about that plug-in" | round 1 | equal |
| Waves Smack Attack | for drums "it protects the naturalness" | attack and sustain shapes, duration (round 1) | equal on Length and Contour |
| iZotope Neutron | "probably one of the best. It adds latency though" | round 1 | equal; latency ours only with Lookahead |
| Kilohearts, Flux BitterSweet, stock shapers | free and stock; Kilohearts liked in KVR's thread | round 1 | equal |
| **elysia nvelope** (sound) | "smokes both the UA/bx versions of the SPL", "very clean, doesn't choke or get 'artefact-sy'"; "keeps the weight and power of the low end" | documented: Full Range with SC A (less bass influence on attack); Dual Band: attack above Freq A, sustain below Freq S, through a filter mixer; Auto Gain for the peaks; 4x oversampling under 50 kHz [2] | **missing** the frequency weighting (S2) |
| **Sonnox Oxford Envolution** (sound) | "holy crap, that plug in is incredible"; SOS: "an excellent tool" | documented: transient attack, hold, release; sustain hold and attack; frequency weighting by Tilt or Focus with no band-splitting, so parallel use is phase-safe; Warmth saturation to +6 dBFS; time constants adapted to the input [3], [5] | **missing** frequency weighting (S2) and a softer clip (S3); **worse** on parallel phase with Clip on (TS-6) |
| **Softube Transient Shaper / Console 1's SSL shape** (sound) | "God that one is so good … I can dial it in so fast"; a KVR user found it best as a transient splitter | not documented here | not judged |

## 4. Sound mistakes

Only those round 1 didn't list.

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| A sustain cut released on a timer while the tail still sounds | the tail stops decaying, or swells back | **MISTAKE** `TsDsp.cpp:197-204` | model |
| An attack boost on the whole spectrum by default | the bass under each hit is modulated; the low end jumps with every hit | by design (no option) | [2], [4], model |
| A clipper that goes flat 3.5 dB over its ceiling on a boosted attack | hard clipping on the peaks it exists to round | `TsDsp.cpp:41-52` | [5] |

## 5. Proposed items

All are new-instance changes through TS's next DSP revision (revision 2; P6-CORE-1), unless they add a parameter. Each goes through section 5 of `docs/phase6.md` (A/B, then blind ABX).

**P6-TS-S1. A negative Sustain never lets the tail rise.** Better for everyone. Priority: high. Effort: S (A) or M (B, with how Length then reads). CPU: none. No parameter. Candidates A and B of §2; the design note models both with each Contour and the Room tame preset. Positive Sustain is unchanged. A/B: a tom and a snare with room, Sustain −8 and −12 dB, Length 60, 180 and 300 ms, today against A and B. Test: the model's tom at Length 60 ms, no 20 ms rise after 30 ms (+0.99 dB today); positive Sustain renders as revision 1.

**P6-TS-S2. Attack focused above a frequency.** Taste. Priority: medium. Effort: S. Needs a parameter (appended: Attack focus, Off by default, 50 Hz to 1 kHz; perhaps Sustain focus as nvelope's Freq S), approval. CPU: a 1st-order filter per channel, under 3 % of TS. `out = x + (g − 1)·HP₁(x)`. A/B: a kick and bass loop and a full drum bus, Attack +8 and +12 dB, full range against focus at 120 and 200 Hz. Test: at Attack 0 the output is bit-identical; the model's bass under four hits, over 200 Hz under −30 dB of the note (−19.6 dB full range).

**P6-TS-S3. A softer Clip output.** Taste. Priority: low. Effort: S. Needs a parameter or a second curve (approval). CPU: none. A curve that reaches 0 dBFS at +6 dBFS (as Envolution's Warmth) instead of +3.5, shared with LIMIT-S6. A/B: a snare at Attack +12, Clip on, today's knee against the softer one.

**Changes to round 1's items from the sound view.**
- TS-1 (the 25 ms hold) stays high. The model also shows it softens the attack boost's tail (4.89 to 3.52 dB 10 ms after a kick at Attack +12): its design note must check Speed still reads as set.
- TS-6 (Dry's phase with Clip oversampled) rises to medium: the praised shapers are used in parallel.
- TS-7 (two bands) stays in step 6; S2 gets most of its sound without a crossover.

## 7. The user's review (8 December 2026)

Approved: S1 (both candidates modelled, the A/B and ABX choose between A and B), S2 (Attack focus, Off by default), S3 (softer Clip, shared with LIMIT-S6), TS-1 kept high and TS-6 raised to medium. Each gets its design note first; the sound changes go through section 5's A/B and ABX.

## 6. Sources

1. Sound On Sound, SPL Transient Designer review (round 1 [1]): https://www.soundonsound.com/reviews/spl-transient-designer
2. elysia / Plugin Alliance, nvelope plugin manual (Full Range with SC A, Dual Band: attack above Freq A and sustain below Freq S through a filter mixer, "material which tends to produce unwanted artifacts in Full Range mode", Auto Gain, oversampling): https://files.plugin-alliance.com/products/elysia_nvelope/elysia_nvelope_manual.pdf
3. Sound On Sound, Sonnox Oxford Envolution review (P. White: transient attack, hold, release; sustain hold and attack; Tilt and Focus "without the usual band-splitting", parallel without phase cancellation; Warmth to +6 dBFS): https://www.soundonsound.com/reviews/sonnox-oxford-envolution
4. UAD forum, "What's Your Favorite Transient Shaper Plugin?" (nvelope "smokes" the SPL versions, "very clean", "keeps the weight and power of the low end where the SPL starts to get 'clicky'"; Envolution "incredible"; Smack Attack "protects the naturalness"; Transient Master "musical"; Console 1's shape): https://uadforum.com/community/index.php?threads/whats-your-favorite-transient-shaper-plugin.43118/
5. Sonnox, Oxford Envolution user guide (Warmth: peaks up to +6 dBFS "without the sound of hard clipping"): https://dload.sonnoxplugins.com/pub/plugins/UserGuides/Oxford%20Envolution%20User%20Guide.html
6. KVR forum, "What is your favorite transient shaper?" (Neutron "one of the best" with latency; multiband "unnatural"; Softube best as a splitter): https://www.kvraudio.com/forum/viewtopic.php?t=605735
