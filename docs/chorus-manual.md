# Soul Chorus manual

A chorus: copies of the sound, each slightly delayed and slowly moving in pitch, spread across the stereo field. Use it for width, shimmer and thickness, a doubled vocal, a vibrato or a flanger's jet sweep. Design note: `docs/chorus.md`.

## The window

![Soul Chorus](images/chorus.png)

1. **Mode** (top): **Classic**, one LFO with the voices offset evenly; **Ensemble**, a second, faster LFO so the voices shimmer and don't beat in step; **Dimension**, half the depth with left and right moving opposite ways, for steady width; **Doubler**, smooth random drift instead of an LFO, like a second take; **Flange**, short delays (Delay covers 0.3 to 10 ms) for jet sweeps with Feedback. Changing Mode never changes Voices.
2. **The display**: each voice's delay over the last 2 s, the first voice brightest, and on the right where each voice sits between left and right. Its caption shows the voices and the rate.
3. **MOTION**: **Rate** (0.05 to 10 Hz) is how fast the voices move: slow for width, fast for vibrato. With Tempo sync on it becomes a note length (4/1 to 1/32, plain, dotted or triplet). **Depth** (0 to 100 %) is how far each voice's delay moves, so how much its pitch wobbles: the defaults, 0.8 Hz and 45 %, detune by about 20 cents. **Delay** (1 to 30 ms) is each voice's average delay. **Feedback** (-90 to +90 %) sends the voices back into themselves; positive and negative give different combs.
4. **VOICES**: **Voices** (1 to 6), **Spread** (how far apart the voices' LFOs are: 0 moves them together; 100 %, the default, spreads them round the whole cycle so a mono sum doesn't wobble) and **Width** (how far apart they sit in stereo: 0 is mono).
5. **TONE**: **Low cut** and **High cut** filter the chorus (Off at the bottom and the top). **Age** gives it an old bucket-brigade chorus's character: darker, a little saturated, with faint hiss.
6. **Footer**: **Tempo sync** locks the LFO to the host's tempo and, while the host plays, to its position in the song. **Keep bass mono** keeps the chorus's lows below the Low cut frequency in the centre. **Listen to wet** plays only the chorus voices; it turns off when you close the window and is never saved. **EDIT** opens the drawer.
7. **Right column**: the output meter, and the **Wet** (the voices, -3 dB by default) and **Dry** faders. Soul Chorus adds no latency.

## Listen to wet

Tick **Listen to wet** in the footer to hear only the chorus voices, without the dry signal, to set Rate, Depth, Voices and the tone controls by ear. Wet and Dry stay where they are; Listen overrides them while it's on. The checkbox is filled pink and the title strip shows a **LISTENING** tag, as in the screenshot. It turns off when you close the window, and it's never saved in a project or preset.

## EDIT drawer

![EDIT drawer](images/chorus-edit.png)

- **LFO shape**: Sine, Triangle or Smooth random (Doubler always drifts at random).
- **Input**: Stereo keeps the input's stereo; Mono sums it first, for a mono source made wide.
- **LFO phase** (0 to 180°, 90 by default): how far the right channel's motion is behind the left's. 0 moves them together; more is wider.
- **Ducking** (0 to 100 %): turns the chorus down while the input is louder than -24 dBFS, by up to 24 dB, and brings it back over about a quarter of a second, so it fills the gaps.
- **Output**: the output level, the same as the header's knob.

## Tips

- High Feedback in Flange mode can rise by 15 dB or more at the comb's peaks: trim Output.
- For a vibrato, one voice, Wet 0 dB and Dry off (the Vibrato preset).
- On a bass or a kick-heavy loop, leave Low cut at 150 Hz or so with Keep bass mono on, so the low end stays solid.

## Presets

Default; Classic chorus and Wide pad (Instruments); Dimension width (Mix); Vocal double (Vocals); Slow flange, Vibrato and Lo-fi wobble (Creative).

## New in 1.7.6

**New instances only** (a project saved before keeps its sound):

- **Smooth random** (Doubler always, and the Smooth random LFO shape) keeps moving through its points instead of pausing at each, so the wobble no longer beats once a cycle. Its depth is as before; at very short Delays with deep Depth the sweep is held back a little sooner, so it never reaches the start of the line.
- **Age** is gentler at low settings: at the default 25 % it adds about half the distortion it did; Age 100 % is unchanged.
- **Flange** sweeps evenly through the octaves instead of lingering low and rushing through the top. Its limits are the same, so on average it sits a little brighter.

**Presets and defaults:**

- **Vocal double** is now a separate voice 20 ms late with little wobble (Delay 20 ms, Depth 30 %), a double rather than a chorus.
- **Spread** is 100 % by default, so the voices' wobbles cancel when the track is summed to mono. Factory presets follow it; saved projects and your presets keep the Spread they hold.

## New in 1.7.5

These come from a review of every plugin's sound engine. A project saved before 1.7.5 keeps the engine it was made with, so it sounds exactly as it did; a Soul Chorus you insert from 1.7.5 on gets the fixes in the first list (see *Old projects keep their sound* in First steps).

**New instances only:**

- **Low cut**, **High cut** and **Keep bass mono** cost nothing while they're off (about 15 % less CPU); switched on, they start from rest under their fade.

**Every project** (the sound doesn't change):

- Chorus tells the host how long its tail rings, so a render keeps the last repeats.
- Ducking costs less.
