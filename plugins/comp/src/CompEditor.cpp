#include "CompEditor.h"

using namespace fancy::ui;

namespace
{
// Figma Reacomp frame without its host title bar, widened by the GR panel.
constexpr int baseWidth = 934;

// Phase 4 Wave 2: Host sync's small Shape knob, 66 tall with its label and value.
constexpr fancy::ui::Knob::Style syncKnobStyle { 32.0f, 27.0f, 3.0f, 9.0f, 7.0f, 13.0f, 3.0f, 2.0f, 16.0f, 11.0f, false, true };
// Phase 4 Wave 3 (docs/comp.md, "History on the main page"; mockup 77 C1): the HISTORY card
// over smaller knobs, and the window 200 px taller.
constexpr int historyGrow = 200;
constexpr int baseHeight = 527 + historyGrow;
constexpr int bodyHeight = baseHeight - ShellEditor::headerHeight;

constexpr int gridLeft = 212;
constexpr int gridWidth = 524;
constexpr int rowTop = 50;
constexpr int rowHeight = 374 + historyGrow;
constexpr int cardGap = 4;

// The HISTORY card, then the Ratio to Release card, then the two lower cards, 4 px apart.
constexpr int historyBottom = 370;
constexpr int knobCardY = historyBottom + cardGap, knobCardHeight = 128;
constexpr int lowerCardY = knobCardY + knobCardHeight + cardGap, lowerCardHeight = rowTop + rowHeight - lowerCardY;
constexpr int graphX = gridLeft + 12, graphY = rowTop + 36, graphWidth = 500, graphBottomMargin = 8;

// Decision 3 A: the drawer keeps its 374 px pages and opens over the lower part of the centre
// column; the HISTORY card shortens to what's above it.
constexpr int drawerHeight = 374;
constexpr int drawerY = rowTop + rowHeight - drawerHeight;
constexpr int historyBottomWithDrawer = drawerY - cardGap;

// The meters and faders lengthen with the window, over the same dB ranges as before.
constexpr fancy::ui::OutMeter::Geometry outGeometry { 32.5f, 25.0f, 395.0f + historyGrow, 60.07f,
                                                      5.545f * (395.0f + historyGrow - 60.07f) / (395.0f - 60.07f), 403.0f + historyGrow, true, true };
constexpr fancy::ui::GainReductionMeter::Geometry gainGeometry { 44.0f, 25.0f, 270.0f + historyGrow, false, "GR" };

fancy::ui::ThresholdMeter::Style thresholdStyle()
{
    fancy::ui::ThresholdMeter::Style style;
    style.wellHeight += (float) historyGrow;
    return style;
}

// The eight main-page knobs: the shared small knob, 90 x 99 with its label and value.
constexpr int knobWidth = 90, knobHeight = 99;

juce::Rectangle<int> knobAt (float centreX, int top)
{
    return { juce::roundToInt (centreX) - knobWidth / 2, top, knobWidth, knobHeight };
}

void setValue (juce::RangedAudioParameter& parameter, float value)
{
    parameter.setValueNotifyingHost (parameter.convertTo0to1 (value));
}

void styleLabel (juce::Label& label, const juce::String& text, juce::Colour colour, juce::Justification justification)
{
    label.setText (text, juce::dontSendNotification);
    label.setFont (font (Weight::regular, 14.0f));
    label.setColour (juce::Label::textColourId, colour);
    label.setJustificationType (justification);
    label.setBorderSize ({});
}
} // namespace

void CompEditor::Panels::paint (juce::Graphics& g)
{
    g.fillAll (colours::bgSection);

    g.setColour (colours::bgBody);
    g.fillRect (0, rowTop, 108, rowHeight);
    g.fillRect (112, rowTop, 96, rowHeight);

    // Phase 4 Wave 3: the HISTORY card, then the knob cards.
    g.fillRect (gridLeft, rowTop, gridWidth, historyCardBottom - rowTop);
    g.fillRect (gridLeft, knobCardY, gridWidth, knobCardHeight);
    g.fillRect (gridLeft, lowerCardY, 260, lowerCardHeight);
    g.fillRect (476, lowerCardY, 260, lowerCardHeight);
}

CompEditor::CompEditor (CompProcessor& processor)
    : ShellEditor (processor, baseWidth, baseHeight, HeaderStyle::full),
      detectorDropdown (parameter ("detector")),
      editLink (colours::uiTeal),
      thresholdMeter (parameter ("threshold"), thresholdStyle()),
      gainReductionMeter (gainGeometry),
      ratioKnob (parameter ("ratio"), "Ratio", colours::uiTeal, Knob::smallStyle),
      kneeKnob (parameter ("knee"), "Knee", colours::uiTeal, Knob::smallStyle),
      attackKnob (parameter ("attack"), "Attack", colours::uiTeal, Knob::smallStyle),
      releaseKnob (parameter ("release"), "Release", colours::uiTeal, Knob::smallStyle),
      weirdCheckbox (parameter ("weird"), "Weird", colours::uiTealBright),
      classicCheckbox (parameter ("classic"), "Classic", colours::uiTealBright),
      autoCheckbox (parameter ("auto"), "Auto", colours::uiTealBright),
      preCompKnob (parameter ("precomp"), "Pre-comp", colours::accentGreen, Knob::smallStyle),
      rmsKnob (parameter ("rms"), "RMS size", colours::accentGreen, Knob::smallStyle),
      lowpassKnob (parameter ("lowpass"), "Lowpass", colours::uiBlue, Knob::smallStyle),
      highpassKnob (parameter ("highpass"), "Highpass", colours::uiBlue, Knob::smallStyle),
      linkCheckbox (parameter ("link"), "Link channels"),
      makeupCheckbox (parameter ("makeup"), "Auto make-up"),
      previewCheckbox (getFancyProcessor(), "Preview filter"),
      removedCheckbox (getFancyProcessor(), "Listen to removed", colours::uiTeal, 1),
      limitCheckbox (parameter ("limit"), "Limit output"),
      outMeter (outGeometry),
      wetFader (parameter ("wet"), colours::uiTeal),
      dryFader (parameter ("dry"), colours::uiTeal),
      oversamplingDropdown (parameter ("oversampling")),
      phaseDropdown (parameter ("osPhase")),
      releaseCurveDropdown (parameter ("releaseCurve")),
      feedbackCheckbox (parameter ("feedback"), "Feedback detection"),
      attack90Checkbox (parameter ("attack90"), "Attack = 90 % rise"),
      opticalCheckbox (parameter ("optical"), "Optical"),
      linkAmountKnob (parameter ("linkAmount"), "Link amount", colours::uiTeal, Knob::smallStyle),
      drawerOutputKnob (parameter ("output"), "Output", colours::uiTeal, Knob::smallStyle),
      detectorCurve (makeParameters()),
      highSlopeDropdown (parameter ("hpSlope")),
      lowSlopeDropdown (parameter ("lpSlope")),
      autoThresholdCheckbox (parameter ("autoThr"), "Auto threshold"),
      typeSegments (parameter ("charType"), colours::uiTeal, colours::bgWell),
      positionSegments (parameter ("charPos"), colours::uiTeal, colours::bgWell),
      driveKnob (parameter ("charDrive"), "Drive", colours::uiTeal, Knob::mediumStyle),
      followKnob (parameter ("charFollow"), "Follow GR", colours::uiTeal, Knob::mediumStyle),
      characterCurve (makeParameters()),
      upwardCheckbox (parameter ("up"), "Upward", colours::accentGreen),
      upThresholdKnob (parameter ("upThr"), "Up thresh", colours::accentGreen, Knob::tightStyle),
      upRatioKnob (parameter ("upRatio"), "Up ratio", colours::accentGreen, Knob::tightStyle),
      maxLiftKnob (parameter ("upLift"), "Max lift", colours::accentGreen, Knob::tightStyle),
      floorKnob (parameter ("upFloor"), "Floor", colours::accentGreen, Knob::tightStyle),
      upwardCurve (makeParameters()),
      holdKnob (parameter ("hold"), "Hold", colours::uiTeal, Knob::smallStyle),
      rangeKnob (parameter ("range"), "Range", colours::uiTeal, Knob::smallStyle),
      linkModeDropdown (parameter ("linkMode")),
      syncRateDropdown (parameter ("syncRate")),
      syncShapeKnob (parameter ("syncShape"), "Shape", colours::uiTeal, syncKnobStyle),
      zoomSwitch (juce::StringArray { "1.5 s", "3 s", "6 s", "12 s" }),
      gridCheckbox ("Grid"),
      historyBuffer ((size_t) fancy::dsp::LevelHistoryRecorder::capacity)
{
    auto& body = getBody();

    panels.setInterceptsMouseClicks (false, false);
    panels.setBounds (body.getLocalBounds());
    body.addAndMakeVisible (panels);

    styleLabel (detectorLabel, "Detector input", colours::textPrimary, juce::Justification::centredLeft);
    styleLabel (wetLabel, "Wet", colours::textSecondary, juce::Justification::centred);
    styleLabel (dryLabel, "Dry", colours::textSecondary, juce::Justification::centred);

    detectorLabel.setBounds (24, 13, 100, 24);
    detectorDropdown.setBounds (129, 13, 131, 24);
    editLink.setBounds (656, 13, 64, 24);

    thresholdMeter.setBounds (0, 74, 108, 326 + historyGrow);
    gainReductionMeter.setBounds (112, 74, 96, 326 + historyGrow);

    // Phase 4 Wave 3 (mockup 77 C1): four small knobs across their card, the checkboxes under
    // Knee, Attack and Release.
    {
        const auto column = [] (int index) { return (float) gridLeft + (float) gridWidth / 4.0f * ((float) index + 0.5f); };
        const auto knobTop = knobCardY + 4, checkTop = knobTop + knobHeight + 1;

        ratioKnob.setBounds (knobAt (column (0), knobTop));
        kneeKnob.setBounds (knobAt (column (1), knobTop));
        attackKnob.setBounds (knobAt (column (2), knobTop));
        releaseKnob.setBounds (knobAt (column (3), knobTop));
        weirdCheckbox.setBounds (juce::roundToInt (column (1)) - 35, checkTop, 70, 20);
        classicCheckbox.setBounds (juce::roundToInt (column (2)) - 38, checkTop, 76, 20);
        autoCheckbox.setBounds (juce::roundToInt (column (3)) - 30, checkTop, 60, 20);
    }

    attackKnob.setShowDefaultMark (true);
    releaseKnob.setShowDefaultMark (true);
    rmsKnob.setShowDefaultMark (true);

    {
        const auto knobTop = lowerCardY + (lowerCardHeight - knobHeight) / 2;

        preCompKnob.setBounds (knobAt (277.0f, knobTop));
        rmsKnob.setBounds (knobAt (407.0f, knobTop));
        lowpassKnob.setBounds (knobAt (541.0f, knobTop));
        highpassKnob.setBounds (knobAt (671.0f, knobTop));
    }

    // Phase 4 Wave 1: five, spaced evenly by their measured widths (mockup, section 1).
    constexpr int footerY = 440 + historyGrow;
    linkCheckbox.setBounds (24, footerY, 125, 20);
    makeupCheckbox.setBounds (167, footerY, 128, 20);
    previewCheckbox.setBounds (314, footerY, 121, 20);
    previewCheckbox.setTooltip ("Listen to what the detector hears, through Lowpass and Highpass. Turns off when you close this window, and is never saved.");
    removedCheckbox.setBounds (453, footerY, 153, 20);
    removedCheckbox.setTooltip ("Listen to what the compression takes off, before make-up. Turns off when you close this window, and is never saved.");
    limitCheckbox.setBounds (624, footerY, 113, 20);

    outMeter.setBounds (750, 24, 70, 426 + historyGrow);
    wetLabel.setBounds (820, 24, 44, 17);
    dryLabel.setBounds (866, 24, 44, 17);
    wetFader.setBounds (820, 49, 44, 401 + historyGrow);
    dryFader.setBounds (866, 49, 44, 401 + historyGrow);

    for (juce::Component* item : std::initializer_list<juce::Component*> {
             &detectorLabel, &detectorDropdown, &editLink, &thresholdMeter, &gainReductionMeter,
             &ratioKnob, &kneeKnob, &attackKnob, &releaseKnob, &weirdCheckbox, &classicCheckbox, &autoCheckbox,
             &preCompKnob, &rmsKnob, &lowpassKnob, &highpassKnob,
             &linkCheckbox, &makeupCheckbox, &previewCheckbox, &removedCheckbox, &limitCheckbox,
             &outMeter, &wetLabel, &dryLabel, &wetFader, &dryFader })
        body.addAndMakeVisible (item);

    styleLabel (oversamplingLabel, "Oversampling", colours::textPrimary, juce::Justification::centredLeft);
    styleLabel (phaseLabel, "Oversampling filter", colours::textPrimary, juce::Justification::centredLeft);
    styleLabel (releaseCurveLabel, "Release curve", colours::textPrimary, juce::Justification::centredLeft);

    drawer.setBounds (gridLeft, drawerY, gridWidth, drawerHeight); // Phase 4 Wave 3, decision 3 A

    oversamplingLabel.setBounds (24, 60, 130, 24);
    oversamplingDropdown.setBounds (160, 60, 110, 24);
    phaseLabel.setBounds (24, 96, 130, 24);
    phaseDropdown.setBounds (160, 96, 110, 24);
    releaseCurveLabel.setBounds (24, 132, 130, 24);
    releaseCurveDropdown.setBounds (160, 132, 110, 24);
    feedbackCheckbox.setBounds (24, 180, 200, 20);
    attack90Checkbox.setBounds (24, 212, 200, 20);

    // Phase 4 Wave 2 (reference/phase4/46__comp_w2_optical_mockup.png): Optical, under Attack = 90 %.
    // Its note shows while Host sync's group (below it) doesn't.
    opticalCheckbox.setBounds (24, 244, 200, 20);
    opticalCheckbox.setTooltip ("An optical cell's ballistics: attack slows as it closes in, release has a fast and a slow stage, "
                                "and a long squash recovers slowly. Attack is the time at about 12 dB over. Classic and Auto release don't apply.");
    opticalNote.setText ("Attack slows as it closes in, release has a fast and a slow stage, and a long squash recovers slowly. "
                         "Classic and Auto release don't apply while it's on.", juce::dontSendNotification);
    opticalNote.setFont (font (Weight::regular, 11.0f));
    opticalNote.setColour (juce::Label::textColourId, colours::textSecondary);
    opticalNote.setJustificationType (juce::Justification::topLeft);
    opticalNote.setBorderSize ({});
    opticalNote.setBounds (46, 268, 236, 64);
    drawer.addChildComponent (opticalNote);
    linkAmountKnob.setBounds (306, 60, 90, 99);
    drawerOutputKnob.setBounds (412, 60, 90, 99);

    // Phase 3 Q2.5: the view switch in the drawer's title row, after "EDIT".
    drawerTabs.setBounds (82, 12, 280, 24); // four tabs at their old width (Phase 4 Wave 3)
    drawerTabs.onChange = [this] (int tab) { showTab (tab); };
    drawer.addAndMakeVisible (drawerTabs);

    // Detector tab.
    detectorCurve.setBounds (24, 52, 476, 104);

    const auto groupLabel = [] (juce::Label& label, const juce::String& text)
    {
        styleLabel (label, text.toUpperCase(), colours::textSecondary, juce::Justification::centredLeft);
        label.setFont (font (Weight::semiBold, 11.0f).withExtraKerningFactor (0.06f));
    };

    // Phase 4 Wave 2 (mockup 55, section 1): the selected band under the curve, the cut slopes
    // to its right. Drawer coordinates, measured from the mockup.
    groupLabel (bandCaption, "Band 1");
    groupLabel (slopesCaption, "Cut slopes");
    bandCaption.setBounds (30, 165, 120, 14);
    slopesCaption.setBounds (360, 165, 140, 14);

    styleLabel (bandTypeLabel, "Type", colours::textPrimary, juce::Justification::centredLeft);
    bandTypeLabel.setFont (font (Weight::regular, 12.0f));
    bandTypeLabel.setBounds (30, 181, 60, 16);

    styleLabel (highSlopeLabel, "Highpass", colours::textSecondary, juce::Justification::centredLeft);
    styleLabel (lowSlopeLabel, "Lowpass", colours::textSecondary, juce::Justification::centredLeft);
    highSlopeLabel.setFont (font (Weight::regular, 12.0f));
    lowSlopeLabel.setFont (font (Weight::regular, 12.0f));
    highSlopeLabel.setBounds (360, 182, 60, 22);
    lowSlopeLabel.setBounds (360, 216, 60, 22);
    highSlopeDropdown.setBounds (422, 182, 78, 22);
    lowSlopeDropdown.setBounds (422, 216, 78, 22);
    highSlopeDropdown.setTextHeight (12.0f);
    lowSlopeDropdown.setTextHeight (12.0f);
    highSlopeDropdown.setTooltip ("The main window's Highpass slope, in dB per octave. Only the detector hears it.");
    lowSlopeDropdown.setTooltip ("The main window's Lowpass slope, in dB per octave. Only the detector hears it.");

    for (int b = 0; b < CompDsp::numDetectorBands; ++b)
    {
        const auto& ids = CompProcessor::bandIds (b);

        bandTypeDropdowns[(size_t) b] = std::make_unique<ParamDropdown> (parameter (ids.type));
        bandFreqKnobs[(size_t) b] = std::make_unique<Knob> (parameter (ids.frequency), "Freq", colours::uiBlue, Knob::tightStyle);
        bandGainKnobs[(size_t) b] = std::make_unique<Knob> (parameter (ids.gain), "Gain", colours::uiBlue, Knob::tightStyle, true);
        bandQKnobs[(size_t) b] = std::make_unique<Knob> (parameter (ids.q), "Q", colours::uiBlue, Knob::tightStyle);

        bandTypeDropdowns[(size_t) b]->setBounds (30, 201, 108, 24);
        bandTypeDropdowns[(size_t) b]->setTextHeight (12.0f);
        bandTypeDropdowns[(size_t) b]->setTooltip ("Off, a low shelf, a bell or a high shelf. Only the detector hears the bands.");
        bandFreqKnobs[(size_t) b]->setBounds (147, 177, 66, 99);
        bandGainKnobs[(size_t) b]->setBounds (207, 177, 66, 99);
        bandQKnobs[(size_t) b]->setBounds (267, 177, 66, 99);
        bandQKnobs[(size_t) b]->setTooltip ("The bell's width. Shelves don't use it.");

        for (juce::Component* item : std::initializer_list<juce::Component*> {
                 bandTypeDropdowns[(size_t) b].get(), bandFreqKnobs[(size_t) b].get(), bandGainKnobs[(size_t) b].get(), bandQKnobs[(size_t) b].get() })
            drawer.addChildComponent (item);
    }

    detectorCurve.onSelect = [this] (int band) { selectBand (band); };

    autoThresholdCheckbox.setBounds (24, 322, 150, 20);
    styleLabel (autoOffsetLabel, {}, colours::textSecondary, juce::Justification::centredLeft);
    autoOffsetLabel.setFont (font (Weight::regular, 12.0f));
    autoOffsetLabel.setBounds (180, 322, 320, 20);

    tabContents[DrawerTabs::detector] = { &detectorCurve, &bandCaption, &bandTypeLabel, &slopesCaption, &highSlopeLabel, &lowSlopeLabel,
                                          &highSlopeDropdown, &lowSlopeDropdown, &autoThresholdCheckbox, &autoOffsetLabel };

    // Character tab.
    styleLabel (typeLabel, "Type", colours::textPrimary, juce::Justification::centredLeft);
    styleLabel (positionLabel, "Position", colours::textPrimary, juce::Justification::centredLeft);
    typeLabel.setBounds (24, 64, 80, 24);
    positionLabel.setBounds (24, 104, 80, 24);
    typeSegments.setBounds (110, 64, 150, 24);
    positionSegments.setBounds (110, 104, 100, 24);
    typeSegments.setTextHeight (12.0f);
    positionSegments.setTextHeight (12.0f);
    driveKnob.setBounds (24, 146, 90, 123);
    followKnob.setBounds (140, 146, 90, 123); // Phase 6, P6-COMP-S5 (reference/phase6/79__comp_p6_follow_mockup.png)

    styleLabel (characterNote, "Warm: even harmonics, lows saturate more.\nBright: odd harmonics, highs saturate more.\nQuiet material passes at unity.\n"
                               "Follow GR: drive rises with the gain reduction.",
                colours::textSecondary, juce::Justification::topLeft);
    characterNote.setFont (font (Weight::regular, 11.0f));
    characterNote.setBounds (24, 284, 240, 60);
    characterCurve.setBounds (276, 60, 224, 224);

    tabContents[DrawerTabs::character] = { &typeLabel, &positionLabel, &typeSegments, &positionSegments, &driveKnob, &followKnob, &characterNote, &characterCurve };

    // Upward tab.
    upwardCheckbox.setBounds (24, 62, 120, 20);
    upThresholdKnob.setBounds (14, 96, 66, 99);
    upRatioKnob.setBounds (80, 96, 66, 99);
    maxLiftKnob.setBounds (14, 200, 66, 99);
    floorKnob.setBounds (80, 200, 66, 99);
    upwardCurve.setBounds (176, 60, 324, 290);

    tabContents[DrawerTabs::upward] = { &upwardCheckbox, &upThresholdKnob, &upRatioKnob, &maxLiftKnob, &floorKnob, &upwardCurve };

    // Phase 4 Wave 1: Hold and Range under Link amount and Output.
    holdKnob.setBounds (306, 184, 90, 99);
    rangeKnob.setBounds (412, 184, 90, 99);
    holdKnob.setTooltip ("The release waits this long after the last peak, so fast settings don't ripple on low notes.");
    rangeKnob.setTooltip ("The most gain reduction Comp will apply. Off at the top.");

    // Phase 4 Wave 2 (mockup 55, section 2): Link mode under Hold and Range.
    styleLabel (linkModeLabel, "Link mode", colours::textSecondary, juce::Justification::centredLeft);
    linkModeLabel.setFont (font (Weight::regular, 13.0f));
    linkModeLabel.setBounds (308, 293, 80, 24);
    linkModeDropdown.setBounds (394, 293, 104, 24);
    linkModeDropdown.setTextHeight (12.0f);
    linkModeDropdown.setTooltip ("Stereo: left and right. Mid/Side: mid and side compressed apart, Link acting between them. "
                                 "M>S: the mid's level turns down the side only. S>M: the side's level turns down the mid only.");

    // Phase 4 Wave 2 (reference/phase4/43__comp_w2_mockup.png): Host sync's group under the
    // checkboxes, shown by updateSyncGroup while Host sync is the Detector input.
    const auto setUpLabel = [] (juce::Label& label, const juce::String& text, float height, juce::Colour colour)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (font (Weight::regular, height));
        label.setColour (juce::Label::textColourId, colour);
        label.setJustificationType (juce::Justification::topLeft);
        label.setBorderSize ({});
    };

    setUpLabel (syncCaption, "HOST SYNC", 10.0f, colours::textSecondary);
    setUpLabel (syncRateLabel, "Rate", 14.0f, colours::textPrimary);
    setUpLabel (syncNote, {}, 11.0f, colours::textSecondary);
    syncRateLabel.setJustificationType (juce::Justification::centredLeft);
    // Moved down 37 px in Phase 4 Wave 2 for the Optical checkbox above it.
    syncCaption.setBounds (28, 274, 120, 12);
    syncRateLabel.setBounds (28, 294, 40, 24);
    syncRateDropdown.setBounds (72, 294, 100, 24);
    syncShapeKnob.setBounds (196, 274, 60, 66);
    syncNote.setBounds (28, 326, 170, 44);
    syncRateDropdown.setTooltip ("The grid Host sync hits on: a virtual kick on every step at the host's tempo.");
    syncShapeKnob.setTooltip ("How long each virtual kick lasts, as a share of the step. Release shapes the duck most; Shape matters with short Releases.");

    for (juce::Component* item : std::initializer_list<juce::Component*> { &syncCaption, &syncRateLabel, &syncRateDropdown, &syncShapeKnob, &syncNote })
        drawer.addChildComponent (item);

    tabContents[DrawerTabs::options] = { &oversamplingLabel, &oversamplingDropdown, &phaseLabel, &phaseDropdown, &releaseCurveLabel, &releaseCurveDropdown,
                                         &feedbackCheckbox, &attack90Checkbox, &opticalCheckbox, &linkAmountKnob, &drawerOutputKnob, &holdKnob, &rangeKnob,
                                         &linkModeLabel, &linkModeDropdown };

    // Phase 4 Wave 3 (mockup 77 C1): the HISTORY card on the main page, as the drawer's History
    // page was, with its title row over the graph.
    historyTitle.setText ("HISTORY", juce::dontSendNotification);
    historyTitle.setFont (font (Weight::semiBold, 12.0f).withExtraKerningFactor (0.06f));
    historyTitle.setColour (juce::Label::textColourId, colours::textSecondary);
    historyTitle.setJustificationType (juce::Justification::centredLeft);
    historyTitle.setBorderSize ({});
    historyTitle.setInterceptsMouseClicks (false, false);
    historyTitle.setBounds (graphX, rowTop + 6, 70, 24);

    zoomSwitch.setBounds (296, rowTop + 6, 200, 24);
    zoomSwitch.setSelected (1);
    zoomSwitch.onChange = [this] (int zoom) { levelHistory.setZoom (zoom); updateHistoryCaption(); };

    gridCheckbox.setBounds (510, rowTop + 8, 70, 20);
    gridCheckbox.setOn (true);
    gridCheckbox.onChange = [this] (bool on) { levelHistory.setGrid (on); };

    historyCaption.setBounds (584, rowTop + 6, graphX + graphWidth - 584, 24);
    historyCaption.setTooltip ("The largest gain reduction in view. Click to clear it.");
    historyCaption.onClick = [this]
    {
        if (levelHistory.isPaused())
            levelHistory.setPaused (false);
        else
            levelHistory.clearPeak();

        updateHistoryCaption();
    };

    levelHistory.setTooltip ("Input in grey and output in teal, in dB (-60 at the centre), before make-up; gain reduction in yellow. Click to pause.");
    levelHistory.onPausedChange = [this] { updateHistoryCaption(); };

    for (juce::Component* item : std::initializer_list<juce::Component*> { &historyTitle, &zoomSwitch, &gridCheckbox, &historyCaption, &levelHistory })
        body.addAndMakeVisible (item);

    updateHistoryCaption();

    for (auto& contents : tabContents)
        for (auto* item : contents)
            drawer.addChildComponent (item);

    for (juce::Component* item : std::initializer_list<juce::Component*> {
             &oversamplingLabel, &oversamplingDropdown, &phaseLabel, &phaseDropdown, &releaseCurveLabel, &releaseCurveDropdown,
             &feedbackCheckbox, &attack90Checkbox, &linkAmountKnob, &drawerOutputKnob })
        drawer.addChildComponent (item);

    showTab (DrawerTabs::detector);

    body.addChildComponent (drawer);
    editLink.onClick = [this] { setDrawerOpen (! drawer.isVisible()); };
    layoutHistory();
    addLatencyNote (oversamplingDropdown);

    for (auto* knob : { &ratioKnob, &kneeKnob, &attackKnob, &releaseKnob })
        knob->setValueColour (colours::uiTealBright);

    detectorDropdown.addSection (0, "Main input");
    detectorDropdown.addSection (3, "Sidechain");
    detectorDropdown.addSection (6, "Mid/side");

    attackKnob.setTooltip ("Time constant: the time to reach about 63 % of the target. Change this in EDIT.");
    detectorCurve.setTooltip ("Click a number to edit that band below. Drag a handle to set its band's Freq and Gain; the wheel sets a bell's Q. "
                              "The bands shape only what the detector hears.");
    autoThresholdCheckbox.setTooltip ("Follows the input's long-term level, so the gain reduction stays steady. Threshold is set as if the input sat at -18 dBFS RMS.");

    updateDimming();
}

CompParameters CompEditor::makeParameters()
{
    return { [this] (const juce::String& id) -> juce::RangedAudioParameter& { return parameter (id); } };
}

void CompEditor::showTab (int tab)
{
    drawerTabs.setSelected (tab);
    shownTab = tab;

    for (int t = 0; t < DrawerTabs::numTabs; ++t)
        for (auto* item : tabContents[t])
            item->setVisible (t == tab);

    updateSyncGroup();
    updateBandControls();
}

// Phase 4 Wave 2: one band's controls at a time, the one picked on the curve.
void CompEditor::selectBand (int band)
{
    selectedBand = juce::jlimit (0, CompDsp::numDetectorBands - 1, band);
    detectorCurve.setSelected (selectedBand);
    updateBandControls();
}

void CompEditor::updateBandControls()
{
    const auto shown = shownTab == DrawerTabs::detector;

    bandCaption.setText ("BAND " + juce::String (selectedBand + 1), juce::dontSendNotification);

    for (int b = 0; b < CompDsp::numDetectorBands; ++b)
        for (juce::Component* item : std::initializer_list<juce::Component*> {
                 bandTypeDropdowns[(size_t) b].get(), bandFreqKnobs[(size_t) b].get(), bandGainKnobs[(size_t) b].get(), bandQKnobs[(size_t) b].get() })
            item->setVisible (shown && b == selectedBand);
}

void CompEditor::updateSyncGroup()
{
    auto& detector = parameter ("detector");
    const auto sync = juce::roundToInt (detector.convertFrom0to1 (detector.getValue())) == CompDsp::hostSync;
    const auto shown = sync && shownTab == DrawerTabs::options;

    for (juce::Component* item : std::initializer_list<juce::Component*> { &syncCaption, &syncRateLabel, &syncRateDropdown, &syncShapeKnob, &syncNote })
        item->setVisible (shown);

    // Phase 4 Wave 2: Optical's note where Host sync's group would be.
    opticalNote.setVisible (! sync && shownTab == DrawerTabs::options);

    if (shown)
    {
        const auto hostTempo = dynamic_cast<CompProcessor&> (getFancyProcessor()).syncHasHostTempo();
        syncNote.setText (hostTempo ? juce::String ("A hit on every step of the host's grid. Release shapes the duck most.")
                                    : juce::String ("No host tempo: 120 BPM. Release shapes the duck most."),
                          juce::dontSendNotification);
    }
}

void CompEditor::showSyncPreview()
{
    showDrawerPreview (DrawerTabs::options);
    setValue (parameter ("linkMode"), (float) CompDsp::linkStereo);
    updateDimming();
    setValue (parameter ("detector"), (float) CompDsp::hostSync);
    showTab (DrawerTabs::options);
    syncNote.setText ("A hit on every step of the host's grid. Release shapes the duck most.", juce::dontSendNotification);
}

// Phase 4 Wave 3 (decision 3 A): the graph fills its card, which ends above the drawer while it's open.
void CompEditor::layoutHistory()
{
    const auto bottom = drawer.isVisible() ? historyBottomWithDrawer : historyBottom;
    historyShortened = drawer.isVisible();

    levelHistory.setBounds (graphX, graphY, graphWidth, bottom - graphBottomMargin - graphY);

    if (panels.historyCardBottom != bottom)
    {
        panels.historyCardBottom = bottom;
        panels.repaint();
    }
}

void CompEditor::setDrawerOpen (bool open)
{
    drawer.setVisible (open);
    layoutHistory();
}

void CompEditor::updateHistoryCaption()
{
    shownPeak = levelHistory.getPeakReduction();
    historyCaption.setText (levelHistory.isPaused() ? juce::String ("paused - click to go on")
                                                    : "peak " + juce::String (shownPeak, 1) + " dB",
                            levelHistory.isPaused());
}

void CompEditor::updateDimming()
{
    // A stage's settings dim while it's off, as Comp's other dependent controls do.
    const auto characterOn = parameter ("charType").getValue() > 0.01f;
    const auto upwardOn = parameter ("up").getValue() >= 0.5f;

    for (auto* item : std::initializer_list<juce::Component*> { &positionLabel, &positionSegments, &driveKnob, &followKnob })
        item->setAlpha (characterOn ? 1.0f : 0.4f);

    for (auto* item : std::initializer_list<juce::Component*> { &upThresholdKnob, &upRatioKnob, &maxLiftKnob, &floorKnob })
        item->setAlpha (upwardOn ? 1.0f : 0.4f);

    // Phase 4 Wave 2: a band's settings dim while it's Off, and Q while it isn't a Bell.
    for (int b = 0; b < CompDsp::numDetectorBands; ++b)
    {
        auto& type = parameter (CompProcessor::bandIds (b).type);
        const auto value = juce::roundToInt (type.convertFrom0to1 (type.getValue()));

        bandFreqKnobs[(size_t) b]->setAlpha (value == CompDsp::bandOff ? 0.4f : 1.0f);
        bandGainKnobs[(size_t) b]->setAlpha (value == CompDsp::bandOff ? 0.4f : 1.0f);
        bandQKnobs[(size_t) b]->setAlpha (value == CompDsp::bandBell ? 1.0f : 0.4f);
    }

    // And the GR meter reads M and S while the link mode isn't Stereo.
    auto& mode = parameter ("linkMode");
    const auto midSide = juce::roundToInt (mode.convertFrom0to1 (mode.getValue())) != CompDsp::linkStereo;
    gainReductionMeter.setChannelNames (midSide ? "M" : juce::String(), midSide ? "S" : juce::String());
}

void CompEditor::onTick (float seconds)
{
    auto& processor = dynamic_cast<CompProcessor&> (getFancyProcessor());

    updateSyncGroup(); // Phase 4 Wave 2

    // Phase 4 Wave 2: Optical has its own release, so Classic and Auto dim while it's on.
    {
        const auto optical = parameter ("optical").getValue() >= 0.5f;

        for (juce::Component* item : std::initializer_list<juce::Component*> { &classicCheckbox, &autoCheckbox })
            item->setAlpha (optical ? 0.4f : 1.0f);
    }

    const auto left = processor.takeGainReduction (0);
    const auto right = processor.takeGainReduction (1);

    thresholdMeter.update (processor.inputMeter, juce::jmax (left, right) > 0.5f, seconds);

    // Phase 3 Q2.5: the threshold in use while Auto threshold is on, and the drawer's graphs.
    const auto autoOn = parameter ("autoThr").getValue() >= 0.5f;
    const auto offset = processor.getAutoThresholdOffset();
    const auto thresholdDb = parameter ("threshold").convertFrom0to1 (parameter ("threshold").getValue());

    thresholdMeter.setEffectiveThreshold (autoOn ? thresholdDb + offset : -200.0f);
    autoOffsetLabel.setText (autoOn ? "offset " + juce::String (offset >= 0.0f ? "+" : "") + juce::String (offset, 1) + " dB  -  reference -18 dBFS RMS"
                                    : "reference -18 dBFS RMS",
                             juce::dontSendNotification);

    updateDimming();

    if (drawer.isVisible())
    {
        juce::String signature;

        for (const auto* id : { "highpass", "lowpass", "hpSlope", "lpSlope",
                                "charType", "charDrive", "charFollow", "threshold", "ratio", "knee", "weird", "up", "upThr", "upRatio", "upLift", "upFloor", "autoThr",
                                "feedback", "detector" }) // Phase 6: Follow GR (S5), and the feedback curve (S1)
            signature << juce::String (parameter (id).getValue(), 5) << ";";

        for (int b = 0; b < CompDsp::numDetectorBands; ++b)
        {
            const auto& ids = CompProcessor::bandIds (b);

            for (const auto* id : { ids.type, ids.frequency, ids.gain, ids.q })
                signature << juce::String (parameter (id).getValue(), 5) << ";";
        }

        if (signature != graphSignature)
        {
            graphSignature = signature;
            detectorCurve.repaint();
            characterCurve.repaint();
            upwardCurve.repaint();
        }

        upwardCurve.setCurrent (processor.getDisplayLevel(), processor.getDisplayLift(), offset);
        upwardCurve.setDspRevision (processor.getDspRevision()); // P6-COMP-S1
    }
    gainReductionMeter.update (left, right, seconds);
    outMeter.update (processor.outputMeter, seconds);

    // Phase 4 Wave 1: the history reads every tick. Phase 4 Wave 3: it's on the main page, and
    // follows the drawer (whose Done button closes it without telling the editor).
    if (drawer.isVisible() != historyShortened)
        layoutHistory();

    const auto count = processor.popHistory (historyBuffer.data(), (int) historyBuffer.size());
    levelHistory.push (historyBuffer.data(), count);
    updateHistoryCaption();
}

void CompEditor::showPreview (bool drawerOpen)
{
    stopUpdates();

    setValue (parameter ("threshold"), -4.4f);
    setValue (parameter ("highpass"), 93.0f);
    setValue (parameter ("wet"), -11.7f);
    setValue (parameter ("dry"), -4.2f);

    for (const auto* id : { "weird", "classic", "auto", "makeup", "limit" })
        setValue (parameter (id), 1.0f);

    setValue (parameter ("link"), 0.0f);

    thresholdMeter.show (-9.3f, -10.7f, true);
    gainReductionMeter.show (2.8f, 2.6f);
    outMeter.show (-4.2f, -5.8f);

    setDrawerOpen (drawerOpen);
    showTab (DrawerTabs::detector);
    showHistoryPreview(); // Phase 4 Wave 3: the main page shows the history too
}

void CompEditor::showDrawerPreview (int tab)
{
    showPreview (true);

    // The values drawn in reference/phase3/23__comp_q25_mockup.png.
    setValue (parameter ("scMidFreq"), 3000.0f);
    setValue (parameter ("scMidGain"), 12.0f);
    setValue (parameter ("autoThr"), 1.0f);
    setValue (parameter ("charType"), 1.0f);
    setValue (parameter ("up"), 1.0f);
    setValue (parameter ("threshold"), -18.0f);

    thresholdMeter.setEffectiveThreshold (-12.0f);
    autoOffsetLabel.setText ("offset +6.0 dB  -  reference -18 dBFS RMS", juce::dontSendNotification);
    upwardCurve.setCurrent (-52.0f, 6.0f, 0.0f);

    // Phase 4 Wave 2 (reference/phase4/55__comp_w2_sceq_mockup.png): band 4 a bell at 400 Hz,
    // -4 dB, the Highpass at 24 dB/oct and band 2 selected; Link mode Mid/Side on the Options page.
    setValue (parameter ("sc4Type"), (float) CompDsp::bandBell);
    setValue (parameter ("sc4Freq"), 400.0f);
    setValue (parameter ("sc4Gain"), -4.0f);
    setValue (parameter ("hpSlope"), (float) CompDsp::slope24);
    setValue (parameter ("linkMode"), (float) (tab == DrawerTabs::options ? CompDsp::linkMidSide : CompDsp::linkStereo));
    selectBand (1);
    updateDimming();

    // Phase 4 Wave 1: the mockup's Hold and Range.
    setValue (parameter ("hold"), 20.0f);
    setValue (parameter ("range"), 12.0f);

    showTab (tab);
}

// Phase 4 Wave 1: a history of a beat at 120 BPM into 3:1 at -12 dB, linked, at the 3 s zoom
// (reference/phase4/29__comp_w1_mockup.png). Phase 4 Wave 3: shown on the main page.
void CompEditor::showHistoryPreview()
{
    constexpr int columns = fancy::dsp::LevelHistoryRecorder::columnsPerSpan * 2;
    const auto secondsPerColumn = 3.0 / (double) columns;
    std::vector<fancy::dsp::LevelColumn> preview ((size_t) columns);
    auto reduction = 0.0;
    auto previousBeat = -1;

    for (int c = 0; c < columns; ++c)
    {
        const auto t = (double) c * secondsPerColumn;
        const auto beatPosition = (t - 0.11) / 0.5 + 10.0;
        const auto phase = beatPosition - std::floor (beatPosition);
        auto amplitude = phase < 0.03 ? 0.95 : 0.95 * std::exp (-phase * 3.2);
        amplitude = amplitude * (0.8 + 0.2 * std::abs (std::sin ((double) c * 0.85))) + 0.03;

        const auto levelDb = 20.0 * std::log10 (amplitude);
        const auto target = std::max (0.0, levelDb + 12.0) * (1.0 - 1.0 / 3.0);
        reduction += (target > reduction ? 0.7 : 0.03) * (target - reduction);

        auto& column = preview[(size_t) c];
        column.inputPeak = (float) amplitude;
        column.outputPeak = (float) (amplitude * std::pow (10.0, -reduction / 20.0));
        column.reductionDb[0] = column.reductionDb[1] = (float) reduction;
        column.thresholdDb = -12.0f;

        const auto beat = (int) std::floor (beatPosition);

        if (previousBeat >= 0 && beat != previousBeat)
            column.mark = beat % 4 == 0 ? fancy::dsp::LevelColumn::bar : fancy::dsp::LevelColumn::beat;

        previousBeat = beat;
    }

    zoomSwitch.setSelected (1);
    levelHistory.setZoom (1);
    levelHistory.show (preview);
    updateHistoryCaption();
}

std::vector<ShellEditor::PopupOpener> CompEditor::getPopupOpeners()
{
    auto openers = ShellEditor::getPopupOpeners();
    openers.push_back ({ "dropdown-detector", [this] { detectorDropdown.click(); } });
    openers.push_back ({ "dropdown-oversampling", [this] { setDrawerOpen (true); showTab (DrawerTabs::options); oversamplingDropdown.click(); } });
    openers.push_back ({ "tooltip-attack", [this] { showTip (attackKnob, attackKnob.getTooltip()); } });
    openers.push_back ({ "value-threshold", [this] { thresholdMeter.openValueEditor(); } });
    openers.push_back ({ "sidechain-notice", [this] { forceSidechainNotice (true); } });
    return openers;
}
