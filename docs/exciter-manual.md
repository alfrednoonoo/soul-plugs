# Soul Exciter manual

Soul Exciter adds brightness and presence. It takes the part of the signal above Freq, drives it into a soft clipper to create new harmonics, and mixes that back in with the original.

## Controls

| Control | Range | Default | What it does |
|---|---|---|---|
| Freq | 500–16000 Hz | 2000 Hz | Only content above this is excited |
| Clip Boost | 0–24 dB | 0.0 dB | How hard the signal drives the clipper. More gives denser harmonics |
| Harmonics | 0–100 % | 0 % | How much of the excited signal is added. At 0 % the plugin changes nothing |
| Mix Back | -inf to +6 dB | -6.0 dB | Overall level of the excited signal |
| Header knob | -24 to +12 dB | 0.0 dB | Output level, also shown in the EDIT drawer |
| ON pill | | on | Bypass, with a short fade. The controls dim while it's off |

Harmonics starts at 0 %, so the plugin is silent in effect until you raise it.

### EDIT drawer

Click **EDIT** to open it and **Done** to close it. Its switch at the top left has two pages: **Main**, with the controls below, and **Harmonics**, with Band 2, Punch, High cut and Width (see "Band 2, Punch, High cut and Width" below).

| Control | Range | Default | What it does |
|---|---|---|---|
| Character | 0–100 % | 50 % | 0 % favours even harmonics, which sound warmer. 100 % gives odd harmonics only, which sound edgier |
| Output | -24 to +12 dB | 0.0 dB | The same control as the header knob |
| Oversampling | Off, 2x, 4x, 8x | 4x | Reduces harsh aliasing, at the cost of CPU and latency |
| Ceiling | Off, -12 to 0 dBTP | Off | See "More controls" |
| Density | 0–100 % | 0 % | From 1.7.6. Holds the harmonics at one level against the signal. At 0 % (the classic curve) quiet passages get almost none and loud ones the most, about 55 dB apart; at 100 % a passage at -40 dBFS gets as much, for its level, as one at -6 dBFS, so sibilants and cymbal hits are no longer the most excited. Below -50 dBFS they fall away as before, so hiss isn't excited. Only the harmonics change: the boosted top end and the THD read-out stay where they are |
| Auto gain | on, off | off | See "More controls" |
| Harmonics only | on, off | off | From 1.7.6. Adds only the harmonics the clipper creates, not the boosted copy of the part above Freq that goes with them. That copy is most of what Exciter adds (the harmonics are 27 to 51 dB under it at Clip Boost 0), so the effect gets much quieter: raise Clip Boost or Mix Back. With it, Exciter adds no shelf, no dip near Freq and no lift to hiss |

## Oversampling

| Setting | Latency | Worst aliasing in a hard test | CPU (CI runner) |
|---|---|---|---|
| Off | 0 samples | -20.5 dBFS | 0.09 % |
| 2x | 55 samples | -39.7 dBFS | 0.77 % |
| 4x | 69 samples | -114.4 dBFS | 1.37 % |
| 8x | 74 samples | -112.3 dBFS | 2.27 % |

The test is a full-scale 10 kHz sine at 44.1 kHz with Clip Boost at 12 dB and Harmonics at 100 %, which is far harsher than normal material. Stay on 4x unless you need less latency or CPU. 8x adds no audible benefit over 4x.

REAPER compensates for the latency automatically. Changing the setting while playing causes a short dropout of about 50 ms, so choose it before you start rather than automating it.

## Using the knobs

- **Drag** up or down. Hold **Shift** for fine control.
- **Double-click** to reset to the default.
- **Click the value** to type a new one, or **Ctrl-click** anywhere on the control. Enter or clicking away applies it, and Esc cancels. Units are optional, and frequencies can be typed as `2500` or `2.5k`. A number past the limits stops at the limit, and text with no number in it changes nothing.
- **Mouse wheel** to nudge, with **Shift** for smaller steps.
- **Right-click** for the host's automation menu.

## Presets and window size

Use the dropdown to load a preset and **+** to save your own. User presets are stored in `%APPDATA%\Soul Plugs\Soul Exciter\Presets`.

**Prm** lists the parameters, sets the UI size (100, 125, 150 or 200 %) and has the About box.

## More controls

- **Listen to added harmonics:** plays only what Exciter adds. It turns off when you close the window and is never saved.
- **THD** (bottom of the window): the harmonics these settings add to a tone an octave above Freq, so you can compare settings by number.
- **Auto gain** (drawer): turns the output down by as much as the harmonics add, so you hear the colour, not the level.
- **Ceiling** (drawer): holds the output's true peak under this level, so Clip Boost can't pass it. Off at the bottom.

## Band 2, Punch, High cut and Width

On the EDIT drawer's **Harmonics** page. Each one's default leaves Exciter sounding exactly as before, and a project saved with an older version opens with all of them there.

| Control | Range | Default | What it does |
|---|---|---|---|
| Freq 2 | 100 Hz up to Freq | 400 Hz | Where Band 2 starts. Band 2 runs from here up to Freq, so at or above Freq it has nothing to work on |
| Harmonics 2 | 0–100 % | 0 % | How much Band 2 adds. It drives the band from Freq 2 to Freq through the same clipper, Clip Boost and Character as the main band, for warmth and body under the air the main band adds. At 0 % Band 2 doesn't run. Mix Back sets both bands' level |
| Punch | 0–100 % | 0 % | Follows the attacks of the part above Freq. At 100 % the added part rises by up to 6 dB on attacks and falls by up to 6 dB in sustains, so picks and sticks come forward without the tails getting fizzy |
| High cut | Off, 4–20 kHz | Off | A 12 dB/oct low-pass on what Exciter adds, both bands, to tame fizz on bright sources. The dry signal is never filtered. Off at the top of the knob |
| Width | 0–150 % | 100 % | The width of what Exciter adds, not of the dry signal. Below 100 % the added part narrows towards the centre, and at 0 % it's mono. Above 100 % it spreads wider than the source. A mono fold-down hears the same added part at any setting |

The two captions on the page say the same in short: Band 2 adds harmonics from Freq 2 up to Freq, and Punch lifts the harmonics on attacks while High cut and Width act on the added harmonics only.

## Using it in other hosts

### Latency

Some settings change the plugin's latency: Oversampling. The plugin reports each change to the host, which delays the other tracks to match. Some hosts only read the new latency when playback stops and starts, so change these settings while stopped, or stop and start once after changing them; the tooltip says so too. In a host with no delay compensation, the track plays late by the latency, and nothing else goes wrong.

### Rendering and export

Offline renders, Audacity's Apply, freezing and exporting all sound the same as playback. When the host renders faster than real time, the plugin does the work it would otherwise do in the background before each block, so nothing is skipped.

## Menus and dialogs

Menus, tooltips, typed values and prompts are drawn inside the plugin window, in its own style, and follow the UI size. The preset menu groups **Factory** and **User** presets, marks the loaded one, and has **Save as new preset…** (Ctrl+S while the plugin window has focus), **Reload** to discard changes, **Rename…**, **Delete…** and **Open preset folder**. A **•** after the preset's name means something has changed since it loaded.

Typed values take their unit or not: `120`, `120 ms` and `0.12 s` all mean 120 ms, and `2k` means 2000 Hz.

The plugin asks before anything that can't be undone, such as deleting a user preset. The host's own menus, such as REAPER's right-click automation menu, and any bar or buttons the host draws around the plugin window keep the host's look.

## Undo, A/B and Compare

**A | B** in the header holds two complete sets of settings. Click the other letter to switch: the plugin glides to the other settings. Both sets, and which one is active, are saved with the project. Each starts as a copy of the other.

The **Prm** menu has the rest:

- **Undo** and **Redo** step back and forward through your changes: each drag, click, typed value or preset load is one step, up to 100. Ctrl+Z, Ctrl+Shift+Z and Ctrl+Y do the same while the plugin window has the keyboard focus; in REAPER the host usually keeps it, so use the menu. Automation, and changes the host makes (REAPER's own undo, loading a project), aren't steps. The history isn't saved with the project.
- **Copy A → B** (or B → A) copies the active set into the other one.
- **≈ Compare (level-matched)** plays the input instead of the output, at the volume that matches the output's loudness, so you hear what the plugin does without a change in loudness fooling you. The match is measured while Compare is off, over the last 3 seconds, and holds while it's on. It isn't a parameter: it can't be automated, isn't saved and turns off when you close the window. It's separate from **ON**.
- **I/O** shows the plugin's inputs and outputs.


## Density and Harmonics only

Both are on the drawer's **Main** page (from 1.7.6), and both work in projects from any version: a project made before 1.7.6 keeps its dip near Freq (see "New in 1.7.6") with them on too. At their defaults nothing changes.

**Density** is for material whose level moves a lot: a vocal with quiet phrases and loud sibilants, or a drum bus with soft ghost notes and loud cymbals. The classic curve excites loud passages far more than quiet ones. Density turns the part above Freq up before the clipper by as much as it's quiet (and down by as much as it's loud), up to a reference of -12 dBFS, and turns what the clipper makes back down afterwards. Its level follower catches each hit at once and lets go over 40 ms. Clip Boost still sets how hard the clipper is driven.

**Harmonics only** is for adding bite without adding brightness: a dull piano, or a vocal that's already bright enough. It fades the boosted copy out over 10 ms, so switching it while playing doesn't click.

## Credits

UI design based on "ReaPlugs (vst GUI)" by Eugene Reznik, CC BY 4.0 — https://www.figma.com/community/file/967866927752067729. Modified from the original.

## New in 1.7.6

From the second, sound-first review (docs/phase6-design/exciter.md). A project saved before 1.7.6 keeps its engine and sounds as it did; a Soul Exciter you insert from 1.7.6 on gets the first item.

**New instances only:**

- **No dip near Freq.** Exciter adds a boosted copy of the part above Freq along with its harmonics. That copy used to pass the high-pass after the clipper too, which turned it half a cycle around at Freq, so it cancelled part of the dry signal there, at every level: Drum Snap dipped 4 dB at 2.2 kHz, and Harmonics 100 % with Mix Back 0 dB 6 to 12 dB. Now only the harmonics pass that second high-pass. What's left is a dip of about 1 dB an octave below Freq, as on the classic hardware exciters. The top end is also the same at every Oversampling setting (with Oversampling Off it used to fall about 4 dB at 20 kHz). Auto gain is measured again for it.

**Every project:**

- **Density** and **Harmonics only** on the drawer's Main page (see "Density and Harmonics only"). Auto gain moves under Ceiling to make room.

## New in 1.7.5

These come from a review of every plugin's sound engine. A project saved before 1.7.5 keeps the engine it was made with, so it sounds exactly as it did; a Soul Exciter you insert from 1.7.5 on gets the fixes in the first list (see *Old projects keep their sound* in First steps).

**New instances only:**

- With **Harmonics** at 0 % and Band 2 off, the top band rests, so Exciter at its defaults uses almost no CPU (about 95 % less). It starts again from rest as Harmonics fades in.
- **Ceiling** holds the true peak the way Soul Limit does, and adds less latency while it's on: 64 samples at 48 kHz instead of 104.

**Every project** (the sound doesn't change):

- On a mono track it works out one channel, not two (about 11 % less CPU with Harmonics at 50 %), and its shaping costs less.
