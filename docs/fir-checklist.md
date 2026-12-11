# Fancy FIR: 5-minute REAPER check

## Install

1. Close REAPER, then in the project folder run `.\scripts\get-latest.ps1`.
2. Open REAPER and go to Options > Preferences > Plug-ins > VST, then click **Re-scan**.
3. Add **Fancy FIR** to a track.

## Header

- [ ] The I/O pill reads **4 in 2 out**.
- [ ] The header shows the latency, and REAPER's latency readout matches it. Change FFT size and Low latency: both follow.

## EQ

- [ ] At the defaults, it sounds the same as bypassed, only later by the latency.
- [ ] Click the curve to add a point, and drag it: the sound changes as you drag.
- [ ] Shift-drag moves a point only up and down. Alt-click deletes it. Double-click sets it to 0 dB.
- [ ] Right-click a point and type `2.5k` and `-6`: the point moves there.
- [ ] Ctrl-drag moves the whole curve.
- [ ] Tilt and De-mud load their curves, and Reset curve goes back to flat.
- [ ] Switch Edit to Freehand: the curve stays the same. Draw a new shape, and it plays.

## Gate and Compressor

- [ ] Gate on a drum loop: drag the threshold curve up, and quiet frequencies drop to Floor.
- [ ] Compressor: yellow shows the reduction at each frequency.
- [ ] Listen to gain-reduced part plays only what's being removed.
- [ ] Tick it, close the plugin window, and open it again: it's unticked, the sound is normal, and the title strip has no **LISTENING** tag. While it's ticked, the tag is there.
- [ ] Route a second track into channels 3 and 4 and tick Sidechain detector: the sidechain's frequencies duck the main track.

## Subtract

- [ ] On a noisy recording, play a noise-only section and click Learn: it counts to 2 s and stops by itself.
- [ ] The red profile line appears, and the noise drops without warbling at Reduction -18 dB.
- [ ] Listen to removed noise plays mostly noise.
- [ ] Save, close and reopen the project: the profile is still there and sounds the same.
- [ ] Clear removes it, and Re-learn captures a new one.

## Changing settings while playing

- [ ] Change FFT size while playing: a short crossfade, no click.
- [ ] Switch between EQ, Gate, Compressor and Subtract while playing: no clicks.
- [ ] Tick Low latency: the latency halves.

## Convolve L/R

- [ ] With a sound on the left and a short percussive sound on the right, the output is the left convolved with the right.
- [ ] On a mono track, it passes the sound through.

## Controls

- [ ] Drag, Shift-drag, double-click, Ctrl-click typing and the mouse wheel all work on the knobs and the Gain fader.
- [ ] Double-click the +24 or -90 on the graph's left and type a new value: the range changes.
- [ ] EDIT opens with Learn length and Output.

## Typing values

- [ ] Click the Reduction value, type `-24` and press Enter. Repeat and click on empty space instead.
- [ ] Click the Ratio value and type `3:1`, then `0.5:1`.
- [ ] Click the Gain value and type `-6`. Press Esc on another: nothing changes.
- [ ] Type `abc` into any value: nothing changes.

## State

- [ ] Draw curves in EQ, Gate and Compressor, save the project, close REAPER and reopen it: every curve is back.
- [ ] `+ New` saves a preset with the curves, and it appears in the list.
- [ ] Parameter > UI size scales the window, and the typing box scales with it.

## Menus and pop-ups (Phase 2.1)

- [ ] Click the preset dropdown: the menu opens just under it, in the plugin's dark style, with **FACTORY** (and **USER** once you've saved one) sections and a check mark on the loaded preset. Hovering a row shows a lighter row with a mode-coloured bar at its left.
- [ ] Change any control: the dropdown shows the name with a **•** after it, and the menu offers **Reload "…"**. Reload puts the preset back and the dot goes.
- [ ] **Save as new preset…** opens a small dialog inside the plugin window. Save one, then **Rename…** and **Delete…** it from the menu. Delete asks first, with a red Delete button. **Open preset folder** opens Explorer.
- [ ] Arrow keys move through an open menu, Enter picks, Esc closes.
- [ ] Click FFT size: the list opens with the check mark in the mode's colour.
- [ ] Hover Low latency for about half a second: the tooltip appears.
- [ ] In EQ mode, right-click a point: a small dialog asks for its frequency and gain. `2k` and `-3 dB` move it.
- [ ] In Subtract mode with a learned profile, click Clear: it asks first.

## Undo, A/B and Compare (Phase 2.1 W)

- [ ] The header has **↶ ↷ | A B → | ≈ Compare** between the I/O pill and the output knob, with thin lines between the groups. Nothing overlaps at 100 % or 200 %.
- [ ] Move a control: **↶** lights up, and its tooltip says what it will undo. Click it: the control goes back. **↷** puts it forward again.
- [ ] Draw a curve, then clear it: Undo takes back each one. Learn a noise profile: when it finishes, Undo takes it back. A and B each keep their own curves and profile.
- [ ] Set something you'll recognise, click **B**, change it, then click **A** and **B** in turn while playing: each comes back exactly, with no click.
- [ ] **→** copies the active set into the other one.
- [ ] Save the project with B active and reopen it: B is still active, and A is as you left it.
- [ ] Play a loop and click **≈ Compare**: you hear the input at about the same loudness as the output, and the button shows the matching gain. Click again to go back. No clicks either way.
- [ ] Write some automation and play it back with the window open: Undo doesn't pick it up.

## Adaptive noise tracking (Phase 2.1 A)

- [ ] In Subtract, the top of the left card has **Learned | Adaptive | Both** in red. Learned is selected, and the card works as before.
- [ ] Open an older project that uses Subtract: it's on Learned and sounds as before.
- [ ] Choose **Adaptive** on a recording with steady noise: the Learn button goes, Adapt speed and "Tracking" appear, with a noise floor in dB. The dashed line on the graph settles on the noise, and the noise is reduced without learning anything.
- [ ] On a recording whose noise changes (a fan, traffic), the dashed line follows it within about the Adapt speed, and reduction keeps up.
- [ ] Play speech or a held note over the noise: "Speech/music held, not learned" appears while it plays, and the voice or note isn't eaten away over time.
- [ ] Choose **Both** with a learned profile: the dashed line never sits below the solid one where it matters, and Learn is still there.
- [ ] Change FFT size while Adaptive: the dashed line stays where it was.

## Resonance (Phase 3 Q2.7)

- [ ] Open a project saved with v1.5.0 that uses Fancy FIR: it loads in the same mode and sounds as before.
- [ ] The Mode switch has a sixth segment, **Resonance**, in green. Choose it: the left card shows RANGE with Low (100 Hz) and High (20.0 kHz); the controls card shows Depth, Sharpness, Attack and Release; Sidechain detector is greyed, and its tooltip reads "Resonance listens to its own input".
- [ ] On a snare or tom that rings, or a boxy vocal: the ring comes down and the green cut on the graph sits on it. The rest of the sound doesn't change. Depth 0 sounds like bypass.
- [ ] On pink noise or a full mix with no obvious peaks, toggling bypass makes little or no difference.
- [ ] Sharpness high: only the narrowest rings are touched; low: broader bumps go too.
- [ ] Set Range to 1.5 to 10 kHz: the graph dims outside it, and nothing below 1.5 kHz is cut.
- [ ] **Listen to removed resonances** plays only the rings. It's off again after you close and reopen the window.
- [ ] Pan a ringing source hard left: the image doesn't move while it's cut.
- [ ] The two new presets, **Resonance Tamer** and **Harsh Vocal** (Restoration), load from the preset browser.
- [ ] Change FFT size and Low latency while Resonance plays: no clicks, and the latency follows.

## Tilt and Learn (Phase 4 Wave 1)

- [ ] Open a project saved with v1.6.0 that uses Fancy FIR: it sounds as before; Tilt reads 0 %.
- [ ] Resonance on a harsh vocal: Tilt +100 % cuts the top resonances harder and the low ones less; -100 % the other way. 0 % is the old sound.
- [ ] Gate mode on a noisy guitar: Learn while playing; after 3 s the curve sits just over the hiss, the hiss is gated between phrases and the notes come through. The points can be dragged; Undo brings the old curve back.
- [ ] Compressor mode: Learn places the curve at the loud parts. Learn hides in the other modes.

## Depth nodes (Phase 4 Wave 2)

- [ ] Resonance mode: the dashed ceiling sits at -Depth between Low and High; a project from before it sounds the same.
- [ ] Add a node at 3 kHz and drag it down: that region is cut harder, up to twice Depth; drag one to 0 %: nothing is cut there. Depth and Tilt still scale the whole curve.
- [ ] Right-click a node to type its percentage; Reset curve makes it flat; Undo, A/B and a project reload keep the nodes.

## Mac (docs/mac.md, step 5)

On a Mac (Apple silicon, and Intel if one is available), after installing with `install.sh`:

- [ ] The VST3 and the Audio Unit load in Ableton Live: window, pop-ups and resizing work; Cmd-click (not Ctrl-click) on a control opens the typed-value box.
- [ ] The checks above, once, with the VST3 in Ableton Live.
- [ ] A project saved on Windows opens on the Mac with every setting, and a render matches the Windows render by ear (CI holds them to within -100 dB).
- [ ] The Audio Unit in Live: automation follows, an export matches playback, and the Set reopens as it was. (Logic too, if someone has it.)

## Ratio curve and Mid/Side (Phase 4 Wave 2, items 27 and 28)

- [ ] Open a project saved with v1.7.0 that uses Fancy FIR in Compressor mode: it sounds as before; the ratio curve is flat at the Ratio knob's value and Mid/Side is off in EDIT.
- [ ] The window is 70 px wider (830 px), the graph wider with it; nothing else has moved or shrunk.
- [ ] Compressor mode: the **Threshold | Ratio** switch sits at the graph's top left; the legend reads input, output, threshold, ratio, reduction. Choose **Ratio**: the green line becomes editable on its own scale at the right (1:1, 2:1, 4:1, 20:1), the threshold dims and dashes.
- [ ] Load **Dynamic de-harsh** (Dynamics) on a mix whose upper mids get harsh in a loud section, and click Learn there: the cut appears at 2 to 5 kHz only in the loud section; the bass is untouched. With a flat ratio curve at 4:1 the bass comes down too.
- [ ] Drag a ratio point: it shows its frequency and ratio. Right-click types a ratio (`4`, `4:1`, `1:2`); double-click puts it back to the knob's value. Turning the Ratio knob moves the whole ratio curve. **Reset ratio curve** flattens it. Undo, A/B and a project reload keep it.
- [ ] Tick **Mid/Side** in EDIT: the sound crossfades (no click), the latency doesn't change, and a **Mid | Side** switch appears after the Mode switch. With flat curves it sounds like bypass.
- [ ] EQ mode, Side chosen: cut the side's curve by 6 dB: the stereo image narrows, the centre (a vocal) doesn't change. Mid chosen: the mid's curve is the one you had before. Each side keeps its own curve in every mode.
- [ ] With Side chosen, the graph's spectra are the side's, and Learn (Gate, Compressor) learns from the side.
- [ ] Subtract with Mid/Side on a stereo recording with hiss: one Learn captures both; the hiss comes down, and Clear removes both profiles. Adaptive works on each separately.
- [ ] Resonance with Mid/Side: a ring panned to the centre is cut in the mid only.
- [ ] On a mono track, Mid/Side changes nothing. Convolve L/R hides the Mid | Side switch.

## Phase 6 round 2 (revision 2)

- [ ] Open a project saved with 1.7.5 that uses Soul FIR in each mode: it sounds as before, and in EQ mode Reduce artifacts isn't greyed.
- [ ] Insert a new Soul FIR. EQ mode: Reduce artifacts is greyed, with the tooltip "Not used in EQ mode: the curve doesn't move, so there are no artifacts to reduce."; its tick stays as it was, and Gate mode shows it normal again.
- [ ] EQ mode: the legend reads heard, input, output, curve; the heard line is light purple and dashed. Draw a narrow cut at 60 Hz: at 4096 the heard line dips to about -7 dB, at 1024 hardly at all, at 16384 close to the curve. Low latency changes it a little.
- [ ] Compressor 4:1 on a sung note with vibrato, Threshold 6 dB under it: no tremolo. Gate a few dB under it, Floor -40: it never chops.
- [ ] Subtract at 8192 on a hissy recording: the leftover hiss is smoother (fewer chirps) than in an old instance at the same settings.
- [ ] Resonance on a ringing snare or a voice with a whistle: the cut comes in and lets go sooner than in an old instance.
