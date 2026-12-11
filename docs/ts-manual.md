# Soul TS manual

A transient shaper: it makes the start of each hit louder or quieter (**Attack**) and the ring after it longer or shorter (**Sustain**), whatever the level, so a quiet snare and a loud one are shaped the same. Use it to make drums snap or sit back, tighten a loop, tame a room, or bring out a pluck. Design note: `docs/ts.md`.

## The window

![Soul TS](images/ts.png)

1. **Contour** (top left): the shape of Sustain's work over Length after each hit. **Sharp** lets go quickly and then gently, **Medium** evenly, **Smooth** holds on and then lets go.
2. **Detector** (top right): what finds the hits: this track (**Main input L+R**), the **Sidechain** (pins 3/4 in REAPER), or this track's **Mid** or **Side**. A sidechain chosen but silent shows a red note on the display.
3. **The display**: the input in grey, the output in orange and the gain Soul TS applies as a white line (0 dB dashed, up is louder), over the last 3 s. Each detected hit is marked with a dot.
4. **ATTACK**: **Attack** turns the start of each hit up (right, to +24 dB) or down (left, to -24 dB). **Speed** (1 to 50 ms) is how long the start counts as the attack: short for clicks, longer for plucks.
5. **SUSTAIN**: **Sustain** turns the ring after each hit up or down (+-24 dB). **Length** (20 to 1000 ms) is how long after each hit it works, so it never lifts the noise between hits. **Pump** (0 to 100 %) dips the level just after each attack, for a pumping, breathing feel.
6. **DETECT**: **Sensitivity** is how small a jump in level counts as a hit (higher catches softer ones). **Highpass** keeps low notes from triggering the detector; Off at the bottom.
7. **Footer**: **Clip output** puts a soft clipper on the output, so a raised attack can't clip harshly. **Link channels** shapes both channels together from the louder one. **Listen to change** plays only what Soul TS changes; it turns off when you close the window and is never saved. **EDIT** opens the drawer.
8. **Right column**: the output meter, and the **Wet** (shaped) and **Dry** (untouched, lined up with the shaped signal) faders, for parallel shaping.

At Attack 0, Sustain 0 and Pump 0 nothing changes: the audio passes through to the bit.

## Listen to change

Tick **Listen to change** in the footer to hear only what Soul TS adds or takes away: the raised attacks, the lowered tails, Pump's dips. It's the shaped signal minus the dry one, so with Attack and Sustain at 0 you hear nothing. While it's on, the checkbox is filled orange and the title strip shows a **LISTENING** tag, as in the screenshot. It turns off when you close the window, and it's never saved in a project or preset.

## EDIT drawer

![EDIT drawer](images/ts-edit.png)

- **Lookahead** (Off, 1, 2 or 5 ms): delays the audio so Attack acts on a hit's very first sample. It adds that much latency.
- **Oversampling** (Off, 2x, 4x): runs Clip output at a higher rate, so it doesn't alias. It only runs, and only adds latency, while Clip output is ticked.
- **Channels**: shape both channels (**Stereo**), or only the **Mid** (centre) or the **Side** (width).
- **Lowpass**: keeps highs from triggering the detector; Off at the top.
- **Dead band** (0 to 6 dB, 1 by default): hits that would change the level by less than this are left alone.
- **Output**: the output level, the same as the header's knob.
- **Focus** (Off, or 40 Hz to 1 kHz; Off by default): Attack acts only above this frequency, so the low end under each hit (a bass note, the kick's body) stays where it is while the click is raised or softened. Sustain and Pump still act on the whole sound. Off acts on the whole sound, as before.
- **Clip curve** (Standard or Soft): the shape of Clip output. **Standard** rounds peaks from -6 dBFS and flattens them at +3.5 dBFS. **Soft** rounds them more gently, starting a little earlier, up to +6 dBFS, for less of the hard edge on big overs. Dimmed while Clip output is off.

## Tips

- Snare snap: Attack +8, Speed 5 ms. Room tame: Sustain -8, Length 300 ms.
- For a kick under bright overheads, set Highpass low so cymbals don't fire it, or Lowpass so only the kick does.
- Raise Attack a lot? Tick Clip output, so the peaks round off instead of clipping.

## Presets

Default; Snare snap, Kick punch and Room tame (Drums); Tighten loop and Pump (Mix); Guitar pluck and Sustain bloom (Instruments).

## New in 1.7.5

These come from a review of every plugin's sound engine. A project saved before 1.7.5 keeps the engine it was made with, so it sounds exactly as it did; a Soul TS you insert from 1.7.5 on gets the fixes in the first list (see *Old projects keep their sound* in First steps).

**New instances only:**

- A detector **Highpass** or **Lowpass** costs nothing while it's off, and starts from rest when you switch it on.

**Every project** (the sound doesn't change):

- About 40 % less CPU.

## New in 1.7.6

A Soul TS you insert from 1.7.6 on gets these; a project saved before keeps the sound it was made with.

**New instances only:**

- A negative **Sustain** never lets the tail swell back: the tail decays at its own rate, Sustain dB lower, at any Length and Contour. A sound that comes in without a hit (a pad fading in after a tom) is let go of over Length.
- The detector holds each peak for 25 ms, so a low note's waveform no longer counts as hits: bass and toms keep their tone with Attack raised.
- With Clip output oversampled, **Dry** now lines up in phase with the shaped signal, so Wet and Dry together no longer dip at the top.

**Every project, as new settings** (each starts where the sound doesn't change): **Focus** and **Clip curve**, in the EDIT drawer.
