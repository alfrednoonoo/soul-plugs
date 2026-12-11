#include "HarmonyEditor.h"

#include <fancy/plugin/ParamFormat.h>

#include <algorithm>
#include <cmath>

using namespace fancy::ui;

namespace
{
// reference/phase5/78__harmony_mockup.png (design/phase5-mockup-src/harmony.html) at 100 %.
constexpr int baseWidth = 760;
constexpr int bodyHeight = 472;
constexpr int baseHeight = ShellEditor::headerHeight + bodyHeight;
constexpr int rightColumnX = 656;
constexpr int leftX = 13, contentRight = 646;
constexpr int rowY = 10, rowHeight = 26;
constexpr int displayY = 44, displayHeight = 130;
constexpr int cardHeight = 116, cardTitleHeight = 24;
constexpr int voiceRowY = 182, controlRowY = 306;
constexpr int voiceCardWidth = 197;
constexpr int voiceCardX[] { leftX, leftX + voiceCardWidth + 8, leftX + 2 * (voiceCardWidth + 8) };
constexpr int voiceCardWidths[] { voiceCardWidth, voiceCardWidth, contentRight - (leftX + 2 * (voiceCardWidth + 8)) };
constexpr int characterX = leftX, characterWidth = 244;
constexpr int detectX = characterX + characterWidth + 8, detectWidth = 150;
constexpr int toneX = detectX + detectWidth + 8, toneWidth = contentRight - toneX;
constexpr int footerY = 440;
constexpr int faderTop = 26, faderHeight = 411;
constexpr float labelHeight = 12.0f;

constexpr OutMeter::Geometry outGeometry { 14.5f, 16.0f, 396.0f, 26.0f, 6.27f, 404.0f, false, true };

const juce::Colour indigo = colours::accentIndigo;

void setUpLabel (juce::Label& label, const juce::String& text, juce::Justification justification, float height = labelHeight,
                 juce::Colour colour = colours::textSecondary)
{
    label.setText (text, juce::dontSendNotification);
    label.setFont (font (Weight::regular, height));
    label.setColour (juce::Label::textColourId, colour);
    label.setJustificationType (justification);
    label.setBorderSize ({});
    label.setInterceptsMouseClicks (false, false);
}

// Knobs spread evenly over a card; never wider than their share, so neighbours don't overlap.
void cardKnobs (std::initializer_list<Knob*> knobs, int x, int width, int y)
{
    constexpr int knobHeight = 92;
    const auto spacing = (float) width / (float) knobs.size();
    const auto knobWidth = juce::jmin (76, (int) spacing);
    auto index = 0;

    for (auto* knob : knobs)
    {
        const auto centre = (float) x + spacing * ((float) index++ + 0.5f);
        knob->setBounds (juce::roundToInt (centre) - knobWidth / 2, y, knobWidth, knobHeight);
    }
}

void paintCardTitle (juce::Graphics& g, const char* text, int x, int y)
{
    g.setColour (colours::textSecondary);
    g.setFont (font (Weight::semiBold, 12.0f).withExtraKerningFactor (0.06f));
    g.drawText (text, x + 12, y + 4, 140, 20, juce::Justification::centredLeft, false);
}

juce::String centsText (double semitones)
{
    const auto note = juce::roundToInt (semitones);
    const auto cents = juce::roundToInt ((semitones - note) * 100.0);
    const auto sign = cents > 0 ? juce::String ("+") : cents < 0 ? juce::String::fromUTF8 ("\xe2\x88\x92") : juce::String();
    return HarmonyProcessor::noteName (note) + " " + sign + juce::String (std::abs (cents)) + " ct";
}
} // namespace

juce::Colour HarmonyEditor::voiceColour (int voice)
{
    static const juce::Colour shades[] { juce::Colour (0xff6f6cf2), juce::Colour (0xff9c9af6), juce::Colour (0xffc6c5fa) };
    return shades[juce::jlimit (0, 2, voice)];
}

// Panels ----------------------------------------------------------------------

void HarmonyEditor::Panels::paint (juce::Graphics& g)
{
    g.fillAll (colours::bgBody);
    g.setColour (colours::bgSection);
    g.fillRect (rightColumnX, 0, baseWidth - rightColumnX, bodyHeight);

    for (int v = 0; v < HarmonyDsp::numVoices; ++v)
        g.fillRoundedRectangle ((float) voiceCardX[v], (float) voiceRowY, (float) voiceCardWidths[v], (float) cardHeight, 6.0f);

    for (const auto& [x, width] : { std::pair { characterX, characterWidth }, std::pair { detectX, detectWidth }, std::pair { toneX, toneWidth } })
        g.fillRoundedRectangle ((float) x, (float) controlRowY, (float) width, (float) cardHeight, 6.0f);

    paintCardTitle (g, "CHARACTER", characterX, controlRowY);
    paintCardTitle (g, "DETECT", detectX, controlRowY);
    paintCardTitle (g, "TONE", toneX, controlRowY);
}

// Roll ------------------------------------------------------------------------

HarmonyEditor::Roll::Roll (HarmonyProcessor& processor)
    : harmony (processor)
{
    setTooltip ("The last 4 s: the pitch you sing in grey, and each voice's pitch in its colour. "
                "The lines across are the notes of the key's scale.");

    points.assign ((size_t) capacity, HarmonyDsp::DisplayPoint {});
    incoming.resize ((size_t) capacity);
}

void HarmonyEditor::Roll::update()
{
    if (frozen)
        return;

    const auto count = harmony.getDsp().popDisplay (incoming.data(), (int) incoming.size());

    for (int i = 0; i < count; ++i)
    {
        points[(size_t) writeIndex] = incoming[(size_t) i];
        writeIndex = (writeIndex + 1) % capacity;
    }

    if (count > 0)
        repaint();
}

void HarmonyEditor::Roll::showPoints (std::vector<HarmonyDsp::DisplayPoint> newPoints)
{
    frozen = true;
    points = std::move (newPoints);
    points.resize ((size_t) capacity);
    writeIndex = 0;
    repaint();
}

void HarmonyEditor::Roll::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour (colours::bgWell);
    g.fillRoundedRectangle (bounds, 6.0f);

    const auto targets = harmony.readTargets();
    constexpr float left = 40.0f, top = 22.0f;
    const auto right = bounds.getWidth() - 10.0f, bottom = bounds.getHeight() - 10.0f;

    // Two and a half octaves, re-centred when the sung line leaves them.
    const HarmonyDsp::DisplayPoint* newest = nullptr;

    for (int i = 0; i < capacity; ++i)
    {
        const auto& point = points[(size_t) ((writeIndex - 1 - i + capacity) % capacity)];

        if (point.voiced)
        {
            newest = &point;
            break;
        }
    }

    if (newest != nullptr && std::abs ((double) newest->sung - centre) > 12.0)
        centre = std::round ((double) newest->sung);

    const auto low = centre - 15.0, high = centre + 15.0;
    const auto yFor = [=] (double semitones) { return (float) (bottom - (bottom - top) * (semitones - low) / (high - low)); };

    // The key's notes lit; every semitone dimly in MIDI and Fixed modes.
    const auto& steps = HarmonyDsp::scaleSteps (targets.scale);
    g.setFont (font (Weight::regular, 9.0f));

    for (auto m = (int) std::ceil (low); m <= (int) std::floor (high); ++m)
    {
        const auto pitchClass = ((m - targets.key) % 12 + 12) % 12;
        const auto inScale = std::find (steps.begin(), steps.end(), pitchClass) != steps.end();

        if (targets.mode == HarmonyDsp::scaleMode && ! inScale)
            continue;

        const auto y = yFor (m);
        g.setColour (pitchClass == 0 ? juce::Colour (0xff3a3a3a) : (inScale && targets.mode == HarmonyDsp::scaleMode ? juce::Colour (0xff242424) : juce::Colour (0xff1e1e1e)));
        g.fillRect (left, y, right - left, 1.0f);

        if (pitchClass == 0)
        {
            g.setColour (colours::textSecondary);
            g.drawText (HarmonyProcessor::noteName (m), juce::Rectangle<float> (0.0f, y - 6.0f, left - 6.0f, 12.0f), juce::Justification::centredRight, false);
        }
    }

    // The traces: voices first, then the sung pitch on top.
    const auto width = right - left;
    const auto xFor = [=] (int i) { return left + width * (float) i / (float) (capacity - 1); };

    const auto strokeTrace = [&] (auto valueOf, auto shownOf, juce::Colour colour)
    {
        juce::Path path;
        auto drawing = false;

        for (int i = 0; i < capacity; ++i)
        {
            const auto& point = points[(size_t) ((writeIndex + i) % capacity)];

            if (! shownOf (point))
            {
                drawing = false;
                continue;
            }

            const auto x = xFor (i), y = juce::jlimit (top, bottom, yFor ((double) valueOf (point)));

            if (drawing)
                path.lineTo (x, y);
            else
                path.startNewSubPath (x, y);

            drawing = true;
        }

        g.setColour (colour);
        g.strokePath (path, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };

    for (int v = HarmonyDsp::numVoices - 1; v >= 0; --v)
        strokeTrace ([v] (const HarmonyDsp::DisplayPoint& p) { return p.voices[(size_t) v]; },
                     [v] (const HarmonyDsp::DisplayPoint& p) { return p.voiced && p.active[(size_t) v]; }, voiceColour (v));

    strokeTrace ([] (const HarmonyDsp::DisplayPoint& p) { return p.sung; }, [] (const HarmonyDsp::DisplayPoint& p) { return p.voiced; },
                 colours::textSecondary);

    // Captions.
    static const char* const scaleNames[] { "major", "natural minor", "harmonic minor", "melodic minor", "dorian", "mixolydian",
                                            "major pentatonic", "minor pentatonic" };
    const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
    const auto modeText = targets.mode == HarmonyDsp::midiMode ? juce::String ("MIDI")
                        : targets.mode == HarmonyDsp::fixedMode ? juce::String ("fixed intervals")
                                                                : "key " + HarmonyProcessor::pitchClassName (targets.key) + " " + scaleNames[juce::jlimit (0, 7, targets.scale)];

    g.setFont (font (Weight::regular, 10.0f));
    g.setColour (colours::textSecondary);
    g.drawText ("the last 4 s: sung (grey) and the three voices" + dot + modeText, juce::Rectangle<float> (8.0f, 4.0f, width * 0.65f, 14.0f),
                juce::Justification::centredLeft, false);

    if (newest != nullptr && points[(size_t) ((writeIndex - 1 + capacity) % capacity)].voiced)
    {
        const auto& now = points[(size_t) ((writeIndex - 1 + capacity) % capacity)];
        juce::AttributedString caption;
        const auto captionFont = font (Weight::regular, 10.0f);
        caption.append ("sung ", captionFont, colours::textSecondary);
        caption.append (centsText ((double) now.sung), captionFont, colours::textPrimary);
        caption.append (dot + "voices", captionFont, colours::textSecondary);

        for (int v = 0; v < HarmonyDsp::numVoices; ++v)
            if (now.active[(size_t) v])
                caption.append (" " + HarmonyProcessor::noteName (juce::roundToInt (now.voices[(size_t) v])), captionFont, voiceColour (v));

        caption.setJustification (juce::Justification::centredRight);
        caption.draw (g, juce::Rectangle<float> (right - 300.0f, 4.0f, 300.0f, 14.0f));
    }
}

// VoiceCard -------------------------------------------------------------------

HarmonyEditor::VoiceCard::VoiceCard (HarmonyEditor& editor, int voice)
    : onBox (editor.parameter (HarmonyProcessor::voiceId (voice, "On")), juce::String (HarmonyProcessor::voiceNames[voice]).toUpperCase(), voiceColour (voice)),
      stepsKnob (editor.parameter (HarmonyProcessor::voiceId (voice, "Steps")), "Interval", voiceColour (voice), Knob::tightStyle, true),
      semisKnob (editor.parameter (HarmonyProcessor::voiceId (voice, "Semis")), "Interval", voiceColour (voice), Knob::tightStyle, true),
      octaveKnob (editor.parameter (HarmonyProcessor::voiceId (voice, "Oct")), "Octave", voiceColour (voice), Knob::tightStyle, true),
      levelKnob (editor.parameter (HarmonyProcessor::voiceId (voice, "Level")), "Level", voiceColour (voice), Knob::tightStyle),
      panKnob (editor.parameter (HarmonyProcessor::voiceId (voice, "Pan")), "Pan", voiceColour (voice), Knob::tightStyle, true)
{
}

// HarmonyEditor ---------------------------------------------------------------

HarmonyEditor::HarmonyEditor (HarmonyProcessor& processor)
    : ShellEditor (processor, baseWidth, baseHeight, HeaderStyle::full),
      modeSegments (parameter ("mode"), indigo, colours::textPrimary),
      keyDropdown (parameter ("key")),
      scaleDropdown (parameter ("scale")),
      roll (processor),
      formantKnob (parameter ("formant"), "Formant", indigo, Knob::tightStyle, true),
      humanizeKnob (parameter ("humanize"), "Humanize", indigo, Knob::tightStyle),
      glideKnob (parameter ("glide"), "Glide", indigo, Knob::tightStyle),
      vibratoKnob (parameter ("vibrato"), "Vibrato", indigo, Knob::tightStyle),
      sensitivityKnob (parameter ("sensitivity"), "Sensitivity", indigo, Knob::tightStyle),
      breathsKnob (parameter ("breaths"), "Breaths", indigo, Knob::tightStyle),
      lowCutKnob (parameter ("lowCut"), "Low cut", colours::uiBlue, Knob::tightStyle),
      highCutKnob (parameter ("highCut"), "High cut", colours::uiBlue, Knob::tightStyle),
      keepFormantsCheckbox (parameter ("keepFormants"), "Keep formants", indigo),
      snapCheckbox (parameter ("snapLead"), "Snap lead to scale", indigo),
      listenCheckbox (getFancyProcessor(), "Listen to voices", indigo),
      editLink (indigo),
      outMeter (outGeometry),
      wetFader (parameter ("wet"), colours::uiTeal),
      dryFader (parameter ("dry"), colours::uiTeal),
      rangeDropdown (parameter ("range")),
      inputDropdown (parameter ("input")),
      channelDropdown (parameter ("midiChannel")),
      qualityDropdown (parameter ("quality")),
      lagKnob (parameter ("lag"), "Lag", indigo, Knob::smallStyle),
      vibRateKnob (parameter ("vibRate"), "Vib. rate", indigo, Knob::smallStyle),
      outputKnob (parameter ("output"), "Output", colours::uiTeal, Knob::smallStyle, true),
      sopranoFormantKnob (parameter ("sopFormant"), "Soprano", indigo, Knob::smallStyle, true),
      altoFormantKnob (parameter ("altoFormant"), "Alto", indigo, Knob::smallStyle, true),
      tenorFormantKnob (parameter ("tenFormant"), "Tenor", indigo, Knob::smallStyle, true),
      followVibratoKnob (parameter ("followVibrato"), "Follow vibrato", indigo, Knob::smallStyle)
{
    auto& body = getBody();

    setShortHeaderLabels (true);
    setPresetDropdownWidth (120);

    panels.setInterceptsMouseClicks (false, false);
    panels.setBounds (0, 0, baseWidth, bodyHeight);
    body.addAndMakeVisible (panels);

    // The top row.
    setUpLabel (modeLabel, "Harmony from", juce::Justification::centredLeft);
    modeLabel.setBounds (leftX + 2, rowY, 84, rowHeight);
    modeSegments.setBounds (100, rowY + 1, 170, 24);
    modeSegments.setTextHeight (labelHeight);
    modeSegments.setTooltip ("Scale: each voice sings an interval in the key and scale, so a third above is major or minor as the key wants. "
                             "MIDI: the voices sing the notes you hold on a MIDI keyboard or in a MIDI item. "
                             "Fixed: each voice keeps a fixed number of semitones from you.");

    setUpLabel (keyLabel, "Key", juce::Justification::centredLeft);
    keyLabel.setBounds (290, rowY, 30, rowHeight);
    keyDropdown.setBounds (322, rowY + 2, 56, 22);
    scaleDropdown.setBounds (386, rowY + 2, 150, 22);

    for (auto* dropdown : { &keyDropdown, &scaleDropdown })
        dropdown->setTextHeight (labelHeight);

    keyDropdown.setTooltip ("The song's key, for Scale mode's intervals and Snap lead to scale.");
    scaleDropdown.setTooltip ("The scale the voices keep to in Scale mode.");

    // From just after the Scale dropdown, so the caption never runs onto its chevron (as "MIDI: …"
    // did, right-aligned in a 150 px box). The lit MIDI segment already names the mode.
    setUpLabel (midiCaption, {}, juce::Justification::centredRight);
    midiCaption.setBounds (scaleDropdown.getRight() + 8, rowY, contentRight - scaleDropdown.getRight() - 8, rowHeight);

    roll.setBounds (leftX, displayY, contentRight - leftX, displayHeight);

    // The voice cards.
    for (int v = 0; v < HarmonyDsp::numVoices; ++v)
    {
        auto card = std::make_unique<VoiceCard> (*this, v);
        const auto x = voiceCardX[v], width = voiceCardWidths[v];

        card->onBox.setBounds (x + 10, voiceRowY + 5, 120, 18);
        card->onBox.setLabelHeight (12.0f);
        cardKnobs ({ &card->stepsKnob, &card->levelKnob, &card->panKnob }, x, width, voiceRowY + cardTitleHeight);
        card->semisKnob.setBounds (card->stepsKnob.getBounds());
        card->octaveKnob.setBounds (card->stepsKnob.getBounds());

        const juce::String name (HarmonyProcessor::voiceNames[v]);
        card->onBox.setTooltip ("Turns the " + name + " voice on or off.");
        card->stepsKnob.setTooltip ("How far the " + name + " voice is from you, in steps of the scale: a third, a sixth, an octave.");
        card->semisKnob.setTooltip ("How far the " + name + " voice is from you, in semitones (Fixed mode).");
        card->octaveKnob.setTooltip ("Moves the note the " + name + " voice takes from MIDI by whole octaves.");
        card->levelKnob.setTooltip ("The " + name + " voice's level.");
        card->panKnob.setTooltip ("Where the " + name + " voice sits between left and right.");

        for (juce::Component* item : std::initializer_list<juce::Component*> { &card->onBox, &card->levelKnob, &card->panKnob })
            body.addAndMakeVisible (item);

        for (juce::Component* item : std::initializer_list<juce::Component*> { &card->stepsKnob, &card->semisKnob, &card->octaveKnob })
            body.addChildComponent (item);

        cards.push_back (std::move (card));
    }

    // The control cards.
    cardKnobs ({ &formantKnob, &humanizeKnob, &glideKnob, &vibratoKnob }, characterX, characterWidth, controlRowY + cardTitleHeight);
    cardKnobs ({ &sensitivityKnob, &breathsKnob }, detectX, detectWidth, controlRowY + cardTitleHeight);
    cardKnobs ({ &lowCutKnob, &highCutKnob }, toneX, toneWidth, controlRowY + cardTitleHeight);

    formantKnob.setShowDefaultMark (true);
    formantKnob.setTooltip ("Moves the voices' vowel colour down or up: down for a deeper, bigger voice, up for a smaller, brighter one.");
    humanizeKnob.setTooltip ("Gives each voice its own small, slow drift in timing and tuning, as real singers have.");
    glideKnob.setTooltip ("How long the voices take to slide to a new note. 0 jumps.");
    vibratoKnob.setTooltip ("Adds a vibrato to the voices, a third of a cycle apart. Your own vibrato is always kept.");
    sensitivityKnob.setTooltip ("How readily a sound counts as a sung note. Raise it if the voices drop out on soft notes; "
                                "lower it if they sing on breaths and noise.");
    breathsKnob.setTooltip ("How loud breaths and consonants (s, t, f) are in the voices, where there's no note to shift.");
    lowCutKnob.setTooltip ("Takes lows out of the voices. Off at the bottom.");
    highCutKnob.setTooltip ("Takes highs out of the voices, for a softer blend. Off at the top.");

    // Footer.
    keepFormantsCheckbox.setBounds (leftX, footerY, 120, 20);
    snapCheckbox.setBounds (leftX + 130, footerY, 150, 20);
    listenCheckbox.setBounds (leftX + 290, footerY, 140, 20);
    editLink.setBounds (contentRight - 64, footerY - 2, 64, 24);

    for (auto* checkbox : { &keepFormantsCheckbox, &snapCheckbox })
        checkbox->setLabelHeight (labelHeight);

    listenCheckbox.setLabelHeight (labelHeight);

    keepFormantsCheckbox.setTooltip ("Keeps each voice's vowels where yours are, so a voice a fifth up doesn't sound like a cartoon. "
                                     "Off, the vowels move with the pitch.");
    snapCheckbox.setTooltip ("Gently tunes your own voice to the nearest note of the key's scale, keeping your vibrato. Scale mode only.");
    listenCheckbox.setTooltip ("Plays only the voices, without your own. Turns off when you close this window, and is never saved.");

    // Right column, as Chorus's, taller.
    outMeter.setBounds (rightColumnX - 6, 10, 46, 430);
    setUpLabel (wetLabel, "Wet", juce::Justification::centred, 14.0f, colours::textPrimary);
    setUpLabel (dryLabel, "Dry", juce::Justification::centred, 14.0f, colours::textPrimary);
    wetLabel.setBounds (690, 10, 33, 17);
    dryLabel.setBounds (723, 10, 33, 17);
    wetFader.setBounds (690, faderTop, 33, faderHeight);
    dryFader.setBounds (723, faderTop, 33, faderHeight);
    wetFader.setTooltip ("The voices' level.");
    dryFader.setTooltip ("Your own voice's level.");

    for (juce::Component* item : std::initializer_list<juce::Component*> {
             &modeLabel, &modeSegments, &keyLabel, &keyDropdown, &scaleDropdown, &midiCaption, &roll,
             &formantKnob, &humanizeKnob, &glideKnob, &vibratoKnob, &sensitivityKnob, &breathsKnob, &lowCutKnob, &highCutKnob,
             &keepFormantsCheckbox, &snapCheckbox, &listenCheckbox, &editLink,
             &outMeter, &wetLabel, &dryLabel, &wetFader, &dryFader })
        body.addAndMakeVisible (item);

    // EDIT drawer.
    drawer.setBounds (0, displayY - 4, rightColumnX, bodyHeight - displayY + 4);

    const std::pair<juce::Label*, const char*> rows[] {
        { &rangeLabel, "Lead voice range" }, { &inputLabel, "Input" }, { &channelLabel, "MIDI channel" }, { &qualityLabel, "Quality" }
    };
    juce::Component* controls[] { &rangeDropdown, &inputDropdown, &channelDropdown, &qualityDropdown };

    for (int i = 0; i < 4; ++i)
    {
        setUpLabel (*rows[i].first, rows[i].second, juce::Justification::centredLeft, 14.0f, colours::textPrimary);
        rows[i].first->setBounds (24, 56 + 38 * i, 150, 24);
        controls[i]->setBounds (180, 56 + 38 * i, 170, 24);
        drawer.addAndMakeVisible (rows[i].first);
        drawer.addAndMakeVisible (controls[i]);
    }

    lagKnob.setBounds (400, 52, 76, 99);
    vibRateKnob.setBounds (480, 52, 76, 99);
    outputKnob.setBounds (560, 52, 76, 99);

    setUpLabel (drawerNote, "Lead voice range: Low (from 60 Hz, 35 ms latency), Mid (from 80 Hz, 27 ms), High (from 150 Hz, 15 ms): "
                            "the lowest note the detector looks for sets the latency. Input: Mono sum, or Stereo (each side shifted on its own). "
                            "Quality: Normal, or High (finer pitch tracking, about twice the CPU). MIDI channel: the channel MIDI mode listens to. "
                            "Lag: how far each voice lags you, spread a little between voices. Vib. rate: the speed of Vibrato's added wobble; "
                            "the voices keep your own vibrato unless Follow vibrato is turned down.",
                juce::Justification::topLeft, 11.0f);
    drawerNote.setBounds (24, 218, 580, 80);

    rangeDropdown.setTooltip ("The lowest note you sing. Lower ranges find deep voices but delay the sound more.");
    inputDropdown.setTooltip ("Mono sum shifts one voice and pans it; Stereo shifts left and right on their own, and Pan is a balance.");
    channelDropdown.setTooltip ("The MIDI channel MIDI mode listens to. Any takes notes on every channel.");
    qualityDropdown.setTooltip ("High tracks pitch at the full sample rate: finer, at about twice the CPU.");
    lagKnob.setTooltip ("How far each voice starts after you: Soprano 0.8, Alto 1 and Tenor 1.2 times this. It adds no latency.");
    vibRateKnob.setTooltip ("The speed of the Vibrato knob's added vibrato.");

    // Phase 6 round 2 (mockup 87): VOICE FORMANTS, three knobs of Lag's size and colour, bipolar
    // about 0, and Follow vibrato under Lag.
    setUpLabel (voiceFormantsLabel, "VOICE FORMANTS", juce::Justification::centredLeft);
    voiceFormantsLabel.setFont (font (Weight::semiBold, 11.0f).withExtraKerningFactor (0.06f));
    voiceFormantsLabel.setBounds (24, 308, 200, 14);

    {
        int i = 0;

        for (auto* knob : { &sopranoFormantKnob, &altoFormantKnob, &tenorFormantKnob })
        {
            knob->setBounds (24 + 80 * i++, 326, 76, 99);
            knob->setShowDefaultMark (true);
            knob->setTooltip ("Moves this voice's formants up or down on top of Formant: brighter or darker, as a different singer would sound.");
        }
    }

    followVibratoKnob.setBounds (390, 326, 100, 99);
    followVibratoKnob.setTooltip ("How much of your own vibrato and scoops the voices copy. Lower it for straighter voices, and add their own with Vibrato.");

    for (juce::Component* item : std::initializer_list<juce::Component*> { &lagKnob, &vibRateKnob, &outputKnob, &drawerNote, &voiceFormantsLabel,
                                                                           &sopranoFormantKnob, &altoFormantKnob, &tenorFormantKnob, &followVibratoKnob })
        drawer.addAndMakeVisible (item);

    body.addChildComponent (drawer);
    editLink.onClick = [this] { drawer.setVisible (! drawer.isVisible()); };

    updateLocks();
}

HarmonyEditor::~HarmonyEditor() = default;

HarmonyProcessor& HarmonyEditor::harmonyProcessor() noexcept
{
    return dynamic_cast<HarmonyProcessor&> (getFancyProcessor());
}

void HarmonyEditor::updateLocks()
{
    const auto targets = harmonyProcessor().readTargets();
    const auto mode = targets.mode;
    const auto scaleMode = mode == HarmonyDsp::scaleMode;

    // Each card's first knob shows the mode's own parameter.
    for (auto& card : cards)
    {
        card->stepsKnob.setVisible (scaleMode);
        card->semisKnob.setVisible (mode == HarmonyDsp::fixedMode);
        card->octaveKnob.setVisible (mode == HarmonyDsp::midiMode);

        const auto steps = juce::roundToInt (card->stepsKnob.getParameter().convertFrom0to1 (card->stepsKnob.getParameter().getValue()));
        card->stepsKnob.setValueTextOverride (HarmonyProcessor::stepsText (steps, targets.scale));
    }

    // Key and Scale only count in Scale mode; Snap lead to scale too.
    const auto hint = juce::String ("Only in Scale mode.");

    for (juce::Component* item : std::initializer_list<juce::Component*> { &keyDropdown, &scaleDropdown, &keyLabel })
        item->setAlpha (scaleMode ? 1.0f : 0.4f);

    keyDropdown.setLocked (! scaleMode, hint);
    scaleDropdown.setLocked (! scaleMode, hint);
    snapCheckbox.setLocked (! scaleMode, hint);
    snapCheckbox.setAlpha (scaleMode ? 1.0f : 0.4f);

    // MIDI mode: the held notes, lowest first.
    if (mode == HarmonyDsp::midiMode)
    {
        const auto held = previewHeld.value_or (harmonyProcessor().getDsp().getHeldAssignment());
        juce::StringArray names;

        for (int i = 0; i < 3; ++i)
            if (held[(size_t) i] >= 0 && (i == 0 || held[(size_t) i] != held[(size_t) i - 1]))
                names.add (HarmonyProcessor::noteName (held[(size_t) i]));

        midiCaption.setText (names.isEmpty() ? juce::String ("no note held") : names.joinIntoString (" ") + " held",
                             juce::dontSendNotification);
        midiCaption.setVisible (true);
    }
    else
    {
        midiCaption.setVisible (false);
    }

    if (mode != lastMode)
    {
        lastMode = mode;
        roll.repaint();
    }
}

void HarmonyEditor::onTick (float seconds)
{
    updateLocks();
    roll.update();
    outMeter.update (harmonyProcessor().outputMeter, seconds);
}

void HarmonyEditor::showPreview (bool drawerOpen)
{
    showPreview (drawerOpen, HarmonyDsp::scaleMode);
}

void HarmonyEditor::showModePreview (int mode)
{
    showPreview (false, mode);
}

void HarmonyEditor::showPreview (bool drawerOpen, int mode)
{
    stopUpdates();

    // The mockup's key, A natural minor; everything else at its defaults.
    for (const auto& [id, value] : { std::pair { "key", 9.0f }, std::pair { "scale", 1.0f }, std::pair { "mode", (float) mode } })
    {
        auto& p = parameter (id);
        p.setValueNotifyingHost (p.convertTo0to1 (value));
    }

    // MIDI mode: A3 C4 E4 held, so Tenor A3, Alto C4, Soprano E4 (mockup 78, panel 2).
    const std::array<int, HarmonyDsp::numVoices> held { 57, 60, 64 };
    previewHeld.reset();

    if (mode == HarmonyDsp::midiMode)
        previewHeld = held;

    const auto targets = harmonyProcessor().readTargets();

    // The mockup's lead: C4 D4 E4 C4 B3 A3 with a little drift, each note followed by a breath.
    HarmonyDsp::ScaleChooser chooser;
    chooser.setScale (targets.key, targets.scale);

    const int lead[] { 60, 62, 64, 60, 59, 57 };
    constexpr int points = 2000, perNote = points / 6, gap = 40;
    std::vector<HarmonyDsp::DisplayPoint> history;

    for (int i = 0; i < points; ++i)
    {
        HarmonyDsp::DisplayPoint point;
        const auto note = i / perNote, within = i % perNote;
        point.voiced = note < 6 && within < perNote - gap;

        if (point.voiced)
        {
            const auto drift = 0.12 * std::sin ((double) i * 0.05 + note) + (within < 30 ? (within - 30) / 100.0 : 0.0);
            point.sung = (float) (lead[note] + drift);
            chooser.reset();
            const auto index = chooser.note (lead[note]);

            for (int v = 0; v < HarmonyDsp::numVoices; ++v)
            {
                const auto vi = (size_t) v;
                double voice;

                if (mode == HarmonyDsp::midiMode)
                    voice = held[(size_t) (HarmonyDsp::numVoices - 1 - v)] + 12 * targets.octaves[vi];   // Soprano takes the top note
                else if (mode == HarmonyDsp::fixedMode)
                    voice = lead[note] + targets.semis[vi];
                else
                    voice = chooser.notes[(size_t) juce::jlimit (0, chooser.count - 1, index + targets.steps[vi])];

                point.voices[vi] = (float) (voice + drift);
                point.active[vi] = true;
            }
        }

        history.push_back (point);
    }

    // The newest point is voiced, so the caption shows the last note.
    history.back() = history[(size_t) (5 * perNote + 10)];

    roll.showPoints (std::move (history));
    outMeter.show (-8.2f, -8.0f);
    updateLocks();

    drawer.setVisible (drawerOpen);
}

juce::Colour HarmonyEditor::getAccentColour()
{
    return indigo;
}

std::vector<ShellEditor::PopupOpener> HarmonyEditor::getPopupOpeners()
{
    auto openers = ShellEditor::getPopupOpeners();
    openers.push_back ({ "dropdown-scale", [this] { scaleDropdown.click(); } });
    openers.push_back ({ "dropdown-range", [this] { drawer.setVisible (true); rangeDropdown.click(); } });
    openers.push_back ({ "tooltip-listen", [this] { showTip (listenCheckbox, listenCheckbox.getTooltip()); } });
    openers.push_back ({ "value-formant", [this] { formantKnob.openValueEditor(); } });
    return openers;
}
