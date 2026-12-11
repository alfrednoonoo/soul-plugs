# Soul DS-Mini: manual

A one-knob de-esser. Pick what you're de-essing, then turn **Amount**. It runs the same engine as Soul DS, so any setting here sounds exactly like Soul DS set the same way, and you can carry it over (see "Save as Soul DS preset").

## Controls

| Control | Range | Default | What it does |
|---|---|---|---|
| Profile | see below | Female voice | What it listens for. The ‹ › arrows step through the profiles. The line under it shows the band |
| Amount | 0-10 | 5 | How much it de-esses. 0 does nothing at all; 5 is moderate; 10 is strong |
| Listen | on/off | off | Plays only what's being removed. It's temporary: see below |
| GR | | | How far it's turning down right now |
| Out | | | The output's peak level |

**Amount** moves two things together: where turning down starts (1 dB lower per step, measured against the voice's own level) and the most it can turn down (1.8 dB more per step). At 5 it starts 29 dB below the voice (on Soul DS's scale) and takes off at most 9 dB; at 10, 34 dB and 18 dB. A project made before 1.7.6 keeps the older 4 dB per step, which went with the older detector (see New in 1.7.6).

**The display** shows the last 3 s: the level in the profile's band as a grey fill, what's turned down in blue from the top, and a dashed line where turning down starts. Amount moves the line.

**Listen is temporary,** so it can't end up in an export by mistake. While it's on, the checkbox is filled blue and the title strip says **LISTENING**. It turns off when you close the plugin's window, and it's never saved: a project or preset always opens with it off. It isn't automatable, and undo and A/B leave it alone.

## Profiles

| Profile | Listens to | Speed |
|---|---|---|
| Female voice | 4.3-11.4 kHz | fast (0.5 ms in, 60 ms out) |
| Male voice | 3.5-7.1 kHz | fast |
| Sibilance (any voice) | everything above 5 kHz | fast |
| Harshness | 2.3-5.3 kHz | slower (2 ms, 120 ms) |
| Acoustic guitar | string squeak, 2.1-4.2 kHz | medium (1 ms, 80 ms) |
| Bowed strings | rosin, 2.4-6.7 kHz | slower |
| Hiss | hiss above 5 kHz, in the gaps | opens in 0.5 ms, closes over 60 ms |

The band is where the cut reaches half its depth; it's deepest in the middle. Switching profile while playing crossfades over 50 ms, so it never clicks.

## EDIT drawer

| Setting | Choices | Default | What it does |
|---|---|---|---|
| Mode | Split, Wide | Split | Split turns down only the band. Wide turns down the whole signal, which can sound more natural on some voices |
| Lookahead | Off, 2 ms | Off | Starts turning down 2 ms before an "s" arrives. Adds 2 ms of latency (96 samples at 48 kHz), which REAPER compensates |
| Link channels | on/off | on | Both channels are turned down together, on the louder one |
| Save as Soul DS preset… | | | See below |

## Save as Soul DS preset

When you want more control than one knob, click **Save as Soul DS preset…** in the EDIT drawer and give it a name. Open Soul DS, click the preset name, and pick it from the **From DS-Mini** category: Soul DS now sounds exactly the same, with every setting this profile and Amount use (Freq, Width, Threshold, Range, Attack, Release, Mode, Lookahead, Link channels and Output) laid out for you to change.

The file goes in `%APPDATA%\Soul Plugs\Soul DS\Presets\From DS-Mini\`.

## Factory presets

| Category | Preset | Settings |
|---|---|---|
| | Default | Female voice, 5 |
| Vocals | Gentle female, Strong female | Female voice, 3 and 7 |
| Vocals | Gentle male, Strong male | Male voice, 3 and 7 |
| Vocals | Podcast | Sibilance, 5, Lookahead 2 ms |
| Vocals | Harsh vocal | Harshness, 4 |
| Instruments | Acoustic guitar | Acoustic guitar, 5 |
| Instruments | Strings | Bowed strings, 4 |

**Hiss** (after the divider) is the other way round from the rest: it turns everything above 5 kHz down while it's quiet, in the gaps between phrases, and leaves loud passages bright. Amount sets how loud the highs may be and still count as a gap (-56 dBFS plus 4 dB per step, so -36 dBFS at 5) and how deep it cuts (1.8 dB per step). Raise Amount until the hiss in the pauses drops; if quiet singing starts to lose its air, lower it. Auto holds the knob in Hiss. Save as Soul DS preset carries it over as Soul DS's Hiss mode.

## Auto Amount

Click **Auto** beside the Amount knob and DS-Mini rides Amount with how sibilant the voice is: up to 3 more on harsh passages, up to 3 less on soft ones, around where you set the knob. The knob's arc shows the amount in use.

## Latency and CPU

None by default; 2 ms with Lookahead. The CPU is the same as Soul DS's at the same settings, about 0.5 % of one core at 48 kHz in the CI measurements, and briefly twice that during a profile change.

## Menus, undo, A/B and Compare

As in the other Soul plugins (see `docs/gate-manual.md`, "Menus and dialogs" and "Undo, A/B and Compare"). Click Amount's value to type one.

## New in 1.7.6

A Soul DS-Mini you insert from 1.7.6 on gets these; a project saved before keeps the sound it was made with.

**New instances only:**

- Soul DS's new detector (the band's energy over 5 ms): the cut lands on the "s", leaves the vowels' air alone and ends with the "s". **Amount** is re-spaced for it: each step lowers where turning down starts by 1 dB instead of 4, since the new level puts about 10 dB between vowels and "s". At 5 the "s" in the tests' voice is cut about 6 dB and its vowels' highs by 0.2 dB.
- The **Sibilance** and **Hiss** profiles cut with a real high shelf, so they no longer lift the band just below 5 kHz.
- **Auto Amount** reads the engine's own measure of the band, so it costs nothing extra; it rides as before.

## New in 1.7.5

These come from a review of every plugin's sound engine. A project saved before 1.7.5 keeps the engine it was made with, so it sounds exactly as it did; a Soul DS-Mini you insert from 1.7.5 on gets the fixes in the first list (see *Old projects keep their sound* in First steps).

**New instances only:**

- **Amount**, and Auto Amount's moves, glide over 20 ms, so automation and Auto Amount don't step the cut.

**Every project** (the sound doesn't change):

- Less CPU: about 26 % less, 40 % on a mono track.
- A broken input (values that aren't numbers, or are infinite) is read as silence.
