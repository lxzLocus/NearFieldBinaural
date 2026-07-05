#include "PluginEditor.h"
#include <cmath>

namespace
{
    constexpr float kPi = 3.14159265358979323846f;
    // The minimum distance maps to this ring radius (not the dead centre), so
    // azimuth/elevation stay draggable even at the closest distance.
    constexpr float kInner = 0.16f;
}

//==============================================================================
PositionPad::PositionPad (Mode m,
                          juce::AudioParameterFloat& angleParam,
                          juce::AudioParameterFloat& distParam,
                          float* viewMaxDist,
                          juce::AudioParameterFloat* azimuthForSide)
    : mode (m), angle (angleParam), dist (distParam), viewMax (viewMaxDist),
      azForSide (azimuthForSide)
{
    minDist = dist.getNormalisableRange().start;
}

void PositionPad::drawMeasuredRings (juce::Graphics& g, juce::Point<float> c, float R) const
{
    if (measuredDists == nullptr || measuredDists->size() < 2)
        return;   // only meaningful for multi-distance (near-field) sets

    g.setFont (9.0f);
    for (float d : *measuredDists)
    {
        const float tt = (d - minDist) / (*viewMax - minDist);
        if (tt < 0.0f || tt > 1.0f) continue;
        const float ring = kInner + (1.0f - kInner) * tt;
        g.setColour (juce::Colour (0x8055d29a));   // greenish = real measured distance
        g.drawEllipse (c.x - R * ring, c.y - R * ring, 2 * R * ring, 2 * R * ring, 1.4f);
    }
}

float PositionPad::frontBackSign() const
{
    if (azForSide == nullptr) return 1.0f;
    return (std::cos (azForSide->get() * kPi / 180.0f) < 0.0f) ? -1.0f : 1.0f;
}

juce::Point<float> PositionPad::sourcePoint (juce::Rectangle<float> area) const
{
    const auto c = area.getCentre();
    const float R = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 8.0f;
    const float tt = juce::jlimit (0.0f, 1.0f, (dist.get() - minDist) / (*viewMax - minDist));
    const float r  = kInner + (1.0f - kInner) * tt;   // minDist -> inner ring, not centre

    if (mode == Top)
    {
        const float a = angle.get() * kPi / 180.0f;      // 0=front(up), +90=left
        return { c.x - r * R * std::sin (a), c.y - r * R * std::cos (a) };
    }
    // Side: polar. Front(+)=right, back(-)=left (from azimuth); up = top.
    const float e = angle.get() * kPi / 180.0f;   // 0=ear level, +=up
    return { c.x + frontBackSign() * r * R * std::cos (e), c.y - r * R * std::sin (e) };
}

void PositionPad::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();

    g.setColour (juce::Colour (0xff141821));
    g.fillRoundedRectangle (area, 10.0f);

    if (mode == Top)
    {
        const auto c = area.getCentre();
        const float R = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 8.0f;

        g.setFont (10.0f);
        for (float rr : { 1.0f, 0.66f, 0.33f })
        {
            const float ring = kInner + (1.0f - kInner) * rr;
            g.setColour (juce::Colour (0xff2b3140));
            g.drawEllipse (c.x - R * ring, c.y - R * ring, 2 * R * ring, 2 * R * ring, 1.0f);
            g.setColour (juce::Colour (0xff566079));
            const float metres = minDist + rr * (*viewMax - minDist);
            g.drawText (juce::String (metres, 2) + "m",
                        (int) (c.x - 18), (int) (c.y - R * ring - 12), 36, 12,
                        juce::Justification::centred);
        }
        g.setColour (juce::Colour (0xff2b3140));
        g.drawEllipse (c.x - R * kInner, c.y - R * kInner, 2 * R * kInner, 2 * R * kInner, 1.0f);
        drawMeasuredRings (g, c, R);

        g.setColour (juce::Colour (0xff232838));
        g.drawLine (c.x, c.y - R, c.x, c.y + R, 1.0f);
        g.drawLine (c.x - R, c.y, c.x + R, c.y, 1.0f);
        g.setColour (juce::Colours::grey);
        g.setFont (11.0f);
        g.drawText ("FRONT", (int) (c.x - 40), (int) (c.y - R - 1), 80, 14, juce::Justification::centred);
        g.drawText ("back",  (int) (c.x - 40), (int) (c.y + R - 13), 80, 14, juce::Justification::centred);
        g.drawText ("L", (int) (c.x - R + 1), (int) (c.y - 7), 14, 14, juce::Justification::centred);
        g.drawText ("R", (int) (c.x + R - 15), (int) (c.y - 7), 14, 14, juce::Justification::centred);

        const float rh = 0.16f * R;
        g.setColour (juce::Colour (0xff3d7bd6));
        g.fillEllipse (c.x - rh, c.y - rh, 2 * rh, 2 * rh);
        juce::Path nose;
        nose.addTriangle (c.x, c.y - rh - rh * 0.55f, c.x - rh * 0.35f, c.y - rh * 0.7f,
                          c.x + rh * 0.35f, c.y - rh * 0.7f);
        g.fillPath (nose);

        const auto s = sourcePoint (area);
        g.setColour (juce::Colour (0x66ffd54a));
        g.drawLine (c.x, c.y, s.x, s.y, 1.5f);
        g.setColour (juce::Colour (0xffffd54a));
        g.fillEllipse (s.x - 8, s.y - 8, 16, 16);
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.drawEllipse (s.x - 8, s.y - 8, 16, 16, 1.0f);
    }
    else // Side: polar, front = right, up = top
    {
        const auto c = area.getCentre();
        const float R = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 8.0f;
        const float elMin = angle.getNormalisableRange().start;   // -40
        const float elMax = angle.getNormalisableRange().end;     //  90

        // Colour-coded usable elevation wedge (JUCE pie angles: 0 = up/12 o'clock,
        // clockwise). Front source -> right side; behind -> mirrored to the left.
        const float fb = frontBackSign();
        const float f0 = kPi * 0.5f - elMax * kPi / 180.0f;   // el=+90 -> up
        const float f1 = kPi * 0.5f - elMin * kPi / 180.0f;   // el=-40 -> below-front
        const float aFrom = (fb >= 0.0f) ? f0 : (2.0f * kPi - f1);
        const float aTo   = (fb >= 0.0f) ? f1 : (2.0f * kPi - f0);
        juce::Path wedge;
        wedge.addPieSegment (c.x - R, c.y - R, 2 * R, 2 * R, aFrom, aTo, 0.0f);
        g.setColour (juce::Colour (0x263d7bd6));   // translucent fill = draggable area
        g.fillPath (wedge);
        g.setColour (juce::Colour (0x553d7bd6));
        g.strokePath (wedge, juce::PathStrokeType (1.0f));

        // Distance rings + labels.
        g.setFont (10.0f);
        for (float rr : { 1.0f, 0.66f, 0.33f })
        {
            const float ring = kInner + (1.0f - kInner) * rr;
            g.setColour (juce::Colour (0xff2b3140));
            g.drawEllipse (c.x - R * ring, c.y - R * ring, 2 * R * ring, 2 * R * ring, 1.0f);
            g.setColour (juce::Colour (0xff566079));
            g.drawText (juce::String (minDist + rr * (*viewMax - minDist), 2) + "m",
                        (int) (c.x - 18), (int) (c.y - R * ring - 12), 36, 12, juce::Justification::centred);
        }
        g.setColour (juce::Colour (0xff2b3140));
        g.drawEllipse (c.x - R * kInner, c.y - R * kInner, 2 * R * kInner, 2 * R * kInner, 1.0f);
        drawMeasuredRings (g, c, R);

        g.setColour (juce::Colour (0xff232838));
        g.drawLine (c.x, c.y - R, c.x, c.y + R, 1.0f);
        g.drawLine (c.x - R, c.y, c.x + R, c.y, 1.0f);
        g.setColour (juce::Colours::grey);
        g.setFont (11.0f);
        g.drawText ("FRONT", (int) (c.x + R - 52), (int) (c.y - 15), 52, 14, juce::Justification::centredRight);
        g.drawText ("back",  (int) (c.x - R), (int) (c.y - 15), 52, 14, juce::Justification::centredLeft);
        g.drawText ("UP",   (int) (c.x - 20), (int) (c.y - R - 1), 40, 14, juce::Justification::centred);
        g.drawText ("down", (int) (c.x - 20), (int) (c.y + R - 13), 40, 14, juce::Justification::centred);

        const float rh = 0.16f * R;
        g.setColour (juce::Colour (0xff3d7bd6));
        g.fillEllipse (c.x - rh, c.y - rh, 2 * rh, 2 * rh);
        juce::Path nose;  // pointing right (front)
        nose.addTriangle (c.x + rh + rh * 0.55f, c.y, c.x + rh * 0.7f, c.y - rh * 0.35f,
                          c.x + rh * 0.7f, c.y + rh * 0.35f);
        g.fillPath (nose);

        const auto s = sourcePoint (area);
        g.setColour (juce::Colour (0x66ffd54a));
        g.drawLine (c.x, c.y, s.x, s.y, 1.5f);
        g.setColour (juce::Colour (0xffffd54a));
        g.fillEllipse (s.x - 8, s.y - 8, 16, 16);
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.drawEllipse (s.x - 8, s.y - 8, 16, 16, 1.0f);
    }

    // Zoom hint.
    g.setColour (juce::Colour (0xff566079));
    g.setFont (10.0f);
    g.drawText ("wheel = zoom (edge " + juce::String (*viewMax, 1) + "m)",
                area.removeFromBottom (14).toNearestInt(), juce::Justification::centred);
}

void PositionPad::setFromMouse (juce::Point<float> p)
{
    auto area = getLocalBounds().toFloat();

    if (mode == Top)
    {
        const auto c = area.getCentre();
        const float R = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 8.0f;
        const float dx = (p.x - c.x) / R;
        const float dy = (p.y - c.y) / R;
        const float r  = juce::jlimit (0.0f, 1.0f, std::sqrt (dx * dx + dy * dy));
        const float aDeg = std::atan2 (-dx, -dy) * 180.0f / kPi;   // 0=front,+90=left
        angle.setValueNotifyingHost (angle.convertTo0to1 (aDeg));
        const float tt = juce::jlimit (0.0f, 1.0f, (r - kInner) / (1.0f - kInner));
        dist.setValueNotifyingHost (dist.convertTo0to1 (minDist + tt * (*viewMax - minDist)));
    }
    else // Side: polar (front = right, up = top)
    {
        const auto c = area.getCentre();
        const float R = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 8.0f;
        const float dx = (p.x - c.x) / R;
        const float dy = (p.y - c.y) / R;
        const float r  = juce::jlimit (0.0f, 1.0f, std::sqrt (dx * dx + dy * dy));
        // Measure elevation from the active (front/back) horizontal side.
        float eDeg = std::atan2 (-dy, frontBackSign() * dx) * 180.0f / kPi;
        eDeg = juce::jlimit (angle.getNormalisableRange().start,
                             angle.getNormalisableRange().end, eDeg);
        angle.setValueNotifyingHost (angle.convertTo0to1 (eDeg));
        const float tt = juce::jlimit (0.0f, 1.0f, (r - kInner) / (1.0f - kInner));
        dist.setValueNotifyingHost (dist.convertTo0to1 (minDist + tt * (*viewMax - minDist)));
    }
    repaint();
}

void PositionPad::mouseDown (const juce::MouseEvent& e) { setFromMouse (e.position); }
void PositionPad::mouseDrag (const juce::MouseEvent& e) { setFromMouse (e.position); }

void PositionPad::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const float f = (w.deltaY > 0.0f) ? 0.88f : 1.0f / 0.88f;   // up = zoom in
    *viewMax = juce::jlimit (juce::jmax (0.1f, minDist + 0.03f), 5.0f, *viewMax * f);
    if (onZoom) onZoom();
    repaint();
}

//==============================================================================
NearFieldBinauralEditor::NearFieldBinauralEditor (NearFieldBinauralProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      topPad  (PositionPad::Top,
               *static_cast<juce::AudioParameterFloat*> (p.apvts.getParameter ("az")),
               *static_cast<juce::AudioParameterFloat*> (p.apvts.getParameter ("dist")),
               &viewMaxDist),
      sidePad (PositionPad::Side,
               *static_cast<juce::AudioParameterFloat*> (p.apvts.getParameter ("el")),
               *static_cast<juce::AudioParameterFloat*> (p.apvts.getParameter ("dist")),
               &viewMaxDist,
               static_cast<juce::AudioParameterFloat*> (p.apvts.getParameter ("az")))
{
    addAndMakeVisible (topPad);
    addAndMakeVisible (sidePad);
    topPad .onZoom = [this] { sidePad.repaint(); };
    sidePad.onZoom = [this] { topPad .repaint(); };
    topPad .setMeasuredDistances (&measuredDists);
    sidePad.setMeasuredDistances (&measuredDists);

    auto setupField = [this] (juce::Slider& s, juce::Label& l, const juce::String& name)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 74, 20);
        addAndMakeVisible (s);
        l.setText (name, juce::dontSendNotification);
        l.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (l);
    };
    setupField (azSlider,   azLabel,   "Azimuth");
    setupField (elSlider,   elLabel,   "Elevation");
    setupField (distSlider, distLabel, "Distance");
    azAttach   = std::make_unique<SliderAttachment> (proc.apvts, "az",   azSlider);
    elAttach   = std::make_unique<SliderAttachment> (proc.apvts, "el",   elSlider);
    distAttach = std::make_unique<SliderAttachment> (proc.apvts, "dist", distSlider);

    makeKnob (proxKnob, "prox",   "Proximity");
    makeKnob (wetKnob,  "wet",    "Wet");
    makeKnob (inKnob,   "ingain", "In Gain");

    addAndMakeVisible (autoGainButton);
    autoGainAttach = std::make_unique<ButtonAttachment> (proc.apvts, "autogain", autoGainButton);

    addAndMakeVisible (loadButton);
    addAndMakeVisible (folderButton);
    addAndMakeVisible (synthButton);
    addAndMakeVisible (hrtfLabel);
    hrtfLabel.setJustificationType (juce::Justification::centredLeft);
    hrtfLabel.setColour (juce::Label::textColourId, juce::Colours::aquamarine);

    addAndMakeVisible (readout);
    readout.setJustificationType (juce::Justification::centred);
    readout.setColour (juce::Label::textColourId, juce::Colours::white);

    loadButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> (
            "Select a .sofa (or .hrir) file", juce::File(), "*.sofa;*.hrir");
        chooser->launchAsync (juce::FileBrowserComponent::openMode
                            | juce::FileBrowserComponent::canSelectFiles,
            [this] (const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (f.existsAsFile())
                {
                    juce::String err;
                    if (! proc.loadHrtfPath (f, err))
                        juce::NativeMessageBox::showMessageBoxAsync (
                            juce::MessageBoxIconType::WarningIcon, "Load failed", err);
                    refreshHrtfLabel();
                }
            });
    };

    folderButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> (
            "Select a folder containing .sofa files", juce::File());
        chooser->launchAsync (juce::FileBrowserComponent::openMode
                            | juce::FileBrowserComponent::canSelectDirectories,
            [this] (const juce::FileChooser& fc)
            {
                const auto d = fc.getResult();
                if (d.isDirectory())
                {
                    juce::String err;
                    if (! proc.loadSofaFolder (d, err))
                        juce::NativeMessageBox::showMessageBoxAsync (
                            juce::MessageBoxIconType::WarningIcon, "Load failed", err);
                    refreshHrtfLabel();
                }
            });
    };

    synthButton.onClick = [this] { proc.useSyntheticHrtf(); refreshHrtfLabel(); };

    refreshHrtfLabel();
    setOpaque (true);                 // always fill our own background
    // Fixed size: Premiere Pro mishandles resizable VST3 editors (opens them at
    // a tiny/empty size, especially once keyframes exist). A generous fixed size
    // keeps the pads large; use the wheel-zoom for fine near-distance control.
    setResizable (false, false);
    setSize (820, 680);
    startTimerHz (30);
}

NearFieldBinauralEditor::~NearFieldBinauralEditor() { stopTimer(); }

void NearFieldBinauralEditor::makeKnob (Knob& k, const juce::String& id, const juce::String& text)
{
    k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 74, 18);
    addAndMakeVisible (k.slider);

    k.label.setText (text, juce::dontSendNotification);
    k.label.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (k.label);

    k.attach = std::make_unique<SliderAttachment> (proc.apvts, id, k.slider);
}

void NearFieldBinauralEditor::refreshHrtfLabel()
{
    hrtfLabel.setText ("HRTF: " + proc.getHrtfName(), juce::dontSendNotification);
}

void NearFieldBinauralEditor::timerCallback()
{
    // Keep the measured-distance rings in sync with the loaded set.
    const auto md = proc.getMeasuredDistances();
    if ((int) measuredDists.size() != md.size())
    {
        measuredDists.assign (md.begin(), md.end());
    }
    else
    {
        for (int i = 0; i < md.size(); ++i) measuredDists[(size_t) i] = md[i];
    }

    // Repaint the whole editor every tick. Some hosts (Premiere Pro) show a
    // black GUI unless the plugin actively drives its own drawing each frame,
    // e.g. while keyframing/automation updates the Effect Controls panel.
    repaint();

    const float az = static_cast<juce::AudioParameterFloat*> (proc.apvts.getParameter ("az"))->get();
    const float el = static_cast<juce::AudioParameterFloat*> (proc.apvts.getParameter ("el"))->get();
    const float d  = static_cast<juce::AudioParameterFloat*> (proc.apvts.getParameter ("dist"))->get();
    const juce::String deg = juce::String::fromUTF8 ("\xc2\xb0");
    juce::String txt;
    txt << "Az " << juce::String (juce::roundToInt (az)) << deg
        << "   El " << juce::String (juce::roundToInt (el)) << deg
        << "   Dist " << juce::String (d, 2) << " m";
    readout.setText (txt, juce::dontSendNotification);
}

void NearFieldBinauralEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff20242b));
    g.setColour (juce::Colours::white);
    g.setFont (18.0f);
    g.drawText ("NearField Binaural", 12, 8, 400, 24, juce::Justification::left);
    g.setColour (juce::Colours::grey);
    g.setFont (12.0f);
    g.drawText ("Left = top view (azimuth).  Right = side view (elevation).  Drag to place, wheel to zoom.",
                12, 30, getWidth() - 24, 18, juce::Justification::left);
}

void NearFieldBinauralEditor::resized()
{
    auto area = getLocalBounds().reduced (12);
    area.removeFromTop (40);   // title

    // Bottom-up fixed rows.
    auto buttonRow = area.removeFromBottom (30);
    loadButton  .setBounds (buttonRow.removeFromLeft (110));
    buttonRow.removeFromLeft (6);
    folderButton.setBounds (buttonRow.removeFromLeft (110));
    buttonRow.removeFromLeft (6);
    synthButton .setBounds (buttonRow.removeFromLeft (90));
    buttonRow.removeFromLeft (10);
    hrtfLabel   .setBounds (buttonRow);

    area.removeFromBottom (6);
    autoGainButton.setBounds (area.removeFromBottom (26).removeFromLeft (220));

    area.removeFromBottom (6);
    {
        auto knobRow = area.removeFromBottom (92);
        Knob* knobs[] = { &proxKnob, &wetKnob, &inKnob };
        const int w = knobRow.getWidth() / 3;
        for (auto* k : knobs)
        {
            auto col = knobRow.removeFromLeft (w);
            k->label .setBounds (col.removeFromTop (18));
            k->slider.setBounds (col.reduced (4));
        }
    }

    area.removeFromBottom (4);
    {
        auto row = area.removeFromBottom (26);
        distLabel .setBounds (row.removeFromLeft (72));
        distSlider.setBounds (row);
    }
    {
        auto row = area.removeFromBottom (26);
        elLabel .setBounds (row.removeFromLeft (72));
        elSlider.setBounds (row);
    }
    {
        auto row = area.removeFromBottom (26);
        azLabel .setBounds (row.removeFromLeft (72));
        azSlider.setBounds (row);
    }

    area.removeFromBottom (2);
    readout.setBounds (area.removeFromBottom (22));

    area.removeFromBottom (6);

    // Remaining space: two square pads side by side.
    const int gap = 12;
    auto left  = area.removeFromLeft ((area.getWidth() - gap) / 2);
    area.removeFromLeft (gap);
    auto right = area;

    const float sTop  = juce::jmin (left.getWidth(),  left.getHeight());
    const float sSide = juce::jmin (right.getWidth(), right.getHeight());
    topPad .setBounds (left .withSizeKeepingCentre ((int) sTop,  (int) sTop));
    sidePad.setBounds (right.withSizeKeepingCentre ((int) sSide, (int) sSide));
}
