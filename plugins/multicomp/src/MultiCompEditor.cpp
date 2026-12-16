#include "MultiCompEditor.h"

#include <fancy/plugin/ParamFormat.h>

#include <cmath>

using namespace fancy::ui;
using multicomp::maxBands;

namespace
{
// design/phase2-mockup-src/xcomp.html at 100 %. The shared header is 16 px taller than the
// mockup's, so the window is too. Phase 2.1 U adds the UPWARD row under the band card, which
// makes the body 119 px taller, and Depth and Time at the top of the right column.
constexpr int baseWidth = 760;
constexpr int upwardHeight = 119;
constexpr int bodyHeight = 417 + upwardHeight;
constexpr int baseHeight = ShellEditor::headerHeight + bodyHeight;
constexpr int rightColumnX = 632;

constexpr int graphX = 13, graphY = 10, graphWidth = 610, graphHeight = 190;
constexpr int tabRowY = 209, tabRowHeight = 22;
constexpr int cardX = 13, cardY = 238, cardWidth = 610, cardHeight = 139;
constexpr int upCardY = 384, upCardHeight = 112;
constexpr int footerY = 386 + upwardHeight;
constexpr int meterTop = 10 + upwardHeight;
constexpr int faderTop = 26 + upwardHeight, faderHeight = 331;

constexpr float labelHeight = 12.0f;

constexpr OutMeter::Geometry inputGeometry { 9.5f, 17.0f, 108.0f, 20.0f, 1.45f, 0.0f, false, false };
constexpr OutMeter::Geometry outGeometry { 14.5f, 16.0f, 316.0f, 26.0f, 4.9f, 324.0f, false, true };
constexpr GainReductionMeter::Geometry reductionGeometry { 15.0f, 17.0f, 80.0f, true, "GR" };

const juce::Identifier selectedBandProperty ("selectedBand");

// Phase 4 Wave 2 (reference/phase4/58__multicomp_w2_mockup.png, panel 3), in the drawer's own
// coordinates (it starts at body y 207, window y 280 in the mockup).
constexpr int detectorTitleY = 148, detectorKnobY = 160, detectorCaptionY = 260;
constexpr int slopeX = 340, slopeTitleY = 206, slopeRowY = 223, slopeRowStep = 27, slopeRowWidth = 270;
constexpr int slopeDropdownWidth = 128, slopeCompactDropdownWidth = 98, slopeRowHeight = 22;

void setValue (juce::RangedAudioParameter& parameter, float value)
{
    parameter.setValueNotifyingHost (parameter.convertTo0to1 (value));
}

void styleLabel (juce::Label& label, const juce::String& text, juce::Colour colour, juce::Justification justification, float height = 14.0f)
{
    label.setText (text, juce::dontSendNotification);
    label.setFont (font (Weight::regular, height));
    label.setColour (juce::Label::textColourId, colour);
    label.setJustificationType (justification);
    label.setBorderSize ({});
    label.setInterceptsMouseClicks (false, false);
}

juce::RangedAudioParameter& bandParameter (MultiCompProcessor& processor, int band, const char* suffix)
{
    return *processor.getApvts().getParameter (MultiCompProcessor::id (band, suffix));
}
} // namespace

// Panels ----------------------------------------------------------------------

void MultiCompEditor::Panels::paint (juce::Graphics& g)
{
    g.fillAll (colours::bgBody);

    g.setColour (colours::bgSection);
    g.fillRect (rightColumnX, 0, baseWidth - rightColumnX, bodyHeight);
    g.fillRoundedRectangle ((float) cardX, (float) cardY, (float) cardWidth, (float) cardHeight, 6.0f);
    g.fillRoundedRectangle ((float) cardX, (float) upCardY, (float) cardWidth, (float) upCardHeight, 6.0f);
}

// TransferCurve ---------------------------------------------------------------

MultiCompEditor::BandEditor::TransferCurve::TransferCurve (MultiCompProcessor& processorToUse, int bandIndex)
    : processor (processorToUse), band (bandIndex)
{
    setInterceptsMouseClicks (false, false);
}

void MultiCompEditor::BandEditor::TransferCurve::update()
{
    const auto spec = processor.readBand (band);
    const auto depth = processor.readTargets().depth;
    const auto same = [] (const MultiCompDsp::BandSpec& a, const MultiCompDsp::BandSpec& b)
    {
        return a.thresholdDb == b.thresholdDb && a.ratio == b.ratio && a.kneeDb == b.kneeDb && a.upward == b.upward
            && a.upThresholdDb == b.upThresholdDb && a.upRatio == b.upRatio && a.maxLiftDb == b.maxLiftDb && a.floorDb == b.floorDb;
    };

    if (! same (spec, shown) || depth != shownDepth)
    {
        shown = spec;
        shownDepth = depth;
        repaint();
    }
}

void MultiCompEditor::BandEditor::TransferCurve::paint (juce::Graphics& g)
{
    constexpr float lowDb = -90.0f, highDb = 0.0f;

    const auto bounds = getLocalBounds().toFloat();
    g.setColour (colours::bgWell);
    g.fillRoundedRectangle (bounds, 4.0f);

    const auto plot = bounds.reduced (6.0f, 6.0f);
    const auto xFor = [&] (float db) { return plot.getX() + plot.getWidth() * (db - lowDb) / (highDb - lowDb); };
    const auto yFor = [&] (float db) { return plot.getBottom() - plot.getHeight() * (juce::jlimit (lowDb, highDb, db) - lowDb) / (highDb - lowDb); };
    const auto colour = multiBandColour (band);

    // The 1:1 line.
    {
        juce::Path diagonal, dashed;
        diagonal.startNewSubPath (xFor (lowDb), yFor (lowDb));
        diagonal.lineTo (xFor (highDb), yFor (highDb));
        const float dashes[] { 2.0f, 3.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, diagonal, dashes, 2);
        g.setColour (colours::textSecondary.withAlpha (0.5f));
        g.fillPath (dashed);
    }

    // Guides: Floor (dotted), Up threshold (dashed), Threshold (solid).
    const auto upClamped = shown.upward && shown.upThresholdDb > shown.thresholdDb;

    const auto guide = [&] (float db, float dash, float alpha)
    {
        juce::Path line, styled;
        line.startNewSubPath (xFor (db), plot.getY());
        line.lineTo (xFor (db), plot.getBottom());
        const float dashes[] { dash, dash + 1.0f };

        if (dash > 0.0f)
            juce::PathStrokeType (1.0f).createDashedStroke (styled, line, dashes, 2);
        else
            juce::PathStrokeType (1.0f).createStrokedPath (styled, line);

        g.setColour (colour.withAlpha (alpha));
        g.fillPath (styled);
    };

    if (shown.upward)
    {
        guide ((float) shown.floorDb, 1.0f, 0.6f);
        guide ((float) std::min (shown.upThresholdDb, shown.thresholdDb), 3.0f, 0.8f);
    }

    guide ((float) shown.thresholdDb, 0.0f, 0.9f);

    // The static curve, scaled by Depth.
    juce::Path curve;

    for (int i = 0; i <= 180; ++i)
    {
        const auto in = lowDb + (highDb - lowDb) * (float) i / 180.0f;
        const auto out = in + (float) MultiCompDsp::staticChangeDb ((double) in, shown, shownDepth);

        if (i == 0)
            curve.startNewSubPath (xFor (in), yFor (out));
        else
            curve.lineTo (xFor (in), yFor (out));
    }

    g.setColour (colour);
    g.strokePath (curve, juce::PathStrokeType (1.6f));

    g.setFont (font (Weight::regular, 10.0f));
    g.setColour (colours::textSecondary);
    g.drawText ("out", bounds.withHeight (14.0f).translated (6.0f, 3.0f), juce::Justification::topLeft, false);
    g.drawText ("in", bounds.withTrimmedTop (bounds.getHeight() - 15.0f).withTrimmedRight (6.0f), juce::Justification::bottomRight, false);

    if (upClamped)
        g.drawText ("clamped", bounds.withHeight (14.0f).translated (0.0f, 3.0f).withTrimmedRight (6.0f), juce::Justification::topRight, false);
}

// BandEditor ------------------------------------------------------------------

MultiCompEditor::BandEditor::BandEditor (MultiCompProcessor& processor, int bandIndex, MultiCompEditor& owner)
    : multiProcessor (processor),
      band (bandIndex),
      inputMeter (inputGeometry, "In"),
      thresholdFader (bandParameter (processor, bandIndex, "thr"), multiBandColour (bandIndex)),
      reductionMeter (reductionGeometry),
      ratioKnob (bandParameter (processor, bandIndex, "ratio"), "Ratio", multiBandColour (bandIndex), Knob::tightStyle),
      kneeKnob (bandParameter (processor, bandIndex, "knee"), "Knee", multiBandColour (bandIndex), Knob::tightStyle),
      attackKnob (bandParameter (processor, bandIndex, "att"), "Attack", multiBandColour (bandIndex), Knob::tightStyle),
      releaseKnob (bandParameter (processor, bandIndex, "rel"), "Release", multiBandColour (bandIndex), Knob::tightStyle),
      rmsKnob (bandParameter (processor, bandIndex, "rms"), "RMS size", multiBandColour (bandIndex), Knob::tightStyle),
      gainKnob (bandParameter (processor, bandIndex, "gain"), "Gain", multiBandColour (bandIndex), Knob::tightStyle, true),
      lookKnob (bandParameter (processor, bandIndex, "look"), "Look", multiBandColour (bandIndex), Knob::tightStyle),
      makeupCheckbox (bandParameter (processor, bandIndex, "mk"), "Auto make-up"),
      autoReleaseCheckbox (bandParameter (processor, bandIndex, "ar"), "Auto release"),
      feedbackCheckbox (bandParameter (processor, bandIndex, "fb"), "Feedback detect"),
      sidechainCheckbox (bandParameter (processor, bandIndex, "sc"), "Sidechain"),
      channelChip (bandParameter (processor, bandIndex, "chan"), multiBandColour (bandIndex)),
      soloButton (bandParameter (processor, bandIndex, "solo"), "S", multiBandColour (bandIndex)),
      muteButton (bandParameter (processor, bandIndex, "mute"), "M", multiBandColour (bandIndex)),
      powerIcon (bandParameter (processor, bandIndex, "on"), multiBandColour (bandIndex)),
      closeButton (IconButton::Glyph::cross),
      upThresholdKnob (bandParameter (processor, bandIndex, "uthr"), "Up thresh", multiBandColour (bandIndex), Knob::tightStyle),
      upRatioKnob (bandParameter (processor, bandIndex, "uratio"), "Up ratio", multiBandColour (bandIndex), Knob::tightStyle),
      maxLiftKnob (bandParameter (processor, bandIndex, "lift"), "Max lift", multiBandColour (bandIndex), Knob::tightStyle),
      floorKnob (bandParameter (processor, bandIndex, "floor"), "Floor", multiBandColour (bandIndex), Knob::tightStyle),
      upwardCheckbox (bandParameter (processor, bandIndex, "up"), "Upward on", multiBandColour (bandIndex)),
      transferCurve (processor, bandIndex)
{
    setInterceptsMouseClicks (false, true);

    // Phase 2.1 U: the UPWARD row, under the band card (panel 4 of the mockup).
    upwardLabel.setText ("UPWARD", juce::dontSendNotification);
    upwardLabel.setFont (font (Weight::semiBold, 12.0f).withExtraKerningFactor (0.06f));
    upwardLabel.setColour (juce::Label::textColourId, multiBandColour (bandIndex));
    upwardLabel.setJustificationType (juce::Justification::centredLeft);
    upwardLabel.setBorderSize ({});
    upwardLabel.setInterceptsMouseClicks (false, false);
    upwardLabel.setBounds (cardX + 12, upCardY + 47, 70, 16);

    {
        constexpr int knobWidth = 70, knobHeight = 99, firstCentre = 128, spacing = 64;
        int index = 0;

        for (auto* knob : { &upThresholdKnob, &upRatioKnob, &maxLiftKnob, &floorKnob })
            knob->setBounds (firstCentre + (index++) * spacing - knobWidth / 2, upCardY + 7, knobWidth, knobHeight);
    }

    upwardCheckbox.setBounds (366, upCardY + 46, 104, 20);
    upwardCheckbox.setLabelHeight (labelHeight);
    transferCurve.setBounds (478, upCardY + 6, 138, upCardHeight - 12);

    upThresholdKnob.setTooltip ("Signals below it are lifted. Above the Threshold, it acts as the Threshold.");
    upRatioKnob.setTooltip ("At 1:2, a signal 20 dB below Up thresh is lifted by 10 dB, up to Max lift.");
    floorKnob.setTooltip ("No lift below it, fading in over the 8 dB above, so noise and silence aren't raised.");

    for (juce::Component* item : std::initializer_list<juce::Component*> { &upwardLabel, &upThresholdKnob, &upRatioKnob, &maxLiftKnob, &floorKnob,
                                                                           &upwardCheckbox, &transferCurve })
        addAndMakeVisible (item);

    styleLabel (thresholdLabel, "Threshold", colours::textSecondary, juce::Justification::centred, labelHeight);

    inputMeter.setBounds (cardX + 3, cardY + 18, 36, 120);
    thresholdLabel.setBounds (cardX + 21, cardY + 5, 56, 15);
    thresholdFader.setBounds (cardX + 27, cardY + 22, 44, 117);
    reductionMeter.setBounds (cardX + 67, cardY + 16, 38, 123);

    constexpr int knobWidth = 70, knobHeight = 99, knobTop = cardY + 8, firstCentre = 162, spacing = 64;

    const auto placeKnob = [&] (Knob& knob, int index)
    {
        knob.setBounds (firstCentre + index * spacing - knobWidth / 2, knobTop, knobWidth, knobHeight);
    };

    placeKnob (ratioKnob, 0);
    placeKnob (kneeKnob, 1);
    placeKnob (attackKnob, 2);
    placeKnob (releaseKnob, 3);
    placeKnob (rmsKnob, 4);
    placeKnob (gainKnob, 5);

    // Wider than the rest, for the make-up amount after its value.
    gainKnob.setBounds (gainKnob.getBounds().withSizeKeepingCentre (108, knobHeight));

    // Phase 4 Wave 2 (item 23; mockup 58, panel 1): after Gain, in the row's free space.
    lookKnob.setBounds (574 - knobWidth / 2, knobTop, knobWidth, knobHeight);
    lookKnob.setTooltip ("Lookahead: this band's detector hears its audio this much early. The audio of every band waits for the largest, which is the latency.");

    constexpr int checkboxY = cardY + 110;

    makeupCheckbox.setBounds (138, checkboxY, 108, 20);
    autoReleaseCheckbox.setBounds (248, checkboxY, 98, 20);
    feedbackCheckbox.setBounds (348, checkboxY, 122, 20);
    sidechainCheckbox.setBounds (472, checkboxY, 84, 20);

    for (auto* checkbox : { &makeupCheckbox, &autoReleaseCheckbox, &feedbackCheckbox, &sidechainCheckbox })
        checkbox->setLabelHeight (labelHeight);

    // Phase 3 Q2.6 (reference/phase3/26__multicomp_q26_mockup.png): left of S.
    channelChip.setBounds (494, tabRowY, 40, tabRowHeight);
    channelChip.setTooltip ("Channel: Stereo, Left, Right, Mid or Side. A one-channel band leaves the other channel as it is.");
    soloButton.setBounds (540, tabRowY, 23, tabRowHeight);

    // Phase 4 Wave 1: mute, before the channel menu.
    muteButton.setBounds (460, tabRowY, 26, tabRowHeight);
    muteButton.setTooltip ("Mute: takes the band out of the mix entirely. The power button keeps it in, unprocessed.");
    powerIcon.setBounds (574, tabRowY + 5, 12, 13);
    closeButton.setBounds (607, tabRowY + 7, 8, 8);

    for (juce::Component* item : std::initializer_list<juce::Component*> {
             &inputMeter, &thresholdLabel, &thresholdFader, &reductionMeter,
             &ratioKnob, &kneeKnob, &attackKnob, &releaseKnob, &rmsKnob, &gainKnob, &lookKnob,
             &makeupCheckbox, &autoReleaseCheckbox, &feedbackCheckbox, &sidechainCheckbox,
             &channelChip, &soloButton, &muteButton, &powerIcon, &closeButton })
        addAndMakeVisible (item);

    closeButton.onClick = [&owner] { owner.removeSelectedBand(); };

    ratioKnob.setTooltip ("Below 1:1 the level above the threshold is raised: upward expansion.");
    attackKnob.setTooltip ("Time constant: the time to reach about 63 % of the target. Change this in EDIT.");
    gainKnob.setTooltip ("In brackets: the amount Auto make-up adds.");
}

void MultiCompEditor::BandEditor::update (int titleX, float reductionDb, float seconds)
{
    const auto spec = multiProcessor.readBand (band);
    const auto makeup = spec.autoMakeup ? (float) MultiCompDsp::autoMakeupDb (spec) : 0.0f;

    gainKnob.setValueSuffix (spec.autoMakeup ? "(+" + fancy::formatFixed (makeup, 1) + ")" : juce::String {}, multiBandColour (band));

    inputMeter.update (multiProcessor.getBandInput (band), seconds);
    reductionMeter.update (reductionDb, reductionDb, seconds);

    titleLeft = titleX;
    repaint (0, tabRowY, 536, tabRowHeight);

    transferCurve.update();

    // A mono bus has only one channel to work on.
    const auto stereoBus = multiProcessor.getMainBusNumInputChannels() >= 2;

    if (channelChip.isEnabled() != stereoBus)
    {
        channelChip.setEnabled (stereoBus);
        channelChip.setAlpha (stereoBus ? 1.0f : 0.4f);
        channelChip.setTooltip (stereoBus ? "Channel: Stereo, Left, Right, Mid or Side. A one-channel band leaves the other channel as it is."
                                          : "Channel needs a stereo bus");
    }

    const auto upwardAlpha = spec.upward ? 1.0f : 0.5f;

    for (auto* knob : { &upThresholdKnob, &upRatioKnob, &maxLiftKnob, &floorKnob })
        knob->setAlpha (upwardAlpha);
}

void MultiCompEditor::BandEditor::showLevels (float left, float right, float reductionDb)
{
    inputMeter.show (left, right);
    reductionMeter.show (reductionDb, reductionDb);
}

void MultiCompEditor::BandEditor::paint (juce::Graphics& g)
{
    const juce::Rectangle<int> row (titleLeft, tabRowY, 490 - titleLeft, tabRowHeight);

    g.setFont (font (Weight::semiBold, 14.0f).withExtraKerningFactor (0.04f));
    g.setColour (multiBandColour (band));
    g.drawText ("BAND " + juce::String (band + 1), row, juce::Justification::centredLeft, true);

    const auto range = fancy::formatHz ((float) multiProcessor.bandBottomHz (band)) + " " + juce::String::charToString (0x2013) + " "
                     + fancy::formatHz ((float) multiProcessor.bandTopHz (band));

    g.setFont (font (Weight::regular, 13.0f));
    g.setColour (colours::textSecondary);
    g.drawText (range, row.withTrimmedLeft (66), juce::Justification::centredLeft, true);

    g.setColour (colours::bgSection);
    g.fillRoundedRectangle (569.0f, (float) tabRowY, 23.0f, (float) tabRowHeight, 3.0f);
    g.fillRoundedRectangle (599.0f, (float) tabRowY, 24.0f, (float) tabRowHeight, 3.0f);
}

// MultiCompEditor -------------------------------------------------------------

MultiCompEditor::MultiCompEditor (MultiCompProcessor& processor)
    : ShellEditor (processor, baseWidth, baseHeight, HeaderStyle::full),
      graph (processor),
      detectorDropdown (parameter ("detector")),
      spectrumCheckbox (parameter ("showSpectrum"), "Show spectrum"),
      linkCheckbox (parameter ("link"), "Link bands"),
      gridCheckbox (parameter ("showGrid"), "Show grid"),
      limitCheckbox (parameter ("limit"), "Limit output"),
      crossoverDropdown (parameter ("crossover")),
      outMeter (outGeometry),
      depthKnob (parameter ("depth"), "Depth", colours::uiTeal, Knob::tightStyle),
      timeKnob (parameter ("time"), "Time", colours::uiTeal, Knob::tightStyle),
      wetFader (parameter ("wet"), colours::uiTeal),
      dryFader (parameter ("dry"), colours::uiTeal),
      editLink (colours::uiTeal),
      attack90Checkbox (parameter ("attack90"), "Attack = 90 % rise"),
      logCheckbox (parameter ("logFreq"), "Log-scale automated freq."),
      drawerOutputKnob (parameter ("output"), "Output", colours::uiTeal, Knob::smallStyle),
      lookaheadKnob (parameter ("lookahead"), "Set all bands", colours::uiTeal, Knob::smallStyle)
{
    // The title strip keeps one colour while the accent follows the selection.
    setTitleColour (multiBandColour (0));

    auto& body = getBody();

    // Phase 2.1 W.1: room in the header for undo, redo, A/B and Compare.
    setShortHeaderLabels (true);
    setPresetDropdownWidth (120);

    panels.setInterceptsMouseClicks (false, false);
    panels.setBounds (0, 0, baseWidth, bodyHeight);
    body.addAndMakeVisible (panels);

    graph.setBounds (graphX, graphY, graphWidth, graphHeight);
    graph.onBandSelected = [this] (int band) { selectBand (band); };

    // Phase 4 Wave 2 (item 26): Learn works on the spectrum, so it steps aside for the history.
    graph.onHistoryShown = [this] (bool shown) { learnButton.setVisible (! shown); };
    historyScratch.resize ((size_t) MultiCompDsp::historyColumns);
    body.addAndMakeVisible (graph);

    // Phase 4 Wave 1: Learn crossovers, at the graph's top right.
    learnButton.setBounds (graphX + graphWidth - 82, graphY + 22, 70, 20);
    learnButton.onClick = [this]
    {
        multiProcessor().startLearning();
        learnButton.setText ("Listening...");
    };
    body.addAndMakeVisible (learnButton);

    tabs.setBounds (cardX, tabRowY, 280, tabRowHeight);
    tabs.onSelect = [this] (int band) { selectBand (band); };
    tabs.onAdd = [this] { addBand(); };
    body.addAndMakeVisible (tabs);

    for (int band = 0; band < maxBands; ++band)
    {
        bandEditors.push_back (std::make_unique<BandEditor> (processor, band, *this));
        bandEditors.back()->setBounds (0, 0, rightColumnX, bodyHeight);
        body.addChildComponent (*bandEditors.back());
    }

    tabs.toFront (false);

    // No room for its label beside the workflow controls, so the dropdown says it in its tooltip.
    detectorDropdown.setBounds (getHeaderFreeLeft(), 13, getHeaderFreeRight() - getHeaderFreeLeft(), 24);
    detectorDropdown.setTextHeight (labelHeight);
    detectorDropdown.setTooltip ("Detector input");
    getRoot().addAndMakeVisible (detectorDropdown);

    spectrumCheckbox.setBounds (15, footerY, 116, 20);
    linkCheckbox.setBounds (133, footerY, 86, 20);
    gridCheckbox.setBounds (221, footerY, 82, 20);
    limitCheckbox.setBounds (305, footerY, 90, 20);

    for (auto* checkbox : { &spectrumCheckbox, &linkCheckbox, &gridCheckbox, &limitCheckbox })
        checkbox->setLabelHeight (labelHeight);

    detectorDropdown.addSection (0, "Main input");
    detectorDropdown.addSection (3, "Sidechain");

    linkCheckbox.setTooltip ("Moves all bands together. Hold Alt to edit one.");

    styleLabel (crossoverLabel, "Crossover", colours::textSecondary, juce::Justification::centredRight, labelHeight);
    crossoverLabel.setBounds (398, footerY - 2, 62, 24);
    crossoverDropdown.setBounds (466, footerY - 2, 157, 24);
    crossoverDropdown.setTextHeight (labelHeight);

    // Phase 2.1 U: Depth and Time above the meter and faders, which move down under them.
    depthKnob.setBounds (636, 12, 60, 99);
    timeKnob.setBounds (694, 12, 60, 99);
    depthKnob.setTooltip ("Scales every band's gain change, down and up. 0 % changes nothing.");
    timeKnob.setTooltip ("Multiplies every band's attack and release.");

    outMeter.setBounds (638, meterTop, 46, 350);

    styleLabel (wetLabel, "Wet", colours::textSecondary, juce::Justification::centred);
    styleLabel (dryLabel, "Dry", colours::textSecondary, juce::Justification::centred);

    wetLabel.setBounds (680, meterTop, 33, 17);
    dryLabel.setBounds (713, meterTop, 33, 17);
    wetFader.setBounds (680, faderTop, 33, faderHeight);
    dryFader.setBounds (713, faderTop, 33, faderHeight);

    editLink.setBounds (664, footerY - 2, 64, 24);

    for (juce::Component* item : std::initializer_list<juce::Component*> {
             &spectrumCheckbox, &linkCheckbox, &gridCheckbox, &limitCheckbox, &crossoverLabel, &crossoverDropdown,
             &outMeter, &depthKnob, &timeKnob, &wetLabel, &dryLabel, &wetFader, &dryFader, &editLink })
        body.addAndMakeVisible (item);

    drawer.setBounds (0, tabRowY - 2, rightColumnX, bodyHeight - tabRowY + 2);

    attack90Checkbox.setBounds (24, 60, 200, 20);
    logCheckbox.setBounds (24, 92, 220, 20);
    drawerOutputKnob.setBounds (300, 56, 90, 99);

    // Phase 3 Q2.6 (reference/phase3/26__multicomp_q26_mockup.png). Phase 4 Wave 2 (mockup 58,
    // panel 3): Set all bands, wider for its label, on the same centre.
    lookaheadKnob.setBounds (396, 56, 110, 99);
    styleLabel (latencyLabel, {}, colours::textSecondary, juce::Justification::centred, 11.0f);
    latencyLabel.setBounds (386, 160, 130, 14);
    styleLabel (setAllCaption, "moves every band's Look", colours::textSecondary, juce::Justification::centred, 11.0f);
    setAllCaption.setBounds (376, 174, 150, 14);
    lookaheadKnob.setTooltip ("Sets every band's Look at once. Each band's detector hears its audio that much early; the latency is the largest Look.");

    for (juce::Component* item : std::initializer_list<juce::Component*> { &attack90Checkbox, &logCheckbox, &drawerOutputKnob,
                                                                           &lookaheadKnob, &latencyLabel, &setAllCaption })
        drawer.addAndMakeVisible (item);

    // Phase 4 Wave 2 (item 24): every band's detector EQ knobs; the selected band's show.
    for (int band = 0; band < maxBands; ++band)
    {
        const auto colour = multiBandColour (band);
        detectorKnobs.push_back (std::make_unique<Knob> (bandParameter (processor, band, "dhp"), "HP", colour, Knob::smallStyle));
        detectorKnobs.push_back (std::make_unique<Knob> (bandParameter (processor, band, "dlp"), "LP", colour, Knob::smallStyle));
        detectorKnobs.push_back (std::make_unique<Knob> (bandParameter (processor, band, "tilt"), "Tilt", colour, Knob::smallStyle, true));

        auto& hp = *detectorKnobs[(size_t) band * 3];
        auto& lp = *detectorKnobs[(size_t) band * 3 + 1];
        auto& tilt = *detectorKnobs[(size_t) band * 3 + 2];

        hp.setBounds (60, detectorKnobY, 70, 99);
        lp.setBounds (136, detectorKnobY, 70, 99);
        tilt.setBounds (216, detectorKnobY, 84, 99);

        hp.setTooltip ("Detector high-pass, 24 dB/oct, on what this band's detector hears only. Fully left is Off.");
        lp.setTooltip ("Detector low-pass, 24 dB/oct, on what this band's detector hears only. Fully right is Off.");
        tilt.setTooltip ("Detector tilt around the band's centre: up makes its highs drive the band more, down its lows.");

        for (auto* knob : { &hp, &lp, &tilt })
            drawer.addChildComponent (knob);
    }

    // Phase 6 round 2 (mockup 88): every band's Detector, Crest and Adaptive; the selected band's
    // show on the Band page.
    styleLabel (opticalLabel, "Detector", colours::textPrimary, juce::Justification::centredLeft);
    opticalLabel.setBounds (24, 60, 80, 24);
    drawer.addChildComponent (opticalLabel);

    for (int band = 0; band < maxBands; ++band)
    {
        const auto colour = multiBandColour (band);

        opticalDropdowns.push_back (std::make_unique<ParamDropdown> (bandParameter (processor, band, "opto")));
        crestKnobs.push_back (std::make_unique<Knob> (bandParameter (processor, band, "crest"), "Crest", colour, Knob::smallStyle));
        adaptiveKnobs.push_back (std::make_unique<Knob> (bandParameter (processor, band, "adapt"), "Adaptive", colour, Knob::smallStyle));

        auto& optical = *opticalDropdowns.back();
        auto& crest = *crestKnobs.back();
        auto& adaptive = *adaptiveKnobs.back();

        optical.setBounds (110, 60, 130, 24);
        crest.setBounds (300, 40, 70, 99);
        adaptive.setBounds (380, 40, 70, 99);

        optical.setTooltip ("Optical: a slower, smoother release that eases off the longer the band has been compressing, like Soul Comp's Optical.");
        crest.setTooltip ("The band also reacts to hits this many dB above its average level. Off listens to the average only. Matters most with a long RMS size.");
        adaptive.setTooltip (band == 0 ? juce::String ("Band 1 has no band below it to follow.")
                                       : juce::String ("Raises this band's threshold while the band below is compressing, so a loud bass doesn't pull down the bands above it."));

        // Band 1 has no band below.
        if (band == 0)
        {
            adaptive.setEnabled (false);
            adaptive.setAlpha (0.4f);
        }

        for (juce::Component* item : std::initializer_list<juce::Component*> { &optical, &crest, &adaptive })
            drawer.addChildComponent (item);
    }

    drawerTabs.setBounds (90, 12, 150, 22);
    drawerTabs.onChange = [this] (int page) { showDrawerPage (page); };
    drawer.addAndMakeVisible (drawerTabs);

    // Phase 4 Wave 2 (item 25): a slope per crossover.
    for (int crossover = 0; crossover < multicomp::maxCrossovers; ++crossover)
    {
        slopeDropdowns.push_back (std::make_unique<ParamDropdown> (parameter (MultiCompProcessor::slopeId (crossover))));
        slopeDropdowns.back()->setTextHeight (12.0f);
        drawer.addChildComponent (*slopeDropdowns.back());
    }

    drawerNotes.setBounds (0, 0, rightColumnX, bodyHeight - tabRowY + 2);
    drawer.addAndMakeVisible (drawerNotes);

    body.addChildComponent (drawer);
    editLink.onClick = [this]
    {
        // Phase 6 round 2: the drawer opens on General.
        if (! drawer.isVisible())
            showDrawerPage (0);

        drawer.setVisible (! drawer.isVisible());
    };
    addLatencyNote (crossoverDropdown);
    addLatencyNote (limitCheckbox);

    selectedBand = juce::jlimit (0, maxBands - 1, (int) processor.getApvts().state.getProperty (selectedBandProperty, 0));
    graph.setSelectedBand (selectedBand);

    updateSelection();
}

MultiCompProcessor& MultiCompEditor::multiProcessor() noexcept
{
    return dynamic_cast<MultiCompProcessor&> (getFancyProcessor());
}

bool MultiCompEditor::listsParameter (const juce::AudioProcessorParameter& item)
{
    const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*> (&item);

    if (ranged == nullptr || ! item.isAutomatable())
        return false;

    const auto parameterId = ranged->getParameterID();
    const auto isBandParameter = parameterId[0] == 'b' && juce::CharacterFunctions::isDigit (parameterId[1]);

    // Phase 4 Wave 2: a crossover's slope, listed while the crossover is in use.
    if (parameterId[0] == 'x' && juce::CharacterFunctions::isDigit (parameterId[1]))
        return parameterId.substring (1).getIntValue() <= multiProcessor().getNumBands() - 1;

    return ! isBandParameter || parameterId.substring (1).getIntValue() <= multiProcessor().getNumBands();
}

void MultiCompEditor::selectBand (int band)
{
    selectedBand = band;
    getFancyProcessor().getApvts().state.setProperty (selectedBandProperty, band, nullptr);
    graph.setSelectedBand (band);
    updateSelection();
}

void MultiCompEditor::addBand()
{
    auto& processor = multiProcessor();

    // Halves the selected band, or the widest one if that's too narrow to split.
    const auto middle = [&] (int band) { return std::sqrt (processor.bandBottomHz (band) * processor.bandTopHz (band)); };

    auto added = processor.splitBand (selectedBand, middle (selectedBand));

    for (int band = processor.getNumBands() - 1; band >= 0 && added < 0; --band)
        added = processor.splitBand (band, middle (band));

    if (added >= 0)
        selectBand (added);
}

void MultiCompEditor::removeSelectedBand()
{
    if (multiProcessor().getNumBands() <= 1)
        return;

    // The crossover belongs to the split, not the band's settings.
    const auto changed = differsFromDefault (MultiCompProcessor::id (selectedBand, ""), { "top" });

    confirmThen ("Delete band " + juce::String (selectedBand + 1) + "?", "Its settings will be lost.", "Delete", changed,
                 [this] { removeBandNow(); });
}

void MultiCompEditor::removeBandNow()
{
    auto& processor = multiProcessor();

    if (processor.getNumBands() <= 1)
        return;

    processor.removeBand (selectedBand);
    selectBand (juce::jmin (selectedBand, processor.getNumBands() - 1));
}

void MultiCompEditor::updateSelection()
{
    const auto numBands = multiProcessor().getNumBands();

    if (selectedBand >= numBands)
    {
        // A preset or a state load has fewer bands.
        selectedBand = numBands - 1;
        graph.setSelectedBand (selectedBand);
    }

    std::vector<ColourTabs::Tab> used;

    for (int band = 0; band < numBands; ++band)
        used.push_back ({ band, multiBandColour (band) });

    tabs.showAddButton = numBands < maxBands;
    tabs.setTabs (std::move (used), selectedBand);

    for (int band = 0; band < maxBands; ++band)
        bandEditors[(size_t) band]->setVisible (band == selectedBand);

    // Phase 4 Wave 2: the drawer's detector EQ follows the selected band tab. Phase 6 round 2: on
    // the Band page, with the band's Detector, Crest and Adaptive.
    drawerTabs.setNames ({ "General", "Band " + juce::String (selectedBand + 1) });

    if (selectedBand != drawerBand)
        showDrawerPage (drawerPage);
    else
        layoutSlopes();

    drawerNotes.repaint();
}

void MultiCompEditor::showDrawerPage (int page)
{
    drawerPage = page;
    drawerBand = selectedBand;
    drawerTabs.setSelected (page);

    const auto bandPage = page == 1;

    for (juce::Component* item : std::initializer_list<juce::Component*> { &attack90Checkbox, &logCheckbox, &drawerOutputKnob,
                                                                           &lookaheadKnob, &latencyLabel, &setAllCaption })
        item->setVisible (! bandPage);

    opticalLabel.setVisible (bandPage);

    for (int i = 0; i < (int) detectorKnobs.size(); ++i)
        detectorKnobs[(size_t) i]->setVisible (bandPage && i / 3 == selectedBand);

    for (int band = 0; band < maxBands; ++band)
    {
        const auto shown = bandPage && band == selectedBand;
        opticalDropdowns[(size_t) band]->setVisible (shown);
        crestKnobs[(size_t) band]->setVisible (shown);
        adaptiveKnobs[(size_t) band]->setVisible (shown);
    }

    shownCrossovers = -1;   // so layoutSlopes shows or hides the slopes for this page
    layoutSlopes();
    drawerNotes.repaint();
}

// Phase 4 Wave 2 (item 25): up to 4 crossovers in mockup 58's column; more in two columns.
void MultiCompEditor::layoutSlopes()
{
    auto& processor = multiProcessor();
    const auto count = processor.getNumBands() - 1;
    const auto type = juce::roundToInt (processor.getApvts().getRawParameterValue ("crossover")->load());
    const auto enabled = type == (int) multicomp::CrossoverType::lr24 || type == (int) multicomp::CrossoverType::lr48;

    if (count != shownCrossovers)
    {
        shownCrossovers = count;
        const auto compact = count > 4;

        for (int i = 0; i < multicomp::maxCrossovers; ++i)
        {
            auto& dropdown = *slopeDropdowns[(size_t) i];

            if (compact)
            {
                const auto column = i / 4, row = i % 4;
                const auto right = slopeX + (column + 1) * (slopeRowWidth / 2);
                dropdown.setBounds (right - slopeCompactDropdownWidth, slopeRowY + row * slopeRowStep, slopeCompactDropdownWidth, slopeRowHeight);
            }
            else
            {
                dropdown.setBounds (slopeX + slopeRowWidth - slopeDropdownWidth, slopeRowY + i * slopeRowStep, slopeDropdownWidth, slopeRowHeight);
            }

            dropdown.setVisible (i < count && drawerPage == 0);   // Phase 6 round 2: General only
        }

        drawerNotes.repaint();
    }

    if (enabled != slopesEnabled)
    {
        slopesEnabled = enabled;

        for (auto& dropdown : slopeDropdowns)
        {
            dropdown->setEnabled (enabled);
            dropdown->setAlpha (enabled ? 1.0f : 0.4f);
            dropdown->setTooltip (enabled ? juce::String {} : juce::String ("Linear and Dynamic phase keep their own shapes"));
        }

        drawerNotes.repaint();
    }
}

void MultiCompEditor::DrawerNotes::paint (juce::Graphics& g)
{
    auto& processor = editor.multiProcessor();
    const auto band = editor.selectedBand;
    const auto colour = multiBandColour (band);
    const auto dot = " " + juce::String::charToString (0x00b7) + " ";
    const auto titleFont = font (Weight::semiBold, 10.5f).withExtraKerningFactor (0.06f);

    // BAND N, DETECTOR EQ and its caption on the Band page; CROSSOVER SLOPES with each row's
    // crossover on General (Phase 6 round 2).
    if (editor.drawerPage == 1)
    {
        juce::AttributedString title;
        title.append ("BAND " + juce::String (band + 1), titleFont, colour);
        title.append (dot + "DETECTOR EQ", titleFont, colours::textSecondary);
        title.draw (g, juce::Rectangle<float> (24.0f, (float) detectorTitleY, 260.0f, 14.0f));

        g.setColour (colours::textSecondary);
        g.setFont (font (Weight::regular, 11.0f));
        g.drawFittedText ("Shapes only what band " + juce::String (band + 1) + "'s detector hears, never its audio. Follows the selected band tab.",
                          juce::Rectangle<int> (24, detectorCaptionY, 260, 30), juce::Justification::topLeft, 2, 1.0f);
        return;
    }

    g.setColour (colours::textSecondary);

    const auto count = processor.getNumBands() - 1;

    if (count <= 0)
        return;

    g.setFont (titleFont);
    g.drawText ("CROSSOVER SLOPES", juce::Rectangle<float> ((float) slopeX, (float) slopeTitleY, 260.0f, 14.0f), juce::Justification::centredLeft, false);

    g.setFont (font (Weight::regular, 13.0f));
    g.setColour (colours::textSecondary.withAlpha (editor.slopesEnabled ? 1.0f : 0.5f));

    for (int i = 0; i < count; ++i)
    {
        const auto& dropdown = *editor.slopeDropdowns[(size_t) i];
        const auto pair = juce::String (i + 1) + juce::String::charToString (0x2013) + juce::String (i + 2);
        const auto text = count > 4 ? pair : pair + dot + fancy::formatHz ((float) processor.bandTopHz (i));
        const auto left = count > 4 ? dropdown.getX() - 38 : slopeX;

        g.drawText (text, juce::Rectangle<int> (left, dropdown.getY(), dropdown.getX() - left - 4, slopeRowHeight), juce::Justification::centredLeft, true);
    }
}

void MultiCompEditor::onTick (float seconds)
{
    constexpr float fallDbPerSecond = 40.0f;

    auto& processor = multiProcessor();

    // Phase 4 Wave 1: Learn's progress, and the crossovers once it has heard enough.
    {
        const auto progress = processor.getLearnProgress();

        if (progress >= 1.0f)
        {
            processor.applyLearning();
            learnButton.setText ("Learn");
        }
        else if (progress >= 0.0f)
        {
            learnButton.setText ("Listening " + juce::String (juce::roundToInt (progress * 100.0f)) + " %");
        }
    }

    updateSelection();

    std::array<float, maxBands> reductions {};

    for (int band = 0; band < maxBands; ++band)
        reductions[(size_t) band] = processor.takeGainReduction (band);

    bandEditors[(size_t) selectedBand]->update (tabs.getEndX() + 10, reductions[(size_t) selectedBand], seconds);

    for (size_t band = 0; band < reductions.size(); ++band)
        displayed[band] = juce::jmax (reductions[band], displayed[band] - fallDbPerSecond * seconds);

    graph.update (displayed);
    outMeter.update (processor.outputMeter, seconds);

    // Phase 4 Wave 2 (item 26): read every tick, so the FIFO never fills while the spectrum shows.
    if (const auto count = processor.popHistory (historyScratch.data(), (int) historyScratch.size()); count > 0)
        graph.pushHistory (historyScratch.data(), count);

    if (drawer.isVisible())
    {
        latencyLabel.setText ("latency " + juce::String (processor.getLatencySamples()) + " samples", juce::dontSendNotification);
        drawerNotes.repaint(); // the crossover frequencies can move
    }
}

void MultiCompEditor::showPreview (bool drawerOpen)
{
    stopUpdates();

    const auto bandValue = [this] (int band, const char* suffix, float value) { setValue (parameter (MultiCompProcessor::id (band, suffix)), value); };

    constexpr float thresholds[] { -24.0f, -18.0f, -28.0f, -32.0f };

    for (int band = 0; band < 4; ++band)
        bandValue (band, "thr", thresholds[band]);

    bandValue (1, "ratio", 3.0f);
    bandValue (1, "gain", 2.0f);
    bandValue (1, "mk", 1.0f);

    // Phase 4 Wave 2 (mockup 58): band 2 looks 2 ms ahead, with its detector high-passed at
    // 80 Hz and tilted up 1.5 dB/oct, and crossover 2 is LR 48.
    bandValue (1, "look", 2.0f);
    bandValue (1, "dhp", 80.0f);
    bandValue (1, "tilt", 1.5f);
    setValue (parameter (MultiCompProcessor::slopeId (1)), 1.0f);

    // Phase 2.1 U: panel 4's upward row, Depth and Time.
    bandValue (1, "up", 1.0f);
    bandValue (1, "uthr", -42.0f);
    bandValue (1, "uratio", 3.0f);
    bandValue (1, "lift", 12.0f);
    bandValue (1, "floor", -70.0f);
    setValue (parameter ("depth"), 75.0f);

    setValue (parameter ("wet"), -1.5f);

    selectBand (1);

    displayed = { 2.2f, 4.1f, 1.3f, 0.6f };

    graph.showPreviewSpectrum();
    graph.update (displayed);
    bandEditors[1]->update (tabs.getEndX() + 10, 4.1f, 0.0f);
    bandEditors[1]->showLevels (-18.0f, -17.0f, 4.1f);
    outMeter.show (-6.0f, -4.2f);

    // Phase 3 Q2.6: the drawer with a lookahead set.
    if (drawerOpen)
    {
        setValue (parameter ("lookahead"), 2.0f);
        setValue (parameter ("crossover"), 0.0f);   // the slopes act in the LR types only
        latencyLabel.setText ("latency 96 samples", juce::dontSendNotification);
    }

    updateSelection();
    drawer.setVisible (drawerOpen);
}

void MultiCompEditor::showBandPagePreview()
{
    showPreview (true);
    showDrawerPage (1);
}

void MultiCompEditor::showHistoryPreview()
{
    showPreview (false);
    graph.showPreviewHistory();
}

void MultiCompEditor::showChannelPreview()
{
    showPreview (false);
    setValue (parameter (MultiCompProcessor::id (1, "chan")), 3.0f); // Mid, as in the mockup
    graph.update (displayed);
    bandEditors[1]->update (tabs.getEndX() + 10, 4.1f, 0.0f);
}

juce::Colour MultiCompEditor::getAccentColour()
{
    return multiBandColour (selectedBand);
}

std::vector<ShellEditor::PopupOpener> MultiCompEditor::getPopupOpeners()
{
    auto openers = ShellEditor::getPopupOpeners();
    openers.push_back ({ "dropdown-detector", [this] { detectorDropdown.click(); } });
    openers.push_back ({ "dropdown-crossover", [this] { crossoverDropdown.click(); } });
    openers.push_back ({ "sidechain-notice", [this] { forceSidechainNotice (true); } });
    openers.push_back ({ "delete-band", [this] { confirmThen ("Delete band " + juce::String (selectedBand + 1) + "?", "Its settings will be lost.", "Delete", true, [] {}); } });
    openers.push_back ({ "tooltip-ratio", [this] { auto& knob = bandEditors[(size_t) selectedBand]->getRatioKnob(); showTip (knob, knob.getTooltip()); } });
    openers.push_back ({ "value-threshold", [this] { bandEditors[(size_t) selectedBand]->getThresholdFader().openValueEditor(); } });

    // Phase 4 Wave 2, mockup 58 panel 1. Last, as it picks LR 24: the slopes are dimmed in Dynamic phase.
    openers.push_back ({ "slope-menu", [this]
                         {
                             setValue (parameter ("crossover"), 0.0f);
                             graph.showSlopeMenuFor (1);
                         } });
    return openers;
}
