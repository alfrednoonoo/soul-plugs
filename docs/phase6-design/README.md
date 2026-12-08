# Phase 6 design notes: the batch

You chose on 8 December 2026 to approve every Phase 6 design note still owed as **one batch**, written one note per plugin. Each note covers everything approved for that plugin:

- its round-2 sound items, from section 7 of each `research/phase6/sound/<name>.md` (8 December 2026);
- its step-6 items, which add parameters (decision 3 of `docs/phase6.md`);
- any step-5 items those items touch.

Step-5 items that touch nothing else were already approved with the plan and need no new note. Where a note adds or changes controls, its mockup comes with it (CLAUDE.md, "Mockups").

No code is written for any of these until the whole batch is approved. Each note ends with its decisions for you, with a recommendation for each.

| Note | Covers | Status |
|---|---|---|
| [`core.md`](core.md) | step 4: CORE-3, FIR-1 to 3, EQ-5, VERB-1 (and VERB-5), MULTICOMP-6 to 8, MULTICOMP-S2 | recommendations approved, 8 December 2026 |
| [`comp.md`](comp.md) | S1 to S6; COMP-7 and COMP-9 proposed dropped; mockup 79 (Follow GR) | recommendations approved, 8 December 2026 |
| [`sature.md`](sature.md) | S1 to S4, SATURE-6; S5 only if S1 isn't enough; mockup 80 (a Response tab) | recommendations approved, 8 December 2026 |
| [`exciter.md`](exciter.md) | S1 to S3, EXCITER-5 (taken by S1); S4 only if S1's blind test fails; EXCITER-6 proposed dropped; mockup 81 (Density, Harmonics only) | recommendations approved, 8 December 2026 |
| [`verb.md`](verb.md) | S1 (Air, generator and library) to S4; VERB-11 proposed dropped; mockups 82 and 83 (Air) | recommendations approved, 8 December 2026 |
| [`room.md`](room.md) | S1 to S3, ROOM-5 (Random mod); ROOM-7 proposed dropped; mockup 84 (Random mod) | recommendations approved, 8 December 2026 |
| [`chorus.md`](chorus.md) | S1 to S5; CHORUS-4 and 5 left in step 5 | recommendations approved, 8 December 2026 |
| [`delay.md`](delay.md) | S1, S2 (off the grid), DELAY-8 (Flutter); DELAY-11 proposed dropped; mockups 85 and 86 | recommendations approved, 8 December 2026 |
| [`harmony.md`](harmony.md) | S1, S2 with HARMONY-8 (per-voice Formant), S3 (Follow vibrato); HARMONY-9 left out; mockup 87 | recommendations approved, 8 December 2026 |
| [`multicomp.md`](multicomp.md) | S1 to S8 (S2 in `core.md`); MULTICOMP-10 and 12 proposed dropped; mockup 88 (a Band drawer page) | recommendations approved, 8 December 2026 |
| [`limit.md`](limit.md) | S1 to S3, S5, S6, LIMIT-10 (Coupled); LIMIT-8 and 9 proposed dropped; mockups 89 and 90 | recommendations approved, 8 December 2026 |
| [`gate.md`](gate.md) | S1 to S3 (with GATE-8), S5 (Knee), GATE-10 (Hit decay), GATE-11, GATE-14; mockup 91 (an Extra drawer page) | recommendations approved, 8 December 2026 |
| [`ts.md`](ts.md) | S1 (A or B), TS-1, TS-6, S2 (Attack focus), S3 (Clip curve); TS-7 proposed dropped; mockup 92 | recommendations approved, 8 December 2026 |
| [`ds.md`](ds.md) (with DS-Mini) | S1 to S4, DSMINI-S1, DSMINI-2, DS-7; DS-8 and DS-10 proposed dropped, DS-9 measured first; mockup 93 (Auto release) | recommendations approved, 8 December 2026 |
| [`eq.md`](eq.md) | S1 to S7, EQ-6 (lengths, Hann), EQ-10 if measured; EQ-7 proposed dropped; mockup 94 (Bell shape) | recommendations approved, 8 December 2026 |
| [`fir.md`](fir.md) | S1 to S5; S2 capped at 200 ms after the larger sizes were modelled; FIR-7's first model recorded; mockup 95 (realised curve, Reduce artifacts greyed) | recommendations approved, 8 December 2026 |
| [`kicker.md`](kicker.md) | S1 (onset on the band's rise), KICKER-1 (peak over 25 ms, chosen over Plinth's), S2 to S5; mockup 96 (Lookahead, Boost length) | recommendations approved, 8 December 2026 |

Order: the first eight plugins as in round 2, then the other nine, four notes per session (user, 8 December 2026). Each note's model is beside it (`<plugin>-model.py`); mockups are in `reference/phase6/`, drawn by scripts in `design/phase6-mockup-src/` on the latest screenshots.
