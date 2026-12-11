# Soul Harmony: REAPER checklist

Install with `scripts\get-latest.ps1`, move the bundles to the default VST3 folder, then in REAPER, on a dry solo vocal (or a sung take of your own):

- [ ] Soul Harmony appears under VST3 as "Soul Harmony"; the window matches mockup 78 (Harmony from, Key, Scale, piano roll, SOPRANO, ALTO and TENOR cards, CHARACTER, DETECT, TONE, footer, Out/Wet/Dry) in indigo.
- [ ] At its defaults, with Key and Scale set to the song's: three voices in key (a third above, a third below, a sixth below), following the melody and keeping the singer's vibrato; the roll draws the sung line in grey and the voices in their shades, and the caption names the notes.
- [ ] Turn each voice's Interval, Level and Pan while it plays: no clicks; the voices move to their new notes (sliding at Glide 40 ms, jumping at 0).
- [ ] Each voice's checkbox turns it off and on without a click.
- [ ] Fixed mode: Key, Scale and Snap lead to scale dim; the first knobs show semitones (+4, −3, −8 by default); the voices keep those intervals whatever is sung.
- [ ] MIDI mode, with a MIDI item on the vocal's track: the voices sing the held notes (one note: all three; a three-note chord: Tenor the lowest, Soprano the highest), the caption lists the notes held, and the voices fade out when nothing is held. The first knobs read Octave; +1 moves that voice up an octave. MIDI channel set to 2: notes on channel 1 are ignored.
- [ ] Keep formants off: the voices a fifth up sound smaller, like a plain pitch shifter; on, they keep the singer's vowel. Formant −3 and +3: deeper and brighter voices on the same notes.
- [ ] Humanize 0 % and 100 %, Lag 0 and 50 ms: the voices go from exactly together to loose and late. Vibrato 50 %: added vibrato at Vib. rate.
- [ ] Breaths 0 %: the voices are silent in breaths and on "s" and "t"; 100 %: those sounds come through each voice. Sensitivity up: soft notes get voices; down: fewer.
- [ ] Low cut and High cut thin and darken the voices, not the lead.
- [ ] Snap lead to scale (Scale mode): a flat or sharp note in the lead is pulled into tune, with its vibrato kept; off, the lead is untouched.
- [ ] Listen to voices plays only the voices, shows LISTENING in the title strip, and turns off when the window closes.
- [ ] EDIT > Lead voice range Low, Mid and High: the latency REAPER shows changes (35, 27, 15 ms), and the voices stay in time with the lead; switching while it plays fades without a click. A low male voice needs Low.
- [ ] EDIT > Input Stereo on a stereo vocal: the voices keep its stereo and Pan works as a balance. Quality High: no audible change in tuning, a little more CPU.
- [ ] Bypass and the ON button: the lead comes through in time, without a click.
- [ ] Every preset loads (Thirds above, Close below, Octaves, Power fifths, Choir pad, MIDI chords, Deep double, Bright double, Pitch corrected lead); Save, reopen: the settings come back.
- [ ] Render offline twice: the renders match.
- [ ] On chords, a full mix or a drum loop: no loud wrong notes (the voices drop to the Breaths path).

## Phase 6 round 2 (v1.7.6)

- [ ] EDIT drawer: VOICE FORMANTS with Soprano, Alto and Tenor at 0.0 st, and Follow vibrato at 100 % under Lag; nothing overlaps the note above, at 100 % and 200 %. The note ends "unless Follow vibrato is turned down".
- [ ] A project saved with v1.7.5 that uses Harmony sounds exactly as before.
- [ ] A new instance, three voices, Humanize 100 %, on a held vowel: the voices' timing differs note to note, but a held note no longer wavers in pitch more than Humanize's gentle drift.
- [ ] Soprano formant +3 st: the top voice turns brighter, the others don't. Tenor −3: darker. Turning them while singing doesn't click.
- [ ] Follow vibrato 0 % on a vocal with wide vibrato: the voices sing straight notes and still change note at once; 50 % with Vibrato 20 %: a vibrato of their own. 100 %: as before.
- [ ] Hover over each new knob: the tooltip shows.
