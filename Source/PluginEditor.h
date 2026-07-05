#pragma once

#include "JuceIncludes.h"
#include "PluginProcessor.h"

//==============================================================================
/** Interactive "head" pad. Two modes:
      Top  : drag around the head from above  -> azimuth + distance
      Side : drag around the head from the side -> elevation + distance
    Mouse wheel zooms (changes the distance shown at the pad edge), so very
    near settings (e.g. 0.1 m) get plenty of room near the centre. */
class PositionPad : public juce::Component
{
public:
    enum Mode { Top, Side };

    PositionPad (Mode m,
                 juce::AudioParameterFloat& angleParam,
                 juce::AudioParameterFloat& distParam,
                 float* viewMaxDist,
                 juce::AudioParameterFloat* azimuthForSide = nullptr);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    std::function<void()> onZoom;   // notify editor to repaint siblings

    // Measured source distances (metres) of the loaded set, drawn as rings.
    void setMeasuredDistances (const std::vector<float>* d) { measuredDists = d; }

private:
    void setFromMouse (juce::Point<float> p);
    juce::Point<float> sourcePoint (juce::Rectangle<float> area) const;
    void drawMeasuredRings (juce::Graphics&, juce::Point<float> c, float R) const;
    float frontBackSign() const;        // Side: +1 in front, -1 behind (from azimuth)

    Mode mode;

    juce::AudioParameterFloat& angle;   // azimuth (Top) or elevation (Side)
    juce::AudioParameterFloat& dist;
    float* viewMax;                     // shared zoom (max distance at edge)
    juce::AudioParameterFloat* azForSide = nullptr;  // azimuth ref (Side only)
    const std::vector<float>* measuredDists = nullptr;
    float minDist = 0.1f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PositionPad)
};

//==============================================================================
class NearFieldBinauralEditor : public juce::AudioProcessorEditor,
                                private juce::Timer
{
public:
    explicit NearFieldBinauralEditor (NearFieldBinauralProcessor&);
    ~NearFieldBinauralEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct Knob
    {
        juce::Slider slider;
        juce::Label  label;
        std::unique_ptr<SliderAttachment> attach;
    };
    void makeKnob (Knob&, const juce::String& paramID, const juce::String& text);
    void refreshHrtfLabel();

    NearFieldBinauralProcessor& proc;

    float viewMaxDist = 2.0f;           // zoom state, shared by both pads
    std::vector<float> measuredDists;   // measured distances of the loaded set

    PositionPad topPad, sidePad;

    // Editable numeric fields (double-click to type) — Premiere's own parameter
    // list is slider/keyframe only, so exact values are entered here.
    juce::Slider azSlider, elSlider, distSlider;
    juce::Label  azLabel,  elLabel,  distLabel;
    std::unique_ptr<SliderAttachment> azAttach, elAttach, distAttach;

    Knob proxKnob, wetKnob, inKnob;

    juce::ToggleButton autoGainButton { "Auto Gain (distance loudness)" };
    std::unique_ptr<ButtonAttachment> autoGainAttach;

    juce::TextButton loadButton   { "Load SOFA..." };
    juce::TextButton folderButton { "SOFA folder..." };
    juce::TextButton synthButton  { "Synthetic" };
    juce::Label      hrtfLabel;
    juce::Label      readout;

    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NearFieldBinauralEditor)
};
