# Soul EQ manual

Soul EQ is a parametric equalizer with up to 24 bands, each on the whole signal or on the left, right, mid or side alone. It has a spectrum analyzer, an optional linear-phase mode, and Match, which fits bands to a reference's tone. It doesn't cramp near Nyquist, so a high boost keeps its shape at 44.1 kHz.

## The graph

| Gesture | What it does |
|---|---|
| Drag a handle | Sets Freq and Gain. Shift makes it finer |
| Alt-drag a handle, or use the mouse wheel | Sets Q |
| Double-click a handle | Resets the band |
| Double-click empty space | Adds a band there |
| Right-click a handle | Band type, Slope, Channel, On, Delete band |
| Delete or Backspace | Deletes the selected band, as its × does: it asks first if you've changed the band since adding it, and Enter deletes or Esc keeps it. Ctrl+Z brings a deleted band back |

The white line is the total response. The filled shapes are the individual bands, and the orange line is the analyzer. The left scale is EQ gain in dB. The right scale is for the analyzer, in dBFS.

To type a value, click it, or Ctrl-click anywhere on a knob or fader. Enter or clicking away applies it, and Esc cancels. Units are optional, and frequencies can be typed as `2500` or `2.5k`. A number past the limits stops at the limit, and text with no number in it changes nothing.

## Band controls

Click a tab or a handle to choose a band. In Compact mode these controls float over the graph, and handles do the choosing.

| Control | Range | Default | What it does |
|---|---|---|---|
| Type | See below | Shelf, Band, Band, Shelf | The filter's shape |
| Freq | 20 Hz–24 kHz | 80, 500, 2000, 8000 Hz | Centre or corner frequency |
| Gain | -24 to +24 dB | 0.0 dB | Boost or cut. The note in brackets is the one nearest Freq |
| Q | 0.1–30 | 0.707 or 1.0 | Narrower as it rises. On pass filters and shelves, 0.707 is flat, and more adds a resonant peak |
| Power icon | | on | Takes the band out without losing its settings |
| + | | | Adds a band above the selected one |
| × | | | Removes the selected band |

| Type | Gain | Slope | Notes |
|---|---|---|---|
| Low shelf, High shelf | yes | yes | Gain is reached well past Freq, with half of it at Freq |
| Band | yes | no | A bell. It never turns into a notch, however deep the cut |
| Notch | no | no | A true null at Freq |
| Low pass, High pass | no | yes | Up to 48 dB/oct, or Brickwall (96 dB/oct) |
| Band pass | no | no | Unity at Freq |
| All pass | no | no | Changes phase only |
| Tilt | yes | yes | Pivots at Freq: -Gain/2 below and +Gain/2 above |

Changing Freq, Gain or Q is smooth. Changing a band's type or slope, or switching it, fades the band out and back in over about 20 ms.

## Channel

The small chip under the type, left of DYN, sets what the band works on:

| Chip | Channel | What the band filters |
|---|---|---|
| ST | Stereo | Both channels, the same way. The default |
| L, R | Left, Right | One channel. The other passes untouched |
| M | Mid | What the two channels share: `(L + R) / 2`. Vocals, bass, kick and snare in most mixes |
| S | Side | What differs between them: `(L - R) / 2`. Width, reverb, hard-panned parts |

A band that isn't Stereo carries its letter on its handle. Typical uses: a Side high-pass at 120 Hz to keep the low end mono, a Side high shelf for air without brightening the vocal, a Mid cut around 300 Hz that leaves the guitars at the sides alone.

With any band off Stereo there's no single total, so the white line shows the total for the selected band's channel, and the graph's top right says which: "total: Mid" is what a centred signal hears, "total: Side" what the difference between the channels hears, and "total: Left" or "Right" what a signal in that channel alone keeps there. Select a Stereo band to see Mid. To see what a Side band does to the sound, set the analyzer's Channel to Side in EDIT.

Changing Channel fades the band out and back, as changing its type does, and it can be automated. A dynamic band listens to its own channel. Linear phase follows Channel too. On a mono track every band works on the one channel and the chip is greyed.

## Dynamic bands

A Band (bell), Low shelf, High shelf, Tilt or Notch can be made **dynamic** with the **DYN** chip under its type. Its gain then moves between its Gain and Gain + Range, following how loud the signal is in that band's own region, so it only boosts or cuts when it needs to. With DYN on, the dynamic controls appear to the right of Q, in the band's colour:

| Control | Range | Default | What it does |
|---|---|---|---|
| Threshold | -60 to 0 dB | -24 dB | The level where the band starts to act. A sine's level is its RMS: a full-scale sine is -3 dB |
| Range | -30 to +30 dB | -6 dB | How far the gain can move. Negative cuts, positive boosts. It's all used 12 dB past Threshold, with a soft start over the 6 dB around it |
| Attack | 0.1-200 ms | 5 ms | How fast the band moves when it starts to act |
| Release | 5-2000 ms | 80 ms | How fast it goes back |
| Above, Below | | Above | Above acts when the level rises over Threshold (taming a harsh peak); Below acts when it falls under (lifting a weak region) |
| Sidechain | | off | The band listens to the sidechain input instead of the main input |

The band hears the input before the EQ: a band pass at its Freq and Q for a bell or notch, everything below Freq for a low shelf, and everything above it for a high shelf or tilt. While the signal stays clear of Threshold, a dynamic band is exactly the same as a static one.

**On the graph,** a dynamic band shows its static curve as usual, plus its reach, the curve at Gain + Range, as a lighter fill with a dashed edge. The white total curve includes where each dynamic band is now, so it moves inside the reach as you play. For the selected band, the top-left corner reads, for example, "reach −6 dB · now −3.6 dB".

**A dynamic notch** works as a dynamic cut: it lets everything through while quiet, and cuts by up to Range at its Freq and Q as the level rises. A positive Range does nothing on a notch. Band pass, low pass, high pass and all pass can't be dynamic.

**Linear phase:** dynamic bands need Minimum phase. In Linear mode the DYN chip is greyed out, with the tooltip "Dynamic bands need Minimum phase", and dynamic bands keep their static Gain. They come back to life when you switch to Minimum.

Dynamic bands add no latency. In Compact mode the floating card widens while the selected band is dynamic.

## Main controls

| Control | Range | Default | What it does |
|---|---|---|---|
| Gain fader | -inf to +12 dB | 0.0 dB | Level after the bands |
| Header knob | -24 to +12 dB | 0.0 dB | Output level |
| ON pill | | on | Bypass, with a short fade. The dry signal stays time-aligned |

## Checkboxes

| Checkbox | Default | What it does |
|---|---|---|
| Log-scale automated freq. | on | With it on, an automation envelope moves Freq evenly in octaves. With it off, it moves Freq evenly in Hz. Ticking it doesn't move any band, but existing Freq envelopes will then mean something different |
| Show grid | on | The grid lines. The numbers always show |
| Show phase | off | The total phase in yellow, with the graph's height being ±180°. It's flat in Linear mode |
| Compact mode | off | Hides the lower panel, so the graph gets the room |

## EDIT drawer

| Setting | Options | Default | What it does |
|---|---|---|---|
| Phase | Minimum, Linear | Minimum | Linear keeps every frequency time-aligned, at the cost of latency. Use it for multi-mic or parallel work |
| FIR length | 2048–65536 | 8192 | Linear mode only. Longer holds low-frequency detail better and adds latency. The graph's total curve shows what the chosen length really does: a 60 Hz bell at +6 dB, Q 2, draws about +3 dB at 2048 and +5.4 dB at 8192. 32768 and 65536 are for very low, narrow bands and Brickwall cuts on a master; their latency (0.4 and 0.8 s) is for mixing and rendering, not for playing through |
| Oversampling | Off, 2x, 4x | Off | Minimum mode only. Rarely needed, because the filters already hold their shape |
| Slope | 6–48 dB/oct, Brickwall (96) | 12 dB/oct | For the selected band. Brickwall is for Low pass and High pass; a shelf or Tilt set to it stays at 48 dB/oct |
| Bell shape | Constant, Proportional | Constant | For every Band (bell) type band. Constant keeps a bell's width at any gain. Proportional widens small boosts and cuts and narrows large ones, as many console EQs do: at Q 1 a 3 dB bell is twice as wide, 12 dB is unchanged, 18 dB a fifth narrower. The width follows the band's set Gain, so a dynamic bell keeps its width while it moves; with its Gain at 0 dB it is at its widest (a quarter of Q). Q's knob shows the value you set; the graph draws the real curve, and Match fits through it |
| Analyzer | Off, Pre, Post | Post | Before or after the EQ. The graph's corner shows which |
| Size | 4096, 8192, 16384 | 8192 | Larger shows more low-frequency detail and reacts more slowly |
| Window | Hann, Blackman-Harris | Blackman-Harris | Blackman-Harris separates a loud tone from nearby quiet ones better |
| Overlap | 50 %, 75 % | 75 % | Higher updates more smoothly |
| Channel | Mid, Side, Left, Right | Mid | What the analyzer shows. Mid is the two channels' sum, as before |
| Graph range | Auto, ±6, ±12, ±18, ±24 dB | Auto | Auto is ±12 dB, or ±18 dB in Compact mode |
| Pink tilt | off/on | off | Adds 4.5 dB per octave about 1 kHz, so pink noise reads flat |
| Peak hold | off/on | off | Adds a fainter line at the highest level. Turn it off to clear it |
| Smoothing | 0–100 % | 50 % | How slowly the analyzer line moves |
| Character | Clean, Subtle, Warm | Clean | A little saturation after the bands, before Output. See More controls |

## Match

Match makes the track's tone follow a reference's. It learns the long-term average spectrum of both and writes the difference into free bands as ordinary bells and shelves, which you can then move, automate or delete like any others. It adds nothing to the sound path.

Click **MATCH** in the header, left of EDIT. A card opens over the graph.

**With the reference on another track (Sidechain):** send the reference to the EQ's sidechain, as for a dynamic band (see "How to sidechain"). Click **Learn** and play the song: both spectra learn at once. Click it again to stop.

**With one source at a time (Captured):** play the reference through this track and click **Learn reference**; click again to stop. Then play your material and click **Learn current**.

The graph shows the reference in purple, the current in grey, and the correction Match is aiming for as a dashed white line. The card shows the seconds learned. **Match** is ready after 3 s of each; 20 to 30 s of the loudest section gives a steadier result. Silence isn't counted, so gaps do no harm.

| Control | Range | Default | What it does |
|---|---|---|---|
| Source | Sidechain, Captured | Sidechain | Where the reference comes from |
| Smoothing | 1/12 to 1 octave | 1/3 oct | How much detail of the difference is kept. Wider gives fewer, broader bands |
| Amount | 0-100 % | 100 % | How far towards the reference to go |
| Bands | 1-24 | 8 | The most bands Match may use. It uses fewer when more wouldn't help, and never more than are free |
| Low, High | 20 Hz-1 kHz, 1-20 kHz | 30 Hz, 18 kHz | Nothing is matched outside them |
| Clear | | | Forgets both spectra |

What Match does and doesn't touch:

- It matches tone, not loudness: a reference that's simply louder gives no bands.
- No band it writes is more than 12 dB, and the correction is held to 12 dB.
- Your own bands stay, and Match works around them: it aims for the total, your bands included, to reach the reference.
- Press Match again after changing Amount or Smoothing: the bands it wrote last time are replaced, not added to. A Match band you've edited since is yours, and stays.
- One Undo takes a whole Match back.
- It listens before the EQ, to both channels' sum, and writes Stereo bands.

The spectra and the card's settings are saved with the project, so you can reopen it and match again without learning again. They aren't part of presets.

## Analyzer calibration

A sine at -12 dBFS reads -12 dB on the right-hand scale. The analyzer shows the sum of both channels divided by two, so a signal in only one channel reads 6 dB low.

## Latency

| Setting | Latency at 44.1 or 48 kHz |
|---|---|
| Minimum, oversampling off | 0 samples |
| Minimum, 2x | 5 samples |
| Minimum, 4x | 6 samples |
| Linear, 2048 | 1152 samples |
| Linear, 4096 | 2304 samples |
| Linear, 8192 | 4608 samples |
| Linear, 16384 | 9216 samples |
| Linear, 32768 | 18432 samples |
| Linear, 65536 | 36864 samples |

At 88.2 kHz and above, Linear's FIR is 2, 4 or 8 times longer in samples, so its latency in ms stays about the same.

Changing Phase, FIR length or Oversampling gives one short dropout while the new latency settles.

## Resizing

Drag the window's edge in REAPER. The graph takes the extra room. The smallest size is 724 x 464; below 781 wide, MATCH in the header is its icon alone. Parameter > UI size still scales everything.

## More controls

- **Band solo:** Ctrl-drag a band's handle (Cmd-drag on a Mac) to hear only the part of the sound that band works on, for as long as you hold the mouse. Nothing is saved.
- **Auto gain** (settings row): keeps the output as loud as the input whatever the curve does, worked out from the curve itself. The trim shows at the graph's bottom right ("auto -2.3").
- **Reach** (a dynamic band's settings): how far past Threshold the band reaches its full Range, 1 to 48 dB. 12 dB is the classic curve; lower is harder and more compressor-like, higher gentler.
- **Analyzer > Pre + Post:** the input's spectrum, dimmer, under the output's. **Freeze** (top right of the graph) holds the current spectrum under the live one, to compare a change with the moment before; click again to let go.
- **Brickwall slope** (Slope, for Low pass and High pass): 96 dB/oct. Everything past the corner goes and what's above it is untouched: a third of an octave past a 100 Hz high-pass is 32 dB down, a third of an octave inside it is level. In Minimum phase it rings about twice as long as 48 dB/oct (about 30 ms at 100 Hz, 100 ms at 30 Hz), which can smear a kick's low end; use Linear phase when that matters, with FIR length 16384 for a corner below about 300 Hz (a shorter FIR softens a low Brickwall's corner). If you've drawn automation for a band's Slope in an older project, it now lands one step lower on the list; the saved Slope itself loads as it was.
- **Character** (EDIT drawer): **Clean** is the EQ as it always was. **Subtle** adds faint odd harmonics, about 0.1 % at -12 dBFS. **Warm** adds more, led by the 2nd harmonic, about 1.6 % at -6 dBFS. Quiet material passes at its own level; only peaks are coloured, and the level changes by under 0.25 dB at -6 dBFS. It runs at the oversampled rate when Oversampling is on. Auto gain doesn't count it. Changing it fades over 10 ms.

## Spectral dynamics

A dynamic band moves its whole bell or shelf when the level in its region passes Threshold. With **SPECTRAL** on (the chip under ST and DYN, shown while DYN is on), it does the same per frequency inside its shape instead: each frequency has its own level, its own Attack and Release, and its change is weighted by the band's shape, full at its centre and nothing where its curve is flat. A resonance inside a wide band is then cut on its own, and the rest of the band is left alone: the tool for a ringing snare, a harsh vowel or a boomy note.

- The band's **Threshold**, **Range**, **Reach**, **Attack**, **Release**, **Above | Below** and **Sidechain** keep their meaning, but **Threshold is the level at one frequency**: a tone at -20 dB triggers a spectral band as it triggers an ordinary one, while broadband sound spreads its level over many frequencies and rarely does. Set Threshold by the resonance's level, a little under it.
- The band's static **Gain** still applies as before; only the dynamic part works per frequency.
- On the graph the white total shows a narrow dip where something is being cut, instead of the whole bell moving, and **now** reads the deepest point.
- The first spectral band adds **21 ms of latency** (1024 samples at 48 kHz), reported to the host; the last one switched off takes it away. Switching fades out and back in, as Linear phase does.
- Spectral needs **Minimum phase**, as DYN does: in Linear phase the chip dims and spectral bands play their static settings.
- In the band list a spectral band's DYN cell shows its reach and a ringed **S**.

## Band list and groups

The switch at the left end of the band tabs has two views. **Bands** is the band editor: one band at a time, with its knobs. **List** shows every band in use as a row of a table, in the same place, so you can see and change them all at once.

Each row has the band's number in its colour, its power button, **Type** (click for the menu, with the Slope for cuts), **Freq**, **Gain** and **Q** (drag a value, click it to type one, double-click to reset, as on the knobs; Gain shows — for types without gain), **Ch** (the band's channel), **Dyn** (its dynamic Range, or — if it isn't dynamic; click it to open the band in Bands), **Group**, **S** (hold it to hear only what the band works on, as Ctrl-drag on a handle does) and **×** to delete the band. Click a row to select its band on the graph; double-click it to open the band in Bands. **+ Add band** under the last row adds one. In the default window six rows show at once. A taller window shows more: the list takes the height beyond the default window's graph, up to all 24 bands in a window about 1040 px tall, and in a wider one its columns spread out, up to 1100 px. With more bands than fit, the list scrolls. In the narrowest windows the gaps after Q close up, so every row's Solo and × stay in view. The rows stay in band order. The view you leave it on is saved with the project. In Compact mode the switch hides with the band tabs.

**Groups** link bands so they move together: choose **A**, **B**, **C** or **D** in a band's Group (in the list, or in its handle's right-click menu). Moving one band of a group, from its handle, its knobs, the list or a typed value, moves the others the same way: Freq and Q by the same ratio, Gain by the same number of dB. Bands without gain (cuts, notches, band-passes and all-passes) follow Freq and Q only. When one band of the group reaches the end of its range, the whole group stops there, so its shape is kept. Type, Slope, Channel, power and the dynamic settings stay per band. A grouped band's handle and tab carry its letter in a small grey tag. To move one band on its own, set its Group to —, move it, and set it back.

A group follows only what you do in the plugin's window. Host automation of one band's Freq, Gain or Q moves that band alone, so automation written on two bands of a group can't fight. A group move is one undo step, and every band it moves is recorded as automation while you write it. Groups don't change the sound, so projects from before them load and play exactly as they did.

## Presets

Default, Low Cut, Vocal Presence, Smile, Air, Telephone and Linear Master. **+ New** saves your own.

## Using it in other hosts

### How to sidechain

The plugin has an optional input called **Sidechain**, mono or stereo, which is off until the host turns it on. It's only used by dynamic bands with **Sidechain** ticked; every other band ignores it.

- **REAPER:** set the track to 4 channels, send the source track to channels 3/4, and check the plugin's pins (the I/O button) map 3/4 to the sidechain.
- **Cubase:** switch on the sidechain button at the top of the plugin window, then pick the source in the plugin's sidechain routing.
- **Ableton Live 10.1 and later:** open the Sidechain section of the plugin's device and choose the source track.
- **Tracktion Waveform:** use the input button at the top left of the plugin window to add a sidechain input from another track.
- **UA LUNA:** use LUNA's sidechain routing for the insert, as UA's LUNA manual describes.
- **Audacity** has no sidechain routing. A band with Sidechain ticked hears nothing there, so it stays static, and the plugin shows the warning.

If a dynamic band has Sidechain ticked and nothing arrives for 2 s while the main input plays, the plugin shows "No sidechain signal: check track routing (REAPER: pins 3/4)".

### Latency

Some settings change the plugin's latency: Phase, FIR length and Oversampling. The plugin reports each change to the host, which delays the other tracks to match. Some hosts only read the new latency when playback stops and starts, so change these settings while stopped, or stop and start once after changing them; the tooltip says so too. In a host with no delay compensation, the track plays late by the latency, and nothing else goes wrong.

### Rendering and export

Offline renders, Audacity's Apply, freezing and exporting all sound the same as playback. When the host renders faster than real time, the plugin does the work it would otherwise do in the background before each block, so nothing is skipped.

## Menus and dialogs

Menus, tooltips, typed values and prompts are drawn inside the plugin window, in its own style, and follow the UI size. The preset menu groups **Factory** and **User** presets, marks the loaded one, and has **Save as new preset…** (Ctrl+S while the plugin window has focus), **Reload** to discard changes, **Rename…**, **Delete…** and **Open preset folder**. A **•** after the preset's name means something has changed since it loaded.

Typed values take their unit or not: `120`, `120 ms` and `0.12 s` all mean 120 ms, and `2k` means 2000 Hz.

The plugin asks before anything that can't be undone, such as deleting a user preset. The host's own menus, such as REAPER's right-click automation menu, and any bar or buttons the host draws around the plugin window keep the host's look.

## Undo, A/B and Compare

The header has, between the I/O pill and the output knob:

- **↶ Undo** and **↷ Redo** step back and forward through your changes: each drag, click, typed value or preset load is one step, up to 100. Their tooltips name the step. Ctrl+Z, Ctrl+Shift+Z and Ctrl+Y do the same while the plugin window has the keyboard focus; in REAPER the host usually keeps it, so use the buttons. Automation, and changes the host makes (REAPER's own undo, loading a project), aren't steps. The history isn't saved with the project.
- **A | B** holds two complete sets of settings. Click the other letter to switch: the plugin glides to the other settings. Both sets, and which one is active, are saved with the project. Each starts as a copy of the other. **→** copies the active set into the other one. Switching and copying are undo steps.
- **≈ Compare** plays the input instead of the output, at the volume that matches the output's loudness, so you hear what the plugin does without a change in loudness fooling you. While it's on, the button is lit and shows the matching gain, such as **+2.4 dB**. The match is measured while Compare is off, over the last 3 seconds, and holds while it's on; it stays within ±24 dB, and isn't updated while either signal is quieter than -70 LUFS. Compare isn't a parameter: it can't be automated, isn't saved and turns off when you close the window. It's separate from **ON**.

Adding, deleting and resetting bands, and dragging them on the graph, are undo steps too.

## New in 1.7.6

A Soul EQ you insert from 1.7.6 on gets the first list; a project saved before keeps the sound it was made with.

**New instances only:**

- **Character** adds only its harmonics. Subtle and Warm used to dull the top end as well (2 dB at 10 kHz, 12 dB at 20 kHz with Oversampling off); now quiet material passes flat to 20 kHz and the harmonics are the same as before.
- **Dynamic bands** low down no longer follow a bass note's waveform. A dynamic bell at 40-200 Hz with a short Attack used to wobble with each cycle and add distortion; the cut now holds through the note's cycle, and its timing is otherwise as before.
- **Spectral** bands read each frequency's level over a sixth of an octave instead of three FFT bins, so their cut is steadier on noisy material such as cymbals and breath.
- **Linear phase** shapes its filter with a Hann window, which holds the curve a little closer at every length.
- **Auto gain** matches loudness as you hear it, on whatever you put it on. It listens to the track's own balance of lows and highs (over the last 10 seconds or so) and keeps the output as loud as the input to within about 0.2 LU, where before a bass boost on pink-like material could come out 1.5 dB quieter. Band changes still trim at once; the trim only drifts slowly as the music's balance changes, and silence doesn't move it. When you switch it on it settles within about 3 seconds, usually in 1. Switched off and on again, it starts from the trim it had, then follows what's playing now.

**Every project, as new choices:**

- **Bell shape** in the EDIT drawer (see the table): Constant, as before, or Proportional.
- **FIR length** 32768 and 65536.
- A factory preset, **Air 40k** (Tone): a gentle 6 dB/oct shelf of +4 dB that sounds like a 40 kHz air shelf below 20 kHz.

## New in 1.7.5

These come from a review of every plugin's sound engine. None of them changes the sound, so every project gets them, old or new.

- Less CPU: 8 bells about 42 % less, 24 bells about 32 % less, dynamic bands about 6 % less.
- In Linear mode the graph's total curve shows what the chosen **FIR length** really does, so a short length's weaker low end is drawn (see FIR length in the EDIT drawer).
