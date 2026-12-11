# Soul Harmony manual

Three extra voices, Soprano, Alto and Tenor, sung from one lead vocal. Each voice follows the singer's pitch at an interval taken from a key and scale, from MIDI notes you play, or fixed in semitones, and keeps the singer's vibrato and timing. The vowels keep their colour, so a voice a fifth up doesn't sound like a cartoon. Design note: `docs/harmony.md`.

It is made for one voice singing one note at a time. On chords, a full mix or noise it finds no steady pitch, and the voices drop to the quiet Breaths path rather than sing a wrong note.

## The window

![Soul Harmony](images/harmony.png)

1. **Harmony from** (top): **Scale** takes each voice's note from **Key** and **Scale**, a number of scale steps from the note being sung, so the harmony stays in key as the melody moves. **MIDI** gives the voices the notes you hold on a MIDI keyboard or in a MIDI item. **Fixed** moves each voice by a set number of semitones, whatever the key. Key and Scale are dimmed outside Scale mode. In MIDI mode a caption at the right lists the notes held.
2. **The piano roll**: the last 4 s, scrolling. The sung pitch is the grey line, drawn while there's a note to follow; each voice is a line in its own shade of indigo: Soprano the strongest, Tenor the palest. The key's notes are lit (in MIDI and Fixed modes, every semitone, dimly). The caption at the top right shows the note being sung, how many cents it is off that note, and each voice's note now. The roll follows the singer up and down.
3. **SOPRANO, ALTO and TENOR**: one card each. The checkbox turns the voice on or off. The first knob is the voice's **Interval**, and what it means depends on the mode: in Scale mode, scale steps from the sung note (−14 to +14, shown as "+3rd", "−6th", "+8ve", or in the pentatonic scales as "+2 notes"); in Fixed mode, semitones (−24 to +24); in MIDI mode the knob becomes **Octave** (−2 to +2), and the voice sings its held note moved by that many octaves. Each mode keeps its own setting, so switching modes never loses one. **Level** (−inf, −60 to +6 dB) and **Pan** (100 L to 100 R) place the voice in the mix. The defaults are a third above (pan 40 R), a third below (40 L) and a sixth below (centre).
4. **CHARACTER**: **Formant** (−12 to +12 st) moves the voices' vowel colour up or down without changing their notes: down sounds deeper and larger, up smaller and brighter. **Humanize** (0 to 100 %) lets each voice drift a little in timing and pitch, on its own, as real singers do; 0 % is exact. **Glide** (0 to 500 ms) slides each voice to its new note instead of jumping. **Vibrato** (0 to 100 %) adds vibrato to the voices, up to ±50 cents, each voice out of step with the others; the voices keep the singer's own vibrato unless **Follow vibrato** in the EDIT drawer is turned down.
5. **DETECT**: **Sensitivity** (0 to 100 %) sets how sure the pitch detector must be before the voices sing: higher follows a breathy or quiet voice, lower ignores more bleed and noise. **Breaths** (0 to 100 %) is what the voices play where there's no note, in breaths and in "s", "t" and "f" sounds: at 0 % they're silent there, at 100 % each voice plays the unshifted sound at its own Level.
6. **TONE**: **Low cut** (Off, 20 to 1000 Hz) and **High cut** (1 to 20 kHz, Off) filter the three voices together, 12 dB per octave; the lead isn't filtered.
7. **Footer**: **Keep formants**, on by default, keeps the voices' vowels where the singer's are; off, the vowels move with the pitch, as in a plain pitch shifter. **Snap lead to scale** gently corrects the lead's own tuning to the nearest note of the scale, keeping its vibrato; it works in Scale mode only, so it's dimmed in MIDI and Fixed. **Listen to voices** mutes the lead so you hear the voices alone (see below). **EDIT** opens the drawer.
8. **Right column**: the output meter, and the **Wet** (the voices, −3 dB by default) and **Dry** (the lead, 0 dB) faders.

## MIDI mode

![MIDI mode: A3, C4 and E4 held](images/harmony-midi.png)

Choose **MIDI** and play or draw notes on the same track as the vocal (in REAPER, a MIDI item on the vocal's track, or a send from a MIDI track). The voices take the held notes from the lowest: one held note goes to all three voices; two go to Tenor (the lower) and to Alto and Soprano (the upper); with three or more, Tenor, Alto and Soprano take the three highest, lowest first. Each voice sings its note moved by its **Octave**, with the singer's vibrato. With no note held the voices fade out. **MIDI channel** in the drawer limits it to one channel. Without MIDI, Scale and Fixed modes work as normal.

In MIDI mode each card's first knob is **Octave** (−2 to +2), **Key**, **Scale** and **Snap lead to scale** are dimmed, and the caption beside Scale reads, for example, "A3 C4 E4 held", or "no note held". The piano roll lights every semitone dimly, since there's no key.

## Fixed mode

![Fixed mode: intervals in semitones](images/harmony-fixed.png)

Choose **Fixed** for intervals that don't follow a key: each card's first knob is **Interval** in semitones (−24 to +24; +4, −3 and −8 by default), and every voice keeps exactly that distance from the singer, whatever note is sung. Use it for octaves (+12, −12), power fifths (+7, −5), or Interval 0 with Formant moved for a double-tracked effect (the Deep double and Bright double presets). **Key**, **Scale** and **Snap lead to scale** are dimmed, and the piano roll lights every semitone dimly.

## Listen to voices

Tick **Listen to voices** in the footer to hear only the three voices, without the lead, to set their levels, intervals and tone by ear. Wet and Dry stay where they are; Listen overrides Dry while it's on. The checkbox is filled indigo and the title strip shows a **LISTENING** tag, as in the screenshot. It turns off when you close the window, and it's never saved in a project or preset.

![Listen to voices on](images/harmony-listening.png)

## EDIT drawer

![EDIT drawer](images/harmony-edit.png)

- **Lead voice range**: the lowest note the detector looks for, which also sets the latency. **Low** (from 60 Hz, 35 ms latency) for bass voices, **Mid** (from 80 Hz, 27 ms, the default) for most singers, **High** (from 150 Hz, 15 ms) for higher voices, with the least delay. Hosts compensate for the latency, and the lead is delayed to match. Changing it fades the sound out and back in over a few milliseconds.
- **Input**: **Mono sum** (the default) shifts one mono voice and places each with Pan; **Stereo** shifts left and right separately, keeping a stereo vocal's image, and Pan works as a balance. The detector always listens to the mono sum.
- **MIDI channel**: Any, or 1 to 16: the channel MIDI mode listens to.
- **Quality**: **Normal**, or **High** for finer pitch tracking, at about twice the detector's CPU.
- **Lag** (0 to 50 ms, 15 by default): how far behind the lead the voices come in, a little more for each lower voice (Soprano 0.8 ×, Alto 1 ×, Tenor 1.2 ×), so they don't start exactly together. It adds no latency.
- **Vib. rate** (3 to 8 Hz, 5.5 by default): the speed of the Vibrato knob's added vibrato.
- **Output** (−24 to +12 dB): the output level, the same as the header's knob.
- **VOICE FORMANTS: Soprano, Alto, Tenor** (−6 to +6 st, 0 by default): moves one voice's vowel colour up or down on top of Formant, so the voices sound like different singers: up is brighter and smaller, down darker and larger. Try +1 on Soprano and −1 on Tenor.
- **Follow vibrato** (0 to 100 %, 100 by default): how much of your own vibrato and pitch scoops the voices copy. At 100 % they follow every wobble, as before; lower it for straighter voices, and add their own with Vibrato. New notes are still followed at once; only a slow slide between notes is smoothed a little.

## Tips

- Use it on a dry, solo vocal, before reverb and delay: the detector follows one note at a time.
- For a natural backing, try Humanize 30 to 70 % and Lag 15 to 30 ms (the Choir pad preset), and turn Wet down so the voices sit behind the lead.
- If the voices drop out on soft or breathy notes, raise Sensitivity; if they chatter on bleed or noise, lower it.
- A bass or baritone below about 80 Hz needs Lead voice range set to Low.
- Snap lead to scale with the voices off and Wet at −inf (the Pitch corrected lead preset) is a gentle pitch correction on its own.

## Presets

Default (a third above, a third below and a sixth below); Thirds above, Close below, MIDI chords, Deep double, Bright double and Pitch corrected lead (Vocals); Octaves, Power fifths and Choir pad (Creative).

## New in 1.7.6

From the second review of the sound engine. A project saved before 1.7.6 keeps the engine it was made with, so it sounds exactly as it did.

**New instances only:**

- **Humanize**'s timing now changes between notes instead of during them. Before, a held note's voices slid slightly in pitch as their timing drifted (up to about 36 cents at Humanize 100 %); now each note keeps its timing, and only Humanize's own pitch drift (±12 cents at 100 %) moves it.

**New controls** (every project; their defaults keep the sound as it was):

- **VOICE FORMANTS** (Soprano, Alto, Tenor) and **Follow vibrato** in the EDIT drawer.

## New in 1.7.5

These come from a review of every plugin's sound engine. None of them changes the sound, so every project gets them, old or new.

- A MIDI note sent in an empty block, or timed past a block's end, is no longer lost.
- Harmony tells the host how long its tail rings (70 ms), so a render keeps the voices' last moments.
- The voices' reads cost a little less CPU.
