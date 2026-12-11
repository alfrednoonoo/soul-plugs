# Soul DS: manual

A de-esser: it turns down "s", "sh" and "t" sounds in a voice, or harsh highs on cymbals and buses, only while they're too loud. By default it adds no latency and leaves the sound untouched when it isn't working.

## How it works

A detector listens to one frequency band, the sibilance band, around **Freq**. When that band gets louder than **Threshold**, the plugin turns it down, by at most **Range**.

- **Split** (default) turns down only the sibilance band, so the rest of the voice keeps its level. **Wide** turns the whole signal down, which sounds more natural on some voices and on buses.
- **Relative threshold** (default on) compares the band with the voice's own level, measured over 50 ms, instead of with 0 dBFS. Threshold then means "this many dB below the voice", so the same setting works on quiet and loud passages, and on a voice that moves away from the mic. Untick it for a fixed threshold, as on a classic de-esser.
- **Attack** and **Release** set how fast the cut comes in and goes away. The defaults (0.5 ms and 60 ms) catch an "s" without making the vowel after it dip.
- In Split, the cut is a bell that widens as it gets deeper: Width marks where the cut is half its depth, as on an EQ.

When nothing is being cut, the output is the input, bit for bit.

## The display

| Part | What it shows |
|---|---|
| Threshold meter | The detector level, with the Threshold handle over it, scaled 0 to -60 dB. Below it, Threshold in green, with "relative" under it when Relative threshold is on |
| GR | How far the band is being turned down right now, in green |
| History | The last 3 s: the detector level as a grey fill, Threshold as a green line, and the cut as a green fill from the top. Click or drag on it to set Threshold |
| Frequency ruler | 1 to 20 kHz. The green bar is the detection band and the blue handle is Freq. Drag the handle to move Freq, or the bar's edges to change Width. In Shelf, the bar runs from Freq to 20 kHz and only the handle moves |
| Out | The output's peak level |

## Controls

| Control | Range | Default | What it does |
|---|---|---|---|
| Threshold | -60 to 0 dB | -28 dB | How loud the band must get before it's turned down |
| Freq | 2-16 kHz | 6.2 kHz | The centre of the band, or where the shelf starts. Typed values take `6200` or `6.2k` |
| Width | 0.3-3 oct | 1.0 oct | How wide the band is. Locked in Shelf and Hiss |
| Band, Shelf, Hiss | | Band | Band listens to a range around Freq. Shelf listens to everything above Freq, for cymbals and bright buses. Hiss turns everything above Freq down while it's *quieter* than Threshold: see More controls |
| Range | -24 to 0 dB | -12 dB | The most it ever turns down |
| Attack | 0.1-20 ms | 0.5 ms | How fast the cut comes in |
| Release | 5-500 ms | 60 ms | How fast it lets go |
| Detector | Main input L+R, Mid, Side, L, R; Sidechain L+R, L, R | Main input L+R | What the detector listens to. Mid and Side catch sibilance in the centre or at the sides |
| Mode | Split, Wide | Split | See above |
| Relative threshold | on/off | on | See above |
| Listen | on/off | off | Plays only what's being removed. Use it to set Freq: sweep until you hear just the "s" sounds. It's temporary: see below |
| Link channels | on/off | on | Both channels get the same cut. Off, each side is de-essed on its own (Main input L+R and Sidechain L+R only) |
| Gain | -24 to +12 dB | 0 dB | The output level. The header knob is the same control |

**Listen is temporary,** so it can't end up in an export by mistake. While it's on, the checkbox is filled green and the title strip says **LISTENING**. It turns off when you close the plugin's window, and it's never saved: a project or preset always opens with it off. It isn't automatable, and undo and A/B leave it alone. An offline render only includes it if the window is open and it's on.

### EDIT drawer

| Setting | Choices | Default | What it does |
|---|---|---|---|
| Lookahead | Off, 1, 2, 5, 10, 15 ms | Off | Delays the audio but not the detector, so the cut is already moving when an "s" arrives. Adds that much latency. 10 and 15 ms are for slow-rising sibilants and mixing; they're too much delay to monitor through |
| Split filter | Minimum phase, Linear phase | Minimum phase | Linear phase splits the band with linear-phase filters, so nothing around the band shifts in phase. Its band edges are steeper, so it takes a little less off the edges of an "s". Adds about 53 ms of latency |
| Filter slope | 12, 24, 48 dB/oct | 12 dB/oct | See More controls |
| Reduce | Both, Mid, Side | Both | Where the cut lands. Both turns down left and right. Mid turns down only the centre, so a centre vocal is de-essed while wide cymbals keep their highs. Side turns down only the sides. Changing it fades out and back in |
| Ceiling | Off, -12 to 0 dBTP | Off | See More controls |

## Setting it up on a vocal

1. Put Soul DS after the vocal's EQ and compressor.
2. Tick **Listen** and play a part with plenty of "s" sounds. Drag the blue handle on the ruler until you hear mostly the "s" sounds. Untick Listen.
3. Lower **Threshold** until the GR meter shows a few dB on each "s" and nothing on the vowels. The history shows where each cut lands.
4. If it still sounds lispy, raise Range towards 0 dB. If the "s" sounds still poke out, lower Range, or try 1 or 2 ms of Lookahead.

The presets are good starting points: **Bright female vocal** and **Deep male vocal** move Freq, and **Podcast voice** adds lookahead.

## Factory presets

| Category | Preset | Settings |
|---|---|---|
| Vocals | Gentle vocal | Threshold -24, Range -6 |
| Vocals | Strong vocal | Threshold -32, Range -15, Release 40 ms |
| Vocals | Bright female vocal | Freq 7.5 kHz, Width 1.2 |
| Vocals | Deep male vocal | Freq 5 kHz, Width 1.0 |
| Vocals | Podcast voice | Threshold -26, Range -9, Lookahead 2 ms |
| Mix | Harsh cymbals | Split, Shelf at 8 kHz, Range -6, Release 120 ms |
| Mix | Bus taming | Wide, Shelf at 6 kHz, Threshold -30, Range -4 |
| Vocals | Vocal, s and sh | Dual band on: High at the defaults, Low at 3.5 kHz, Threshold -20, Range -9 |

## More controls

- **Learn** (footer): play the vocal and click it. The button reads "Listening..." and the note beside it says "2 s of playback"; after 2 s Threshold sits where only the "s" sounds go over it (the 90th percentile of the band's level). With Dual band on it sets Low threshold the same way.
- **Filter slope** (drawer): how sharply the detector picks out the band. Steeper ignores more of the voice around it. 12 dB/oct is the old sound.
- **Ceiling** (drawer): holds the output's true peak under this level. Off at the bottom; it adds a little latency while on.
- **Dual band** (the **High | Low** tabs in the top row): a voice has two kinds of sibilance, "s" high up (about 5 to 10 kHz) and "sh" lower (about 2.5 to 5 kHz). **High** is the band above, unchanged. The switch on the **Low** tab turns on a second band for "sh", with its own Freq (1 to 8 kHz, 3.5 kHz by default), Width, Threshold (-20 dB) and Range (-9 dB). Click a tab's name to show that band's settings in the Threshold meter, GR bar and the DETECTION and REDUCTION knobs; Band | Shelf dims for Low, which is always a band. Attack, Release, Detector, Mode, Relative threshold, Link channels, Lookahead, Filter slope and Listen are shared. On the ruler Low's band is the yellow bar under High's; drag its handle or edges, and click either bar to select its tab. The history shows Low's reduction in yellow. Learn sets both thresholds. In Split each band cuts only its own band; in Wide the whole signal goes down by the deeper of the two. Two bands catch "sh" much better than one widened band, and dull the vowels far less.
- **Reduce** (drawer, under Filter slope): Both, Mid or Side, as in the EDIT drawer table above. Pair Mid with Detector **Main Mid** to de-ess a centre vocal in a full mix without the cymbals dipping on every "s".
- **Hiss** (the third choice of the DETECTION switch): a quick fix for a hissy take. Hiss is heard in the gaps, when the music is quiet, so Hiss mode works the other way round from a de-esser: it turns everything above Freq down while that band is quieter than Threshold, by 1 dB for every dB under it, up to Range. Loud passages keep their highs; the gaps lose their hiss. Threshold is always in dBFS here (Relative threshold dims): set it a few dB above the hiss and under the highs of the music, with the history as a guide. **Release** is how fast it closes in a gap and **Attack** how fast it opens when the music comes back. Width dims, as in Shelf, and Learn dims, since it's made for sibilance. For steady noise under the music too, Soul FIR's Subtract mode does more.

## Latency

None by default. Lookahead adds 1, 2, 5, 10 or 15 ms (48, 96, 240, 480 or 720 samples at 48 kHz). The linear-phase split adds 2559 samples at 48 kHz (53.3 ms); it keeps about the same time at other rates. Hosts with delay compensation, REAPER included, line everything up for you. Change these while stopped, because some hosts only read a new latency when playback starts.

## CPU

About 0.5 % of one core at 48 kHz with 128-sample blocks at the defaults, in the CI measurements, and 1.7 % with the linear-phase split. Those runners are slower and noisier than a typical PC.

## Rendering and export

Offline renders and exports sound the same as playback, at any block size, in both split filters.

## Menus, undo, A/B and Compare

The preset browser, menus, tooltips, typed values and dialogs work as in the other Soul plugins (see `docs/gate-manual.md`, "Menus and dialogs" and "Undo, A/B and Compare"). Typed values take their unit or not: `60`, `60 ms` and `0.06 s` all mean 60 ms.

## New in 1.7.6

A Soul DS you insert from 1.7.6 on gets these; a project saved before keeps the sound it was made with.

**New instances only:**

- The detector measures the band's **energy** over 5 ms instead of holding its peaks. The vowels' buzz no longer reads almost as loud as an "s", so the cut lands on the "s" and leaves the vowels' air alone, and it ends with the "s": **Release** now sets how fast it lets go (before, the held peak kept it on for about 400 ms whatever Release said). Threshold is offset to match, so the default and the presets still sit between the vowels and the "s"; the Threshold meter shows the new level.
- **Shelf** and **Hiss** cut with a real high shelf: half the cut at Freq, all of it at the top, and nothing lifted below Freq (before, a 12 dB cut lifted 5 kHz by 1.5 dB).

**Every project, as new choices:** **Lookahead** 10 and 15 ms, in the EDIT drawer.

## New in 1.7.5

These come from a review of every plugin's sound engine. A project saved before 1.7.5 keeps the engine it was made with, so it sounds exactly as it did; a Soul DS you insert from 1.7.5 on gets the fixes in the first list (see *Old projects keep their sound* in First steps).

**New instances only:**

- **Threshold** and **Range** glide over 20 ms when they move, so automation and Learn don't step the cut.
- **Ceiling** holds the true peak the way Soul Limit does, and adds less latency while it's on: 64 samples at 48 kHz instead of 104.

**Every project** (the sound doesn't change):

- Less CPU: about 26 % less at the defaults, 40 % on a mono track, 45 % in Linear phase (which now works only on the bands it cuts).
- A broken input (values that aren't numbers, or are infinite) is read as silence.
