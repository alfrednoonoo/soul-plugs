# Fancy Kicker: 5-minute REAPER check

## Install

1. In the project folder, run `.\scripts\get-latest.ps1`.
2. First time only: in REAPER, go to Options > Preferences > Plug-ins > VST and add `%USERPROFILE%\VST3-Dev` to the VST plug-in paths. Use the full path, for example `C:\Users\<you>\VST3-Dev`.
3. Click **Re-scan**.
4. Add **Fancy Kicker** to a track with a kick or bass on it.

## Sound

- [ ] Default settings add weight around 50 Hz.
- [ ] Wet at -inf and Dry at 0 dB sounds identical to the track without the plugin.
- [ ] Sweeping Freq quickly, by hand and with automation, makes no clicks.
- [ ] The ON pill switches cleanly, and the controls dim while it's off.
- [ ] With Soft clip on and Wet at +12 dB, the Out meter stays at or below 0 dB.
- [ ] Mono below Freq on: with a stereo source, the low end feels centred.

## Controls

- [ ] Drag, Shift-drag, double-click, Ctrl-click typing and the mouse wheel all work on Freq.
- [ ] Click a value, type `60` and press Enter: the control moves to it. Repeat and click on empty space instead: it applies too. Repeat and press Esc: nothing changes.
- [ ] Right-click on a knob shows REAPER's menu.
- [ ] The small header knob and Output in the EDIT drawer move together.
- [ ] EDIT opens the drawer, and Done closes it.
- [ ] The In and Out meters move, with readouts below.

## Presets and size

- [ ] Choosing a preset from the dropdown changes the settings.
- [ ] **+** saves a preset, and it appears in the dropdown, including in a new instance.
- [ ] Prm > UI size at 200 % resizes the window and everything stays sharp.
- [ ] Prm > About shows the design attribution.

## State

- [ ] Change every setting, including the UI size, then save the project.
- [ ] Close REAPER, reopen the project, and confirm the settings and sound are the same.

## Report back

Tell me "Kicker OK", or list which boxes failed. Once it's OK, I'll start the Exciter. Also tell me if the sound isn't what you wanted: the filter's character and the default Q are the settings most worth tuning by ear.

## Menus and pop-ups (Phase 2.1)

- [ ] Click the preset dropdown: the menu opens just under it, in the plugin's dark style, with **FACTORY** (and **USER** once you've saved one) sections and a check mark on the loaded preset. Hovering a row shows a lighter row with a red bar at its left.
- [ ] Change any control: the dropdown shows the name with a **•** after it, and the menu offers **Reload "…"**. Reload puts the preset back and the dot goes.
- [ ] **Save as new preset…** opens a small dialog inside the plugin window. Save one, then **Rename…** and **Delete…** it from the menu. Delete asks first, with a red Delete button. **Open preset folder** opens Explorer.
- [ ] Arrow keys move through an open menu, Enter picks, Esc closes.
- [ ] Open **Prm** and hover **UI size**: the sizes open to the right after a moment. Pick 200 %, and open the preset menu again: it's twice the size too.
- [ ] Click the Freq value and type `80`, then Enter: the field has a red border and caret, and Freq moves to 80 Hz.

## Undo, A/B and Compare (Phase 2.1 W)

- [ ] The header reads: preset, **+**, **Prm**, **A | B**, output knob, **ON**. The I/O pill has gone into the Prm menu.
- [ ] Move a knob, then open **Prm**: **Undo** (Ctrl+Z) is enabled. Click it: the knob goes back. **Redo** puts it forward again.
- [ ] Set something you'll recognise, click **B**, change it, then click **A** and **B** in turn while playing: each comes back exactly, with no click.
- [ ] **Copy A → B** in Prm, then switch: both sound the same.
- [ ] Save the project with B active and reopen it: B is still active, and A is as you left it.
- [ ] Play a loop and pick **≈ Compare (level-matched)**: you hear the input at about the same loudness as the plugin's output. Pick it again to go back. No clicks either way.
- [ ] Write some automation and play it back with the window open: Undo doesn't pick it up.

## Sub mode (docs/kicker-sub.md)

- [ ] An old project with Kicker on it opens in **Boost** and sounds exactly as before. The knobs sit a little lower than they used to, under the **Boost | Sub** switch, and the caption reads "Boost: lifts its own low end".
- [ ] Click **Sub** while a kick plays: no click, and a sub an octave below comes in. The controls swap in place to Cutoff, the −1 oct / −2 oct row, Sub and Dry, and the caption reads "Sub: adds an octave below".
- [ ] Turn **Sub** up and down: the added low end follows. Turn **Dry** to −inf: you hear the sub alone, a clean sine that follows the kick, starting and stopping without clicks.
- [ ] On a kick that drops in pitch, the sub follows the drop without warbling.
- [ ] Set **Cutoff** just above the kick's body: the sub is steadiest there. Too low, and it comes in late or thin.
- [ ] Pick **−2 oct** on a tom: a sub two octaves down. On a low kick it nearly vanishes (below 15 Hz), as the tooltip says.
- [ ] Open **⚙ EDIT** in Sub: Sensitivity, Sub low-pass, Output, Mono sub and Soft clip. Raise **Sensitivity** on a track with bleed: the bleed stops making sub. Untick **Mono sub**: each side makes its own.
- [ ] The preset browser's **Kick** category has **Sub: Deep 808**, **Sub: Tight Punch** and **Sub: Tom Drop**.
- [ ] Automate Mode between Boost and Sub and render: no clicks, and the render matches playback. The plugin reports no latency in either mode.

## Sub length, Make-room, Invert sub, sub meter, Auto gain and ceiling (Phase 4 Wave 1)

- [ ] Open a project saved with v1.6.0 that uses Fancy Kicker: it loads and sounds as before, with every new setting off or at its default.
- [ ] Sub length 150 ms on long 808-style kicks: the sub stops cleanly before the next hit, with no click and no late restart.
- [ ] Make-room at 60 Hz: the source kick's lowest end goes, the sub fills it.
- [ ] Invert sub: on a kick that thinned out with the sub, it fills back in.
- [ ] The sub meter moves with the sub.
- [ ] Auto gain keeps the level steady as Boost changes; Ceiling holds the output under it.

## Duck and Clip oversampling (Phase 4, v1.7.1)

- [ ] Open a project saved with v1.7.0 that uses Fancy Kicker: it loads and sounds as before, Duck 0, Clip oversampling Off, no latency added.
- [ ] The window is 432 px wide at 100 %; Freq, Wet and Dry sit centred in the wider card. **⚙ EDIT** has two pages, **Main** (today's drawer, unchanged) and **Duck and clip**.
- [ ] Kicker on a bass, a send from the kick track to Kicker's pins 3/4. **Duck** 6 dB: the bass dips under each kick and is back before the next; the low end stops blurring. **Release** longer: it comes back more slowly.
- [ ] With Duck above 0 the red **DUCK** tag shows beside EDIT; clicking it opens the Duck and clip page. At Duck 0 it's gone.
- [ ] Remove the send with Duck up: after about 2 s the main window says "No sidechain signal". Put it back: the notice goes.
- [ ] **Duck from Host sync**, Rate 1/4, play: the bass dips on every beat, in time; **Rate** and **Shape** show only while Host sync is chosen.
- [ ] **Soft clip** on, a loud bright kick driven into it: **Clip oversampling 4x** sounds cleaner on the click (less grit). REAPER's track shows the added latency (68 samples at 48 kHz) only while it's on, and the kick stays in time with the other tracks; Off removes it.
- [ ] Render with Duck and 4x on: the render matches playback.

## Phase 6 round 2 (v1.7.6)

- [ ] A project saved with v1.7.5 opens and sounds as before (same renders); a new Soul Kicker gets revision 2.
- [ ] Sub mode, Sub at -6 dB, on a kick whose pitch falls, looped at 120 and 160 BPM: every hit sounds the same, and the sub is in tune with the kick from its start. Against v1.7.5 the hits no longer change level or thin out every other one.
- [ ] Sub: Deep 808 on an 808 line: a held note's sub is clean (no buzz on the sub alone, with Dry at -inf).
- [ ] Auto gain on, Sub: Deep 808: toggling the ON pill leaves the loudness about the same.
- [ ] Sub length 150 ms on an 808 line: each sub ends without a click.
- [ ] Sub mode, the drawer: **Lookahead** sits beside Mono sub; 10 ms reports 480 samples at 48 kHz and REAPER keeps the kick in time; the sub's start is fuller. In Boost it's hidden and adds no latency. Switching Boost and Sub while playing doesn't click.
- [ ] Boost mode, the drawer: **Length** is bright and reads Off; at 120 ms the boom stops after each hit and the punch stays. Make-room and Invert sub stay dimmed.

## Mac (docs/mac.md, step 5)

On a Mac (Apple silicon, and Intel if one is available), after installing with `install.sh`:

- [ ] The VST3 and the Audio Unit load in Ableton Live: window, pop-ups and resizing work; Cmd-click (not Ctrl-click) on a control opens the typed-value box.
- [ ] The checks above, once, with the VST3 in Ableton Live.
- [ ] A project saved on Windows opens on the Mac with every setting, and a render matches the Windows render by ear (CI holds them to within -100 dB).
- [ ] The Audio Unit in Live: automation follows, an export matches playback, and the Set reopens as it was. (Logic too, if someone has it.)
