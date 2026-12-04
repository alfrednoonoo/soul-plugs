# Phase 6 research brief: DSP review of every plugin

The user, 29 November 2026. Phase 6 is a review, not new plugins. For each of the seventeen Soul Plugs, answer three questions, and turn each answer into proposed items. **This pass writes notes only: no code is changed.** Each item is later approved by the user, then built.

## The three questions

1. **Is our DSP done the usual way, and is that the best way?** For each DSP block of the plugin (detector, filters, gain computer, oversampling, delay lines, FFT framing, smoothing, and so on), find how it's usually built (textbooks, papers, well-known open-source code, DSP forum consensus) and what the best current method is. Judge ours against both, **mainly for performance and efficiency** (CPU per sample, memory, cache use, latency), then for quality. If ours isn't the best way, propose the change.
2. **What sets the category's leaders apart?** Pick up to 5 of the most used **paid** plugins and up to 5 of the most used **free** plugins in the category. Third-party plugins and DAW stock plugins (Logic, Ableton Live, Pro Tools, Cubase, FL Studio, Studio One) both count. **Leave out REAPER's own plugins (ReaComp, ReaEQ, ReaVerb …): the project never references Cockos.** Say why each counts as most used (poll, best-seller list, survey, with source). For each, say what sets it apart, and how it implements that, from vendor manuals, papers, patents, interviews or developer posts (mark what is inferred rather than documented). Then judge critically: do we have that feature, and is ours equal, better or worse? Missing features and worse implementations become items.
3. **Rookie and common mistakes.** Search thoroughly for the mistakes plugin makers make in this category's DSP (forums such as KVR's DSP and plugin development forum, the JUCE forum, music-dsp, Gearspace, papers, talks such as ADC, blog posts by developers). List them, then check our code for each: OK, mistake (with file and line), or not applicable. Mistakes become items.

## How to work

- **Read our implementation first, in the code**, not only the design note: `plugins/<name>/` and the `fancy-core/include/fancy/dsp/*.h` (and `fancy-core/src/`) files it uses. The design note is `docs/<name>.md`, whose "As built" sections say where the code differs from the plan. CPU figures are in `docs/measurements/` and `docs/research/bench-*.md`; the CPU method is the ratio to Soul Comp at its defaults, at 48 kHz and 128 samples.
- **Build on earlier research, don't repeat it:** `docs/research/2026-11-market-report-detailed.md` (Phase 1 and 2 plugins against the leaders), `docs/research/new-plugins-features.md`, `docs/enhancements.md` (Phase 4, mostly built: check before calling a feature missing), `docs/research/harmony-survey.md`.
- **Verify every claim about our code by reading it**, and cite `path:line`. Never guess what the code does. If a claim about a competitor isn't documented, say it's inferred.
- Cite a URL for each outside claim. Prefer vendor manuals, papers and developer posts over affiliate roundups (use those only to tell who the leaders are).
- Python models are in `docs/research/*-model.py`; you may write and run small Python checks of your own in your scratch directory (not in the repo). There is no C++ compiler on this machine: don't try to build.
- **Do not edit any file outside `docs/research/phase6/`, and do not commit.** Write one file per plugin: `docs/research/phase6/<name>.md` (names: comp, multicomp, limit, gate, ts, ds, ds-mini, eq, fir, exciter, sature, kicker, delay, chorus, verb, room, harmony, and `core.md` for the shared library).
- Prose uses the Soul names ("Soul Comp"); code identifiers stay as they are (`fancy::`, `FancyProcessor`). Plain, direct English; short sentences.
- Never put the user's name, e-mail or project details in a web search.

## Project constraints each proposal must respect

- Real-time rules (`CLAUDE.md` §4): no allocation, locks, I/O or logging on the audio thread; smoothing of every continuous parameter; `ScopedNoDenormals`; reported latency; 44.1 to 384 kHz and blocks of 1 to 8192 samples; soft bypass; versioned state.
- **Saved projects must render bit-identical.** The user's rule for Phase 6: a faster or better engine that changes the output, even by float rounding, becomes the default for new instances, and projects saved before it keep the old path, chosen by `stateVersion`. So mark every proposal **bit-exact** (no output change, can ship freely) or **changes output** (needs the old path kept).
- Adding a parameter or changing the visible layout needs the user's approval: mark such proposals.
- A new dependency needs approval: mark it.

## What each file must contain

```
# Soul <Name>: Phase 6 DSP review

## 1. What ours does
Each DSP block, in signal order, with path:line, its cost where measured, and its latency.

## 2. Usual and best methods
A table: block | ours | usual method | best known method | verdict (best / fine / should change) | source.
Then a paragraph per "should change".

## 3. Performance
Concrete hot spots found in the code: per-sample transcendental calls (exp, log, pow, sin, tan), coefficients recomputed per sample with no need, branches or virtual calls in inner loops, denormal risks, unnecessary double precision or copies, work done for disabled features, cache-unfriendly layouts, missed SIMD, oversampling applied wider than needed. For each: path:line, estimated gain, bit-exact or changes output.

## 4. The leaders
Paid (up to 5) and free (up to 5): name, why it counts as most used (source), what sets it apart, how it's implemented (documented / inferred, source), ours: equal / better / worse / missing, and why.

## 5. Common mistakes
A table: mistake | why it matters | ours (OK / MISTAKE path:line / n.a.) | source.

## 6. Proposed Phase 6 items
Numbered P6-<NAME>-1 …, each with: kind (performance / correctness / quality / feature), priority (high / medium / low), effort (S / M / L), bit-exact or changes output, needs approval (parameter / layout / dependency) or not, expected gain, and the test that would prove it. Order by priority.

## 7. Sources
```

Be thorough: depth matters more than speed. If the evidence says ours is already the best way, say so plainly; don't invent items.

# Round 2: the sound pass

The user, 4 December 2026. The first round judged each method mainly by CPU and correctness, so its "best method" means best for efficiency, not best for sound. Round 2 asks the same review questions again with a new order of judgement: **first, which DSP sounds most musically pleasing; then performance and efficiency, which still matter.** A method that sounds better but costs much more isn't automatically the answer: say what the gain is worth against the cost, and look for the cheapest method that reaches the sound. Notes only, no code, as in round 1.

## What is reused and what is searched again

- **Q1, sound first.** For each DSP block, find which method sounds best and why, and compare ours. The efficiency findings of round 1 (section 2's CPU verdicts, section 3's hot spots and their measurements) stay as they are: **don't search them again**, cite them from `docs/research/phase6/<name>.md`. Search only for the sound side: what listeners, mixing engineers and developers say sounds better, and what the papers on perception show (aliasing audibility, detector and release shape, saturation curves, echo density, modulation, pitch-shift artefacts, and so on).
- **Q2, the sound half.** Keep round 1's list of leaders and the sources for why they count as most used: **don't search that again.** Add up to three plugins praised mainly for their sound even if they aren't among the most used, with the source for that praise. For each leader, find what people hear in it (blind shootouts, reviews, forum consensus, interviews) and how that sound is made (documented or inferred, with sources). Then judge ours: equal, better, worse or missing, by sound.
- **Q3 is not repeated.** Round 1's common mistakes are about correctness and haven't changed. Only add a mistake if it's about sound (for example a release curve known to pump, or a saturation curve known to sound harsh) and round 1 didn't list it.

## Judging and proposing

- Research can only find candidates; the user's ears decide, through section 5 of `docs/phase6.md` (FancyBench A/B, then blind ABX). Each proposal names the clip type and settings an A/B should use.
- Mark each proposal **better for everyone** (a new default for new instances, through the plugin's next DSP revision) or **a matter of taste** (better as an option: a new parameter or mode, which needs the user's approval).
- Give each proposal's CPU cost: measured where round 1 measured it, otherwise estimated against Soul Comp at its defaults (48 kHz, 128 samples), and say whether a cheaper method gets most of the sound.
- Don't propose again what round 1 already proposed or what step 3 built (each plugin's "Phase 6" and *As built* sections): refer to its item number instead, and say if the sound view changes its verdict.
- Round 1's rules all still apply: read the code first and cite `path:line`, a URL for each outside claim, bit-exact or changes output, saved projects keep their sound, no user details in searches, no edits outside `docs/research/phase6/`.

## Files and order

One file per plugin, `docs/research/phase6/sound/<name>.md`, leaving round 1's files as they are:

```
# Soul <Name>: Phase 6 sound review

## 1. What shapes the sound
Each block that colours the sound, in signal order, with path:line.

## 2. Best-sounding methods
A table: block | ours | method judged best for sound | why (who says so) | CPU against ours | verdict (best / fine / should change / taste) | source.
Then a paragraph per "should change" or "taste".

## 3. The leaders' sound
Round 1's leaders plus up to three praised for their sound: what people hear, how it's made, ours equal / better / worse / missing.

## 4. Sound mistakes
Only those round 1 didn't list.

## 5. Proposed items
Numbered P6-<NAME>-S1 …, each with: better for everyone or taste, priority, effort, CPU cost, needs approval or not, and the A/B clip and settings that would test it. Ordered by priority.

## 6. Sources
```

All seventeen plugins (user). The first eight, in this order: Comp, Sature, Exciter, Verb, Room, Chorus, Delay, Harmony. Then MultiComp, Limit, Gate, TS, DS, DS-Mini, EQ, FIR, Kicker. One or two plugins per session.
