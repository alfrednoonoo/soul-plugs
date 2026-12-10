# Fancy Exciter: 5-minute REAPER check

## Install

1. Close any REAPER project using these plugins.
2. In PowerShell, run:
   ```powershell
   cd C:\dev\fancy-plugs
   .\scripts\get-latest.ps1
   ```
3. In REAPER, go to Options > Preferences > Plug-ins > VST and click **Re-scan**.
4. Add **Fancy Exciter** to a track with vocals, drums or a full mix.

## Sound

- [ ] With Harmonics at 0 %, switching the ON pill makes no audible change.
- [ ] Raising Harmonics adds brightness or presence.
- [ ] Clip Boost makes the added top end denser and more driven.
- [ ] Freq moves the effect: low settings affect more of the sound, high settings only the air.
- [ ] Sweeping Freq quickly makes no clicks.
- [ ] In EDIT, Character changes the tone: warmer at 0 %, edgier at 100 %.
- [ ] The ON pill switches cleanly, and the controls dim while it's off.

## Oversampling and latency

- [ ] With a bright source and high Clip Boost, Off sounds harsher than 4x.
- [ ] Changing Oversampling while playing gives a short dropout but no click.
- [ ] In REAPER's FX window, the performance readout or the track's PDC display shows latency at 4x and none at Off.
- [ ] Duplicate a track, exciting one copy at 4x. With Harmonics at 0 % and the copy polarity-flipped, the two cancel to silence. This confirms latency compensation.

## Controls

- [ ] Drag, Shift-drag, double-click, Ctrl-click typing and the mouse wheel all work on the knobs.
- [ ] Click a value, type `2.5k` and press Enter: the control moves to it. Repeat and click on empty space instead: it applies too. Repeat and press Esc: nothing changes.
- [ ] Right-click on a knob shows REAPER's menu.
- [ ] The small header knob and Output in the EDIT drawer move together.
- [ ] EDIT opens the drawer, and Done closes it.
- [ ] The Oversampling dropdown opens and changes setting.
- [ ] The In and Out meters move, with readouts below.

## Presets and size

- [ ] Choosing a preset from the dropdown changes the settings.
- [ ] **+** saves a preset, and it appears in the dropdown, including in a new instance.
- [ ] Prm > UI size at 200 % resizes the window and everything stays sharp.
- [ ] Prm > About shows the design attribution.

## State

- [ ] Change every setting, including Oversampling and the UI size, then save the project.
- [ ] Close REAPER, reopen the project, and confirm the settings and sound are the same.

## Report back

Tell me "Exciter OK", or list which items failed and what you saw. Once it's OK, I'll start the Comp. Also tell me if the sound isn't what you want: the balance between Clip Boost and Harmonics is the part most worth tuning by ear.

## Menus and pop-ups (Phase 2.1)

- [ ] Click the preset dropdown: the menu opens just under it, in the plugin's dark style, with **FACTORY** (and **USER** once you've saved one) sections and a check mark on the loaded preset. Hovering a row shows a lighter row with a red bar at its left.
- [ ] Change any control: the dropdown shows the name with a **•** after it, and the menu offers **Reload "…"**. Reload puts the preset back and the dot goes.
- [ ] **Save as new preset…** opens a small dialog inside the plugin window. Save one, then **Rename…** and **Delete…** it from the menu. Delete asks first, with a red Delete button. **Open preset folder** opens Explorer.
- [ ] Arrow keys move through an open menu, Enter picks, Esc closes.
- [ ] Open **EDIT** and click Oversampling: the list opens in the same style, with a red check mark on the current value.
- [ ] Click the Freq value and type `2.5k`: Freq moves to 2.50 kHz.

## Undo, A/B and Compare (Phase 2.1 W)

- [ ] The header reads: preset, **+**, **Prm**, **A | B**, output knob, **ON**. The I/O pill has gone into the Prm menu.
- [ ] Move a knob, then open **Prm**: **Undo** (Ctrl+Z) is enabled. Click it: the knob goes back. **Redo** puts it forward again.
- [ ] Set something you'll recognise, click **B**, change it, then click **A** and **B** in turn while playing: each comes back exactly, with no click.
- [ ] **Copy A → B** in Prm, then switch: both sound the same.
- [ ] Save the project with B active and reopen it: B is still active, and A is as you left it.
- [ ] Play a loop and pick **≈ Compare (level-matched)**: you hear the input at about the same loudness as the plugin's output. Pick it again to go back. No clicks either way.
- [ ] Write some automation and play it back with the window open: Undo doesn't pick it up.

## Listen, THD, ceiling and Auto gain (Phase 4 Wave 1)

- [ ] Open a project saved with v1.6.0 that uses Fancy Exciter: it loads and sounds as before, with every new setting off or at its default.
- [ ] Listen to added harmonics plays only the added part; closing the window turns it off.
- [ ] THD rises as Harmonics goes up.
- [ ] Auto gain on: bypass-switching sounds about equally loud.
- [ ] Ceiling -1 dBTP with Clip Boost high: the output stays under it.

## Band 2, Punch, High cut and Width (Phase 4 Wave 2)

- [ ] Open a project saved with v1.7.0 that uses Fancy Exciter: it loads and sounds as before. On the drawer's **Harmonics** page, Harmonics 2 is 0 %, Punch 0 %, High cut Off and Width 100 %.
- [ ] The drawer's switch reads **Main | Harmonics**; Main has today's controls, Harmonics the five new knobs and two captions.
- [ ] On a vocal, with Freq at 3 kHz: raise Harmonics 2 with Freq 2 at 400 Hz. The low mids get fuller while the air above 3 kHz stays. No click as it comes in or goes back to 0.
- [ ] Freq 2 at or above Freq: Harmonics 2 adds nothing.
- [ ] On a plucked guitar or drums: Punch at 100 % makes the attacks brighter and the tails less fizzy than at 0 %.
- [ ] High cut at about 8 kHz takes the fizz off the added part; the dry signal's top end stays (check with Harmonics at 0: High cut changes nothing). Turning it Off and on while playing doesn't click.
- [ ] Width at 0 % with **Listen to added harmonics** on: the added part is in the centre. At 150 % it's wider than the source. Switching the track to mono: the added part's level doesn't change with Width.
- [ ] Type values: `2.5k` into Freq 2 and High cut, `off` into High cut.

## Phase 6 round 2: no dip near Freq, Density and Harmonics only (v1.7.6)

- [ ] A project saved with v1.7.5 sounds exactly as it did; its drawer shows Density 0 % and Harmonics only off.
- [ ] New instance, Drum Snap on a drum bus: the snare's body near 2 kHz is no longer thinned. Against v1.7.5's (the A/B) the loudness is about the same.
- [ ] The drawer's Main page: Ceiling and **Density** side by side, and under them **Auto gain** and **Harmonics only** in one row. Nothing overlaps the Done button or the meters.
- [ ] Density 100 % on a vocal at Clip Boost 9 dB, Harmonics 50 %: quiet phrases get their sheen too, and the "s" sounds aren't the most excited. No thump or click when a phrase starts after silence.
- [ ] The THD read-out doesn't move as Density goes from 0 to 100 %.
- [ ] Harmonics only on a dull piano: the top end stays as it was, only the grit is added, and much quieter (raise Clip Boost). Turning it on and off while playing doesn't click.
- [ ] In a project from v1.7.5, Density and Harmonics only work too, and turning them back off leaves it sounding as before.
- [ ] Density types a value (click its value, or Ctrl-click it), and double-click resets it.

## Mac (docs/mac.md, step 5)

On a Mac (Apple silicon, and Intel if one is available), after installing with `install.sh`:

- [ ] The VST3 and the Audio Unit load in Ableton Live: window, pop-ups and resizing work; Cmd-click (not Ctrl-click) on a control opens the typed-value box.
- [ ] The checks above, once, with the VST3 in Ableton Live.
- [ ] A project saved on Windows opens on the Mac with every setting, and a render matches the Windows render by ear (CI holds them to within -100 dB).
- [ ] The Audio Unit in Live: automation follows, an export matches playback, and the Set reopens as it was. (Logic too, if someone has it.)
