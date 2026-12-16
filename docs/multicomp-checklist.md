# Fancy MultiComp: 5-minute REAPER check

## Install

1. Close REAPER, then in the project folder run `.\scripts\get-latest.ps1`.
2. Open REAPER and go to Options > Preferences > Plug-ins > VST, then click **Re-scan**.
3. Add **Fancy MultiComp** to a mix or a drum bus.

## Header

- [ ] The I/O pill reads **4 in 2 out**.

## Sound

- [ ] At the defaults, the plugin sounds the same as bypassed.
- [ ] Drag band 2's handle down: the yellow bar grows, and the band gets quieter.
- [ ] Load **Gentle Glue**: the mix tightens, without a big level change.
- [ ] Load **Multiband Limiter**: loud peaks are held, and the Out meter stays at or below 0 dB.
- [ ] The ON pill switches cleanly, and the controls dim while it's off.

## Crossovers

- [ ] Drag a blue line quickly while playing: no clicks.
- [ ] A line stops short of its neighbours.
- [ ] Switch Crossover between LR 24, LR 48 and Linear phase: a short fade, then the same level. REAPER's latency readout changes for Linear.
- [ ] Solo each band in turn: you hear just that range.

## Graph

- [ ] The wheel on a handle, and Alt-drag, change Ratio.
- [ ] Double-click a handle: the band resets, and its range stays.
- [ ] Double-click an empty spot: a new band appears there, and the sound doesn't change.
- [ ] Show spectrum and Show grid switch their parts on and off.

## Bands

- [ ] `+` splits the selected band, and `+` disappears at 8 bands.
- [ ] `×` deletes a band, and its range goes to the band above. The last band can't be deleted.
- [ ] The power icon bypasses the band's compression, and the band stays audible.
- [ ] Auto make-up shows its amount in brackets after Gain, and that amount doesn't move with the music.

## Link bands

- [ ] With Link bands on, moving one band's Threshold moves the others by the same amount.
- [ ] The same works for Ratio, Attack, Release and Gain.
- [ ] Holding Alt moves just the one band.
- [ ] Loading a preset with Link bands on gives the preset's exact values.

## Sidechain

- [ ] Route a kick into channels 3 and 4 of the plugin, and tick Sidechain on band 1 only. The kick ducks the low end, and the other bands don't move.
- [ ] Set Detector to Sidechain L+R: every band listens to the kick.

## Controls

- [ ] Drag, Shift-drag, double-click, Ctrl-click typing and the mouse wheel all work on the knobs and faders.
- [ ] EDIT opens with Attack = 90 % rise, Log-scale automated freq. and Output.

## Typing values

- [ ] Click the Threshold value, type `-18` and press Enter. Repeat and click on empty space instead.
- [ ] Click the Ratio value and type `3:1`, then `0.5:1`, then `inf`.
- [ ] Click the Wet and Dry values and type `-6`. Press Esc on one: nothing changes.
- [ ] Type `abc` into any value: nothing changes.

## State

- [ ] Set up five bands with different settings, save the project, close REAPER and reopen it: everything is back, and it sounds the same.
- [ ] `+ New` saves a preset, and it appears in the list.
- [ ] Parameter > UI size scales the window, and the typing box scales with it.

## Menus and pop-ups (Phase 2.1)

- [ ] Click the preset dropdown: the menu opens just under it, in the plugin's dark style, with **FACTORY** (and **USER** once you've saved one) sections and a check mark on the loaded preset. Hovering a row shows a lighter row with a band-coloured bar at its left.
- [ ] Change any control: the dropdown shows the name with a **•** after it, and the menu offers **Reload "…"**. Reload puts the preset back and the dot goes.
- [ ] **Save as new preset…** opens a small dialog inside the plugin window. Save one, then **Rename…** and **Delete…** it from the menu. Delete asks first, with a red Delete button. **Open preset folder** opens Explorer.
- [ ] Arrow keys move through an open menu, Enter picks, Esc closes.
- [ ] Click Crossover: the list opens in the selected band's colour.
- [ ] Hover Ratio for about half a second: the tooltip appears under it.
- [ ] Change a band's Ratio, then delete the band with ×: it asks first.
- [ ] Click the Threshold value and type `-24`: the fader moves to -24.0.

## Undo, A/B and Compare (Phase 2.1 W)

- [ ] The header has **↶ ↷ | A B → | ≈ Compare** between the I/O pill and the output knob, with thin lines between the groups. Nothing overlaps at 100 % or 200 %.
- [ ] Move a control: **↶** lights up, and its tooltip says what it will undo. Click it: the control goes back. **↷** puts it forward again.
- [ ] Split a band, then merge it back: Undo takes back each one. With Link bands on, one drag that moves every band undoes in one step.
- [ ] Set something you'll recognise, click **B**, change it, then click **A** and **B** in turn while playing: each comes back exactly, with no click.
- [ ] **→** copies the active set into the other one.
- [ ] Save the project with B active and reopen it: B is still active, and A is as you left it.
- [ ] Play a loop and click **≈ Compare**: you hear the input at about the same loudness as the output, and the button shows the matching gain. Click again to go back. No clicks either way.
- [ ] Write some automation and play it back with the window open: Undo doesn't pick it up.

## Upward, Depth and Time (Phase 2.1 U)

- [ ] The window is taller: under the band card there's an **UPWARD** row with Up thresh, Up ratio, Max lift, Floor, an Upward on checkbox and a small curve. Depth and Time sit at the top of the right column, above the meter and Wet and Dry. Nothing overlaps at 100 % or 200 %.
- [ ] Open an older project: Upward is off in every band, Depth and Time read 100 %, and it sounds as before.
- [ ] Tick Upward on in a band on a quiet passage: quiet parts come up, and the curve shows the lift below Up thresh. Raise Up thresh above Threshold: the curve says "clamped".
- [ ] On a track with gaps of silence or hiss, raise Floor until the gaps stop rising.
- [ ] Load **Big squash** on a drum bus or a mix: it's heavy and dense, with no crackle. With Limit output on, the output never goes over 0 dBFS.
- [ ] Turn **Depth** down to 0 %: the compression and lifting go away and you hear the plain band sum. Halfway is about half the effect.
- [ ] Set **Time** to 200 %: attack and release are audibly slower; at 50 % faster.

## Lookahead and channel (Phase 3 Q2.6)

- [ ] Open a project saved with v1.4.0 that uses Fancy MultiComp: it loads and sounds as before. Render it and null it against a v1.4.0 render if you have one.
- [ ] **Lookahead:** on a drum bus with fast attack, raise Lookahead to 3 ms: the start of each hit is caught more cleanly. The latency under the knob changes, REAPER stays in time, and the change makes one short fade.
- [ ] **Channel:** set the low band to **M** on a wide mix: the low centre tightens and the width doesn't change. Set the top band to **S**: harsh stereo edges calm down, the centre (a vocal) doesn't. The handles show M and S.
- [ ] On a mono track the chip is greyed, with its tooltip.
- [ ] The two new presets, **Lookahead Glue** (Bus) and **Mid/Side Master** (Mastering), load from the preset browser.

## Dynamic phase (Phase 4 Wave 2)

- [ ] Open a project saved with v1.6.0 that uses Fancy MultiComp: it sounds as before, with its crossover unchanged.
- [ ] Crossover > Dynamic phase on a mix with nothing compressing: a null test against the dry track is silent. Latency reads 0 (plus Lookahead).
- [ ] Compress the low mids hard: the bands sound like LR 24's; transients keep their shape better while nothing is compressing; no zipper with a 1 ms attack.
- [ ] Solo a band, then Mute one: they work as in LR 24, with a short smooth switch and no click.
- [ ] A Mid band on a wide stereo mix: only the centre is compressed.

## Learn crossovers and band mute (Phase 4 Wave 1)

- [ ] Open a project saved with v1.6.0 that uses Fancy MultiComp: it loads and sounds as before, with every new setting off or at its default.
- [ ] Learn on a full mix: after 5 s the crossovers spread sensibly; on a bass-heavy track the lowest one moves down. Undo puts them back.
- [ ] M on a band: that band disappears from the mix; the others are unchanged.

## Per-band lookahead, detector EQ, slopes and GR history (Phase 4 Wave 2, items 23 to 26)

- [ ] Open a project saved with v1.7.0 that uses Fancy MultiComp with Lookahead above 0 and LR 48: it sounds as before; every band's **Look** shows the old Lookahead, and EDIT's slopes all read LR 48. The same for its B slot.
- [ ] **Look** on the high band at 2 ms, the rest at 0, on a drum bus with a fast attack: the snare's crack is held without a click, and the kick and bass don't duck early. The latency (EDIT) is the largest Look; REAPER keeps the track in time.
- [ ] EDIT > **Set all bands**: turning it moves every band's Look; adding a band starts it there.
- [ ] EDIT > detector EQ on the low band of a kick-and-bass loop: **HP** at 80 Hz lets the kick through with less reduction, and the sound of the band itself isn't filtered. **LP** fully right and **HP** fully left read Off. **Tilt** up makes the band react more to its highs. The section follows the band tab.
- [ ] Right-click a crossover line: its slope menu opens; pick LR 48 for one crossover only: no click beyond a brief fade, and the sum is still flat (a null against the dry track at 1:1 everywhere, as before). The EDIT rows match. In Linear or Dynamic phase the menu and rows are dimmed.
- [ ] Crossover menu > LR 48, then LR 24: every slope follows.
- [ ] **GR history**: each band's lane moves with its reduction, the peaks at the right read sensibly, and switching back to **Spectrum** brings back the graph and Learn. With 8 bands the lanes still fit.

## Mac (docs/mac.md, step 5)

On a Mac (Apple silicon, and Intel if one is available), after installing with `install.sh`:

- [ ] The VST3 and the Audio Unit load in Ableton Live: window, pop-ups and resizing work; Cmd-click (not Ctrl-click) on a control opens the typed-value box.
- [ ] The checks above, once, with the VST3 in Ableton Live.
- [ ] A project saved on Windows opens on the Mac with every setting, and a render matches the Windows render by ear (CI holds them to within -100 dB).
- [ ] The Audio Unit in Live: automation follows, an export matches playback, and the Set reopens as it was. (Logic too, if someone has it.)

## Phase 6 round 2 (v1.7.6)

- [ ] Open EDIT: it opens on General (Attack = 90 % rise, Log-scale, Output, Set all bands, the crossover slopes); the second tab reads "Band 2" with band 2 selected, and shows Detector, Crest, Adaptive and the detector EQ as mockup 88 (100 % and 200 %). Select band 3: the tab and the controls follow.
- [ ] On band 1's page Adaptive is greyed and its tooltip says why.
- [ ] A project saved with v1.7.5 that uses MultiComp sounds exactly as before, and keeps its Attack and Release times.
- [ ] A new instance opens with Crossover on Dynamic phase and no latency; a project saved with v1.7.5 keeps the crossover it was saved with. Loading Master Linear switches to Linear phase; Default goes back to Dynamic phase.
- [ ] A new instance: bands 1 to 4 show Attack 20, 10, 5, 2 ms and Release 200, 120, 100, 60 ms. A factory preset other than Default keeps its own times.
- [ ] A bass line 12 dB into band 1 (2:1, a new instance): no grit or fuzz on the low notes. The Multiband Limiter preset on a bass: clean.
- [ ] Band 2 in Feedback detect at 4:1 on a drum bus: as firm as feed-forward at 4:1, with a softer feel.
- [ ] Crest 12 dB with RMS size 30 ms on a drum bus: hits get caught; Off lets them through. Adaptive 100 % on band 2 with a loud bass: the mids stop ducking with the bass.
- [ ] Optical on a vocal at 3 to 6 dB of reduction: a smoother, slower release than Normal; switching while playing doesn't click.
- [ ] Hover over Detector, Crest and Adaptive: each tooltip shows.
