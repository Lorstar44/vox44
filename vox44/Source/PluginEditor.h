#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

// Look: dark hardware-style panel, amber pointers, bipolar value arcs.
class Vox44LookAndFeel : public juce::LookAndFeel_V4
{
public:
    Vox44LookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;

    static juce::Colour amber() { return juce::Colour (0xfff2b134); }
};

class Vox44Editor : public juce::AudioProcessorEditor
{
public:
    explicit Vox44Editor (Vox44Processor&);
    ~Vox44Editor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        juce::Slider slider;
        juce::String title;
        juce::Rectangle<int> titleArea;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void setupKnob (Knob&, const juce::String& title, const char* paramId, bool bipolar);

    Vox44Processor& processor;
    Vox44LookAndFeel lnf;
    Knob pitch, formant, mix;
    juce::ToggleButton linkButton { "LINK" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> linkAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Vox44Editor)
};
