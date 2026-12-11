# Fancy TS: REAPER checklist

Install with `scripts\get-latest.ps1`, then in REAPER:

- [ ] Fancy TS appears under VST3 as "Fancy TS"; the window matches mockup 50 (Contour, Detector, display, ATTACK, SUSTAIN, DETECT cards, footer, Out/Wet/Dry).
- [ ] At its defaults on any track it changes nothing (flip bypass: no difference).
- [ ] Snare loop, Attack +8: the hits snap; the display's white line jumps up at each hit and the dots line up with them. Attack -8: the hits soften.
- [ ] Sustain -8, Length 300 ms on a roomy drum loop: the room shrinks; Contour Sharp, Medium, Smooth change how it lets go; the noise between hits doesn't rise with Sustain +8.
- [ ] Pump 60 %: the level dips just after each hit.
- [ ] A quiet and a loud take of the same part shape alike.
- [ ] Detector Sidechain with a kick on pins 3/4 shaping a pad: the pad's attack follows the kick. Unroute it: the red "No sidechain signal" note appears.
- [ ] EDIT > Lookahead 5 ms: REAPER's PDC follows, and the dry fader stays lined up (Wet and Dry together don't comb). Clip output with Oversampling 4x: latency rises while ticked and falls when unticked.
- [ ] Listen to change plays only the difference, and turns off when the window closes.
- [ ] Every preset loads; Save, reopen: the settings come back.
- [ ] Render offline twice: the renders match.

## Phase 6 round 2 (v1.7.6)

- [ ] A project saved with v1.7.5 opens and sounds as before (same renders); a new Soul TS gets revision 2.
- [ ] A tom and a snare with room, Sustain -8 and -12 dB, Length 60, 180 and 300 ms: the tail falls smoothly, never swells back; Room tame keeps the room lower all the way down.
- [ ] A pad fading in after a tom, Sustain -12: the pad comes back to full level about a Length after it stops growing.
- [ ] A bass DI and a 25 Hz sine with Attack +12, Sensitivity 100 %, Dead band 0: no fuzz on the low notes.
- [ ] Clip output on, Oversampling 2x and 4x, Wet and Dry both 0 dB on cymbals: no dull top (no comb), as with Clip off.
- [ ] EDIT shows Focus left of Lowpass and Clip curve as a fourth row, as in mockup 92; the note's last line explains both; nothing overlaps.
- [ ] A kick and bass loop, Attack +12, Focus Off, 120 and 200 Hz: the click rises the same, the bass under it stays put from 120 Hz up. Moving Focus while playing doesn't click.
- [ ] A snare at Attack +12 with Clip output: Clip curve Standard against Soft; Soft is a little rounder on the loudest hits.
