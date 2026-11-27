# Fancy Harmony: feature survey and approved design

Phase 5 (user, 22 November 2026; `docs/enhancements.md`): a harmonizer that sings tenor, alto and
soprano parts from one sung line, with pitch detection, formant-preserving shifting, and a key and
scale or MIDI. Researched on 27 November 2026 from vendor pages and 2026 round-ups (sources at the
end). The mockup is `reference/phase5/78__harmony_mockup.png` (source
`design/phase5-mockup-src/harmony.html`, rendered by `render.py`). **Layout approved and decisions 1 to 7 all A (user, 27 November 2026); 4B, a fourth Bass voice,
is kept as a possible later item.** The design note (`docs/harmony.md`: DSP, parameter ranges and
skews, latency, state, Python model, tests) follows the layout's approval, as Fancy TS and Fancy
Chorus did. Ideas only: no names, graphics or sounds are taken from any product.

## 1. Every feature found in the category

| # | Feature | Where it's found | Fancy Harmony |
|---|---|---|---|
| 1 | Several harmony voices from one voice (2 to 8, or 12) | Waves Harmony (8), Antares Harmony Engine (4), Eventide Quadravox (4), BLEASS Voices (4 + 8 MIDI), Kuassa Harmonitron (4) | **Main**, three voices: Soprano, Alto, Tenor (decision 4) |
| 2 | Intervals from a key and scale (diatonic) | Harmony Engine, Quadravox, BLEASS Voices, Pitchproof | **Main**, Harmony from **Scale**, Key and Scale menus |
| 3 | Fixed intervals in semitones | Harmony Engine, Harmonitron (±24), H910, Pitchproof | **Main**, Harmony from **Fixed** |
| 4 | MIDI notes or chords pick the voices' notes | Waves Harmony, Harmony Engine, BLEASS Voices | **Main**, Harmony from **MIDI** (decision 3) |
| 5 | Chord presets or a chord sequence | Waves Harmony's Automatic mode, Harmony Engine | Not planned: MIDI mode covers chords from the host |
| 6 | Drawn harmony lines in an editor | Waves Harmony's Graphical mode, Quadravox's Notation Grid | Not planned: MIDI items in REAPER do the same |
| 7 | Formant-corrected voices (no "chipmunk") | Harmony Engine, Waves Harmony, BLEASS Voices | **Footer**, Keep formants (on by default) |
| 8 | Formant shift for a different character or gender | Waves Harmony (per voice), Harmony Engine's throat modelling, BLEASS Voices (per voice) | **Main**, Formant (one knob for all voices; decision 6) |
| 9 | Humanize: timing and pitch drift so voices don't lock to the lead | Harmony Engine, Duet, Quadravox (detune, delay offsets) | **Main**, Humanize; drawer Lag |
| 10 | Vibrato added to the voices | Harmony Engine (per voice), Duet | **Main**, Vibrato; drawer Vib. rate |
| 11 | Per-voice level and pan | all | **Main**, each voice's card |
| 12 | Per-voice filters | Waves Harmony | **Main**, TONE card (one Low cut and High cut on all voices) |
| 13 | Unison choir: each voice doubled 2 to 16 times | Harmony Engine's Choir | **Later** (CPU; Fancy Chorus after it gives width) |
| 14 | Pitch correction of the lead | BLEASS Voices, Pitchproof's tuner | **Footer**, Snap lead to scale (decision 7) |
| 15 | Glide between the voices' notes | implied by the "humanize" round-ups | **Main**, Glide |
| 16 | Breaths and consonants handled apart from sung notes | not named by vendors; the cause of most "robot" artefacts | **Main**, DETECT card: Breaths (how much unpitched sound the voices keep) |
| 17 | Detector sensitivity | Harmony Engine's tracking settings | **Main**, Sensitivity |
| 18 | Feedback, freeze, delay per voice | H910, Quadravox | Not planned: an effect, not a harmony part; Fancy Delay does it |
| 19 | Modulation matrix, MPE | BLEASS Voices | Not planned |
| 20 | Wet / dry (lead) balance | all | Wet (voices) and Dry (lead) faders |

## 2. Proposed design (mockup 78)

- **Accent: a new ninth accent, indigo `#6F6CF2`** (decision 1), with two lighter shades for the
  voices: Soprano `#6F6CF2`, Alto `#9C9AF6`, Tenor `#C6C5FA`.
- **Size:** 760 × 545 with the title strip: the Phase 2 width, taller than Chorus for a second row of
  cards (decision 5). Right column Out, Wet (voices), Dry (lead).
- **Top row:** Harmony from (Scale, MIDI, Fixed), Key (C to B), Scale (Major, Natural minor,
  Harmonic minor, Melodic minor, Dorian, Mixolydian, Major pentatonic, Minor pentatonic). Key and
  Scale grey out in MIDI and Fixed modes; MIDI mode shows the held notes on the right.
- **Display card:** a piano roll of the last 4 s, with the key's notes lit: the sung pitch in grey and
  each voice in its shade, and on the right the sung note with its cents and each voice's note now.
- **Voice cards:** SOPRANO, ALTO, TENOR, each with an on tick and Interval, Level, Pan. Interval is in
  scale steps (−2 octaves to +2 octaves, "+3rd", "−6th") in Scale mode, semitones (−24 to +24) in
  Fixed mode, and becomes Octave (−2 to +2) in MIDI mode, where the held notes go to the voices from the
  lowest (Tenor) up.
- **Second row:** CHARACTER (Formant, Humanize, Glide, Vibrato), DETECT (Sensitivity, Breaths), TONE
  (Low cut, High cut on the voices, blue as every filter knob).
- **Footer:** Keep formants, Snap lead to scale, Listen to voices (temporary, §0.3), EDIT.
- **Drawer:** Lead voice range (Low from 60 Hz, Mid from 80 Hz, High from 150 Hz: sets the latency),
  Input (Mono sum, Stereo), MIDI channel, Quality (Normal, High), Lag, Vib. rate, Output.
- **Engine (for the design note):** a pitch detector (YIN or McLeod's normalised square difference,
  with a voiced/unvoiced decision from its clarity) feeding a pitch-synchronous overlap-add (PSOLA)
  shifter per voice: grains two periods long, centred on the detected pitch marks, laid out again at
  the new period. PSOLA keeps the formants by itself (Keep formants on); Formant and Keep formants off
  resample each grain. Unvoiced sound (breaths, s, t) is passed to each voice unshifted, scaled by
  Breaths. Latency is about two periods of the lowest note looked for, so it follows Lead voice
  range: about 34, 26 or 15 ms, reported to the host, with the dry lead delayed to match. One voice
  costs roughly what Fancy Chorus does; the detector is shared.

## 3. Decisions for the user

1. **Accent.** **A (R):** a new ninth accent, indigo `#6F6CF2`, added to `fancy::ui::colours`;
   Harmony will often sit on the same vocal track as Chorus, so they shouldn't share. **B:** share
   Chorus's pink (both add voices). **C:** share Verb and Room's purple.
2. **Name.** **A (R):** Fancy Harmony, `com.fancyplugs.harmony`. **B:** another name.
3. **MIDI mode.** **A (R):** Scale, MIDI and Fixed from the start. MIDI input makes it a VST3 effect
   with an event input (REAPER: send MIDI to the track) and, on the Mac, an AU "music effect"
   (`aumf`) rather than a plain effect; Logic and Live both list those. **B:** Scale and Fixed now,
   MIDI as a later item.
4. **Voices.** **A (R):** three, named Soprano, Alto and Tenor, each on or off and free to take any
   interval (the names are colours and order, not ranges). **B:** four, with a Bass voice, which
   needs a wider window. **C:** three now, a Choir multiplier (2 to 4 unison copies each) later.
5. **Window.** **A (R):** 760 × 545, two rows of cards, everything on the main page. **B:** Chorus's
   760 × 465, with CHARACTER and DETECT moved to the drawer.
6. **Formant per voice.** **A (R):** one Formant knob for all voices (a fourth knob per voice card
   doesn't fit at 760 px). **B:** per voice, in the drawer.
7. **Snap lead to scale** (corrects the lead's own pitch, as a light pitch correction). **A (R):** in,
   off by default, using the same detector and shifter, with no extra latency. **B:** left out: Fancy
   Harmony doesn't touch the lead.

## Sources

- [6 Best Harmonizer Plugins I Found 2026](https://pluginerds.com/6-best-harmonizer-plugins/) (BLEASS Voices, Eventide H910, Waves Harmony, Antares Harmony Engine, Eventide Quadravox, Kuassa Harmonitron, Pitchproof, Duet)
- [Waves Harmony](https://www.waves.com/plugins/waves-harmony), [Synth and Software on its release](https://synthandsoftware.com/2022/08/new-waves-harmony-plugin/)
- [Antares: Best Vocal Harmonization Plugins 2026](https://www.antarestech.com/blog/best-vocal-harmonization-plugins-2026), [Mastering.com on Harmony Engine](https://mastering.com/harmony-engine/)
- [Best Vocal Harmonizer Plugins (2026)](https://piruzlabs.com/guides/best-vocal-harmonizer-plugins)
