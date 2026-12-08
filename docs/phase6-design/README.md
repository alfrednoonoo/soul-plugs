# Phase 6 design notes: the batch

You chose on 8 December 2026 to approve every Phase 6 design note still owed as **one batch**, written one note per plugin. Each note covers everything approved for that plugin:

- its round-2 sound items, from section 7 of each `research/phase6/sound/<name>.md` (8 December 2026);
- its step-6 items, which add parameters (decision 3 of `docs/phase6.md`);
- any step-5 items those items touch.

Step-5 items that touch nothing else were already approved with the plan and need no new note. Where a note adds or changes controls, its mockup comes with it (CLAUDE.md, "Mockups").

No code is written for any of these until the whole batch is approved. Each note ends with its decisions for you, with a recommendation for each.

| Note | Covers | Status |
|---|---|---|
| [`core.md`](core.md) | step 4: CORE-3, FIR-1 to 3, EQ-5, VERB-1 (and VERB-5), MULTICOMP-6 to 8, MULTICOMP-S2 | draft, 8 December 2026 |
| [`comp.md`](comp.md) | S1 to S6; COMP-7 and COMP-9 proposed dropped; mockup 79 (Follow GR) | draft, 8 December 2026 |
| [`sature.md`](sature.md) | S1 to S4, SATURE-6; S5 only if S1 isn't enough; mockup 80 (a Response tab) | draft, 8 December 2026 |
| `exciter.md` | | to write |
| `verb.md` | | to write |
| `room.md` | | to write |
| `chorus.md` | | to write |
| `delay.md` | | to write |
| `harmony.md` | | to write (mockup: per-voice Formant) |
| `multicomp.md` | | to write |
| `limit.md` | | to write |
| `gate.md` | | to write |
| `ts.md` | | to write |
| `ds.md` (with DS-Mini) | | to write |
| `eq.md` | | to write |
| `fir.md` | | to write (mockups: S4, S5) |
| `kicker.md` | | to write |

Order: the first eight plugins as in round 2, then the other nine, four notes per session (user, 8 December 2026). Each note's model is beside it (`<plugin>-model.py`); mockups are in `reference/phase6/`, drawn by scripts in `design/phase6-mockup-src/` on the latest screenshots.
