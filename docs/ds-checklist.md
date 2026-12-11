# Fancy DS: 5-minute REAPER check

## Install

1. Close REAPER, then in the project folder run `.\scripts\get-latest.ps1`.
2. Open REAPER and go to Options > Preferences > Plug-ins > VST, then click **Re-scan**.
3. Add **Fancy DS** to a vocal track with plenty of "s" sounds.

## Look

- [ ] The title strip reads **FANCY DS** with DS in green, and the window matches `reference/phase3/17__ds_mockup.png`: Detector and Mode on top, Threshold and GR on the left, the history over the frequency ruler, the DETECTION and REDUCTION cards, the footer, and Out and Gain on the right.
- [ ] Under the Threshold meter: **-28.0 dB**, with **relative** under it. Untick Relative threshold: "relative" goes away.
- [ ] The I/O pill reads **2/2**.

## De-essing

- [ ] Play the vocal: the GR meter and the green fill at the top of the history move on the "s" sounds, and hardly at all on vowels. The "s" sounds are softer and the voice isn't dull or lispy.
- [ ] Tick **Listen**: you hear mostly the "s" sounds, the checkbox is filled green, and the title strip reads **FANCY DS** followed by a green **LISTENING** tag. Drag the blue handle on the ruler: what you hear moves up and down in pitch. Drag the green bar's edge: the band gets wider or narrower, and Width follows.
- [ ] With Listen still on, close the plugin window: the vocal sounds normal again. Open the window: Listen is unticked and the tag is gone.
- [ ] Tick Listen, save the project, and reopen it: Listen is off. Tick it, pick a preset: Listen is off.
- [ ] Tick Listen, then press Ctrl+Z and switch A and B: Listen stays on, and Ctrl+Z undoes your last real change instead. Untick Listen.
- [ ] Open the track's envelope list (the Envelopes button): Listen isn't there.
- [ ] Click in the history: the green Threshold line jumps there, and the Threshold handle moves with it.
- [ ] Turn Range to 0 dB: nothing is cut. Back to -12.
- [ ] Lower the item's volume by 12 dB (its volume handle, which comes before the FX) with Relative threshold on: the "s" sounds are still caught about as much.
- [ ] Switch **Wide**: the whole voice dips on each "s", not just the highs. Back to **Split**.
- [ ] Switch **Shelf**: the bar on the ruler runs from Freq to 20 kHz, and Width is locked: clicking it shows a hint. Back to **Band**.
- [ ] Untick **Link channels** on a stereo source with an "s" on one side only: the other side no longer dips.

## Sidechain

- [ ] Send another track to the plugin's channels 3/4, and pick **Sidechain L+R** in Detector: the cuts follow that track instead.

## EDIT drawer

- [ ] Click **⚙ EDIT**: the drawer shows Lookahead and Split filter. **Done** closes it.
- [ ] Set Lookahead to 2 ms while stopped: the plugin's latency in REAPER's FX chain changes, and the vocal is still in time with the other tracks.
- [ ] Set Split filter to **Linear phase** while stopped: the latency grows to about 53 ms, the vocal stays in time, and it still de-esses. Back to Minimum phase.

## Dual band (Phase 4 Wave 2)

- [ ] The top row shows **Band** with **High | Low** between Detector and Mode, as in `reference/phase4/52__ds_w2_mockup.png`. With Low's switch off, DS sounds as before.
- [ ] Click Low's switch on a vocal with "sh" and "ch" sounds: a yellow bar appears under the green one on the ruler, and yellow dips appear in the history on the "sh" sounds. The "sh" sounds soften; the vowels don't dull.
- [ ] Click **Low**: the Threshold meter, GR, Freq, Width and Range show Low's (-20 dB, 3.50 kHz, 1.0 oct, -9 dB) in yellow, and Band | Shelf dims. Click **High**: back to High's.
- [ ] Drag the yellow bar's handle and edges: Low's Freq and Width follow, and Low's tab is selected.
- [ ] Listen with both bands: you hear both the "s" and the "sh" being taken away.
- [ ] Switch **Wide**: the voice dips on "s" and on "sh". Switch Split filter to **Linear phase**: the latency is the same as with one band.
- [ ] Learn with both bands on: both thresholds move.
- [ ] Load **Vocal, s and sh**: Dual band is on. Turn Low's switch off while playing: no click.

## Presets, menus, undo, A/B and Compare

- [ ] The preset browser lists **Vocals** and **Mix**, and the ‹ › arrows step through the presets.
- [ ] Hovering a row in any menu shows a green bar at its left, and the current choice has a green check mark.
- [ ] Click the Freq value and type `7.5k`: Freq moves to 7.50 kHz.
- [ ] Move a control, click **↶**: it goes back. Set something on **B**, switch A and B while playing: no clicks.
- [ ] Click **≈ Compare**: you hear the input at about the same level. Click again to go back.
- [ ] The ON pill switches cleanly, and with it off the sound is the untouched vocal, in time, with and without Lookahead.
- [ ] Render the track (File > Render): it sounds the same as playback.
- [ ] Drag the window's corner to make it bigger and smaller: everything scales together, nothing overlaps.

## Learn, filter slope and ceiling (Phase 4 Wave 1)

- [ ] Open a project saved with v1.6.0 that uses Fancy DS: it loads and sounds as before, with every new setting off or at its default.
- [ ] Learn on a vocal: after 3 s only the sibilants are reduced.
- [ ] Slope 48 dB/oct ignores a bright guitar near the band that 12 dB/oct reacts to.
- [ ] Ceiling at -1 dBTP holds the output under it; Off is the old path.

## Reduce and Hiss mode (Phase 4 Wave 2, v1.7.1)

- [ ] Open a project saved with v1.7.0 that uses Fancy DS: it loads and sounds as before (Detection, Reduce Both).
- [ ] In the drawer, **Reduce** sits under Filter slope and Ceiling a row lower. On a mix with a centre vocal and wide cymbals (Detector Main Mid), Reduce **Mid**: the "s" sounds still come down and the cymbals no longer dip with them. **Side**: only the sides are cut. Switching while playing fades, with no click.
- [ ] Detection reads **Band | Shelf | Hiss**. On a hissy take, choose **Hiss**, Freq about 4 kHz, Threshold a few dB above the hiss: the gaps lose their hiss and the singing keeps its highs. Width, Relative threshold and Learn dim.
- [ ] In Hiss, a longer Release closes more slowly in the gaps; a longer Attack lets the highs back in more slowly.

## Phase 6 round 2 (v1.7.6)

- [ ] A project saved with v1.7.5 opens and sounds as before (same renders); a new Soul DS gets revision 3.
- [ ] On three vocals (bright female, male, fast rap or speech), at the defaults: the "s" sounds come down, the vowels keep their air, and the syllable after each "s" isn't dipped. Release 5 ms lets go right after the "s"; 60 ms more smoothly.
- [ ] Learn on a vocal: after 3 s only the sibilants are reduced; the Threshold meter's level and the Threshold handle still read together.
- [ ] Harsh cymbals on an overhead: nothing below 8 kHz gets brighter while it cuts. Hiss on dialogue with room noise: the gaps lose their hiss as before.
- [ ] The Lookahead dropdown lists Off, 1, 2, 5, 10 and 15 ms; 15 ms reports 720 samples at 48 kHz and REAPER lines the track up.

## Mac (docs/mac.md, step 5)

On a Mac (Apple silicon, and Intel if one is available), after installing with `install.sh`:

- [ ] The VST3 and the Audio Unit load in Ableton Live: window, pop-ups and resizing work; Cmd-click (not Ctrl-click) on a control opens the typed-value box.
- [ ] The checks above, once, with the VST3 in Ableton Live.
- [ ] A project saved on Windows opens on the Mac with every setting, and a render matches the Windows render by ear (CI holds them to within -100 dB).
- [ ] The Audio Unit in Live: automation follows, an export matches playback, and the Set reopens as it was. (Logic too, if someone has it.)
