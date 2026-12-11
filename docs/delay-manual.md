# Soul Delay: manual

Up to 16 delay taps, each with its own time, feedback, filters and place in the stereo field.

## The tap map

The top of the window shows time from left to right, with beats marked and times in ms. The white bar is the dry signal. Each tap is a coloured bar, and faded bars are its feedback repeats. The axis covers four beats and extends for longer taps.

| Gesture | What it does |
|---|---|
| Drag a handle left or right | Sets the time. In Note mode it snaps to note lengths |
| Shift-drag a handle | Sets a free time, and moves the tap to ms mode |
| Drag a handle up or down | Sets Volume |
| Click a handle | Selects the tap |

## Tabs

The numbered tabs select a tap, and `+` adds one after it. On the right, `S` solos the tap, the power icon turns it off, and `×` deletes it. One tap always remains.

While any tap is soloed, the others are silent but keep running, so their tails are still there when you unsolo. A tap that's off takes no input and makes no sound.

## Time

- **ms:** Length is a time, from 0 to 10,000 ms. 0 ms is one sample, because a loop can't be shorter.
- **Note:** the Length knob or the dropdown picks a note value from 1/1 to 1/64. The switch below picks straight, dotted or triplet. The time follows the host's tempo, and the line under the switch shows the result. A multiplier from ×1 to ×16 is in EDIT.

Note lengths stop at 10 seconds. If the host gives no tempo, the plugin keeps the last one it had, starting at 120 BPM. The header shows the tempo in use, such as **120.0 BPM (host)**; "(host)" means it comes from the host rather than the fallback.

**Smooth time changes** decides what happens when a time moves. On, the old and new times crossfade over 30 ms, so there's no pitch change. Off, the delay glides to the new time, and the pitch bends like tape.

## Tap controls

| Control | Range | What it does |
|---|---|---|
| Feedback | 0-100 %, or 110 % with Saturate on | How much of each repeat comes back |
| Lowpass | 200 Hz-22 kHz, Off at the top | Darkens the tap |
| Highpass | 20 Hz-5 kHz, Off at the bottom | Thins the tap |
| Resolution | 4-24 bit, off at 24 | Reduces bit depth for a lo-fi sound |
| Width | 0.00-2.00 | 0 is mono, 1 is unchanged, above 1 is wider |
| Pan | 100 L-100 R | Balance, so the centre is unchanged and a hard pan silences the other side |
| Volume | -inf to +12 dB | The tap's level |
| Pitch | -12 to +12 st, 0 is off | Shifts the tap's repeats in pitch, again on every pass through the feedback loop (see Reverse and Pitch below) |
| Direction (the switch under Feedback) | Forward, Reverse | Drawn as a right- and a left-pointing triangle; hover over either for its name. Reverse plays the repeats backwards (see Reverse and Pitch below) |

Feedback above 100 % only applies with Saturate on. If it's set higher and Saturate is off, the knob keeps its position but the tap runs at 100 %.

## Footer

These follow the selected tap, except Smooth time changes, which applies to the whole plugin.

- **Filters inside feedback loop:** on, each repeat goes through the filters and Resolution again, so repeats get darker as they fade. Off, every repeat is filtered once and keeps the same tone.
- **Ping-pong:** repeats alternate left and right. The input is summed to mono, and Pan chooses the starting side, with the centre starting left.
- **Saturate feedback:** adds a soft clipper to the tap's output and loop, including the first echo. It keeps the tap below 0 dBFS at any feedback, and allows up to 110 %.

With Feedback above 0 % and Saturate off, a safety curve keeps a loop from running away. It only touches peaks above -0.9 dBFS.

## Wet and Dry

Wet sets the level of all the taps, and Dry the level of the input. They're independent, so Dry at -inf gives only the delayed signal. For use on a send, set Dry to -inf.

## Typing values

To type a value, click it, or Ctrl-click anywhere on a knob or fader. Enter or clicking away applies it, and Esc cancels. Units are optional. Text with no number in it changes nothing, and a number past the limits stops at the limit.

- Frequencies accept `2500` or `2.5k`. To switch a filter off, type `22k` for Lowpass or `20` for Highpass.
- Pan accepts `60 L`, `L60`, `60 R` or `-60`.
- Length in Note mode accepts `1/8` or `8`.
- Length in ms mode takes milliseconds.
- Pitch accepts `7`, `-12` or `-0.1`, and shows `+7.00 st`.

The header knob has no value text, so it opens with Ctrl-click. Output in EDIT is the same control.

## Motion page

The **Tone | Motion** switch at the right of the tab row swaps the selected tap's knob card. Tone has the controls above; Motion has these. A tab with Tape or BBD shows a small **T** or **B** in its corner.

| Control | Range | What it does |
|---|---|---|
| Character | Clean, Tape, BBD | Clean is the plain delay. Tape adds a soft saturation, a low bump around 90 Hz and a top end that dulls with every pass through the loop. BBD is a dark, band-limited bucket-brigade sound whose top falls as the time gets longer, with a faint noise that follows the signal |
| Amount | 0-100 % | How strong the character is. Unused on Clean |
| Flutter (right of Amount) | 0-100 % | Fast tape speed flutter, 5 to 15 times a second, on top of the wow that Rate, Depth and Random set. At 100 % it is about 3 cents. It moves both sides together, as a tape's capstan does, and works with any Character. 0 is off |
| Rate | 0.1-10 Hz | Speed of the wow and flutter |
| Shape (the wave switch under Rate) | Sine, Triangle | The wobble's shape, drawn as a sine wave and a triangle wave; hover over either for its name. **Sine** sweeps the pitch smoothly up and down, lingering at the ends. **Triangle** holds the pitch at +Depth, then at -Depth, flipping each half cycle: a steady detune, with a tape-like warble at slow rates. Its flips are rounded so they don't jump |
| Depth | 0-50 cents | The peak pitch change. 0 is no modulation |
| Random | 0-100 % | How much of the motion is a slow random wander rather than a steady wobble |
| Stereo | 0-180° | How far ahead the right channel's wobble runs. 0° moves both sides together, so the repeats stay centred; 90°, the default, widens them a little; 180° moves the sides in opposition, the widest. Width still scales it |
| Diffusion | 0-100 % | Smears each repeat into the next inside the loop, so repeats turn into a wash |

Switching Character or Shape, or turning Stereo, while playing is click-free. Shape and Stereo do nothing while Depth is 0.

## EDIT

The `EDIT` link in the footer holds the note multiplier for the selected tap, Output, Swing and Ducking.

- **Swing (50-75 %):** moves Note-mode taps that land on an odd eighth note later. 50 % is straight; at 60 % and 120 BPM a 1/8 tap moves from 250 to 300 ms. Quarter notes and other even eighths don't move.
- **Ducking:** turns all the repeats down while the input is above **Threshold** (-60 to 0 dB). **Amount** (0-24 dB, 0 is off) is how far they dip, and **Release** (20-2000 ms) how quickly they come back after you stop.
- **Nudge repeats off the grid** (under Ducking, off by default): moves each tap's time by a fraction of a millisecond, never more than 1 ms, so the repeats of different taps never land on exactly the same sample. Several taps on the beat grid then blend into a smoother wash instead of stacking into one loud, flanged click. The drift stays under 3 ms after 4 seconds of repeats, which still sounds on the beat.
- **Saturate curve** (Exact or Fast) isn't on screen and isn't automatable: new instances use a fast curve, and projects saved before v1.5.0 keep the exact one so they render as before.

## Latency

None.

## More controls

- **Freeze** (tap graph): the repeats hold for as long as it's on and new input isn't heard, for pads and transitions. It fades in and out over 30 ms and can be automated.
- **Ceiling** (drawer): holds the output's true peak under this level, so feedback at 100 % and over can't clip the bus. Off at the bottom.

## Reverse and Pitch

Both are on the Tone page and belong to the selected tap. The window is 884 px wide to fit Pitch beside the other six knobs.

**Reverse** (the direction switch under Feedback, on ◀) plays the tap's repeats backwards. The tap cuts what comes in into windows one tap time long and plays each window backwards, so a note swells in and ends on its attack. Where a note lands depends on where it fell in its window: the swell always ends at a window's edge. Each window fades in and out over 5 ms, so its edges don't click. In Note mode, while the host plays, the windows start on the tap's own note grid, so swells end on the beat; in ms mode, or with the transport stopped, they count from when the tap started. Feedback works as usual: every repeat comes back reversed. Lowpass, Highpass and Resolution colour the reversed sound; Character and Diffusion colour the repeats after the first. A reversed tap's tab shows a small ◀ in its bottom-right corner, on both pages. Windows longer than 5 s, or long ones with Pitch raised, are shortened so the tap never reads further back than its 10 seconds of memory.

**Pitch** shifts the tap's repeats. The shift sits inside the feedback loop, so each repeat is shifted again: +12 st climbs in octaves (440, 880, 1760 Hz and on), -12 falls, +7 climbs in fifths, and a small amount such as ±0.1 st drifts slowly out of tune. With Feedback at 0 it's one shifted echo. The repeats still land on the tap time, except on taps shorter than 27 ms, which land that much late. Feedback keeps its meaning: each pass loses about 0.2 dB more than without Pitch. Rising repeats are filtered before each shift, so nothing folds back down from above the top of the range. Turning Pitch on fades the shifted sound in over about a tenth of a second; moving it glides over 30 ms.

With Reverse on, Pitch changes the reversed playback's speed instead: each echo is shifted once rather than climbing. With **Freeze** on, a pitched loop holds where it is instead of climbing.

## Memory

Each instance reserves about 67 MB at 48 kHz, and about 540 MB at 384 kHz, so that adding a tap never allocates while audio runs.

## Using it in other hosts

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

Adding and deleting taps, and dragging them on the map, are undo steps too.

## New in 1.7.6

From the second review of the sound engine. A project saved before 1.7.6 keeps the engine it was made with, so it sounds exactly as it did.

**New instances only:**

- **Random** on the Motion card wanders smoothly: before, its pitch jumped a little each time it picked a new direction, which could sound like a faint tick on sustained notes. At Random 100 % the drift now never goes past Depth, so it is a little calmer on average than before.

**New controls** (every project; off by default, so nothing changes until you turn them on):

- **Flutter** on the Motion card, beside Amount.
- **Nudge repeats off the grid** in the EDIT drawer.

## New in 1.7.5

These come from a review of every plugin's sound engine. A project saved before 1.7.5 keeps the engine it was made with, so it sounds exactly as it did; a Soul Delay you insert from 1.7.5 on gets the fixes in the first list (see *Old projects keep their sound* in First steps).

**New instances only:**

- **Rate** and **Random** on the Motion card glide when they move, so turning or automating them doesn't click.
- **Amount** (Character) and Ducking's **Threshold** glide too.
- **Ceiling** holds the true peak the way Soul Limit does, and adds less latency while it's on: 64 samples at 48 kHz instead of 104.

**Every project** (the sound doesn't change):

- Plain taps (Character Clean; no Motion, Diffusion, Pitch, Reverse or Freeze) use about half the CPU: 16 taps 53 % less, one tap 42 % less.
- While **Freeze** is on, or a tap's Feedback is 100 % or more, Delay tells the host its tail never ends (60 s in Audio Unit hosts), so a render that includes tails keeps the repeats.
