#include "PluginEditor.h"

//==============================================================================
Vox44LookAndFeel::Vox44LookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId,       juce::Colour (0xffe9e4d8));
    setColour (juce::Slider::textBoxOutlineColourId,    juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff0d0d0f));
    setColour (juce::Slider::textBoxHighlightColourId,  amber().withAlpha (0.4f));
    setColour (juce::TextEditor::backgroundColourId,    juce::Colour (0xff0d0d0f));
    setColour (juce::TextEditor::textColourId,          juce::Colour (0xffe9e4d8));
    setColour (juce::TextEditor::outlineColourId,       amber());
    setColour (juce::TextEditor::focusedOutlineColourId, amber());
    setColour (juce::CaretComponent::caretColourId,     amber());
}

void Vox44LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                         float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (4.f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float angle = startAngle + sliderPos * (endAngle - startAngle);
    const bool bipolar = (bool) slider.getProperties() ["bipolar"];

    // track
    const float arcR = radius - 3.f;
    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.f, startAngle, endAngle, true);
    g.setColour (juce::Colour (0xff2a2a2e));
    g.strokePath (track, juce::PathStrokeType (4.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // value arc
    const float from = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
    if (std::abs (angle - from) > 0.001f)
    {
        juce::Path value;
        value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.f, juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (amber());
        g.strokePath (value, juce::PathStrokeType (4.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // body
    const float bodyR = radius * 0.72f;
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillEllipse (centre.x - bodyR - 1.5f, centre.y - bodyR + 3.5f, bodyR * 2.f + 3.f, bodyR * 2.f + 3.f); // drop shadow
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff4a4a50), centre.x - bodyR * 0.5f, centre.y - bodyR * 0.8f,
                                             juce::Colour (0xff131316), centre.x + bodyR * 0.6f, centre.y + bodyR, true));
    g.fillEllipse (centre.x - bodyR, centre.y - bodyR, bodyR * 2.f, bodyR * 2.f);
    g.setColour (juce::Colour (0xff6a6a72).withAlpha (0.55f));
    g.drawEllipse (centre.x - bodyR, centre.y - bodyR, bodyR * 2.f, bodyR * 2.f, 1.2f);

    // pointer
    juce::Path pointer;
    pointer.addRoundedRectangle (-2.2f, -bodyR + 5.f, 4.4f, bodyR * 0.5f, 2.f);
    g.setColour (amber());
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
}

void Vox44LookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.f);
    const bool on = b.getToggleState();

    g.setColour (juce::Colour (0xff0d0d0f));
    g.fillRoundedRectangle (r, 4.f);
    g.setColour (on ? amber() : juce::Colour (0xff3a3a40));
    g.drawRoundedRectangle (r, 4.f, highlighted ? 1.8f : 1.2f);

    const float led = 8.f;
    auto ledArea = juce::Rectangle<float> (r.getX() + 7.f, r.getCentreY() - led * 0.5f, led, led);
    g.setColour (on ? amber() : juce::Colour (0xff2a2a2e));
    g.fillEllipse (ledArea);
    if (on)
    {
        g.setColour (amber().withAlpha (0.35f));
        g.fillEllipse (ledArea.expanded (3.f));
    }

    g.setColour (on ? juce::Colour (0xffe9e4d8) : juce::Colour (0xff8d8a82));
    g.setFont (juce::FontOptions (11.f, juce::Font::bold));
    g.drawText (b.getButtonText(), r.withTrimmedLeft (20.f).toNearestInt(), juce::Justification::centredLeft);
}

//==============================================================================
Vox44Editor::Vox44Editor (Vox44Processor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setLookAndFeel (&lnf);
    setupKnob (pitch,   "PITCH",   ids::pitch,   true);
    setupKnob (formant, "FORMANT", ids::formant, true);
    setupKnob (mix,     "MIX",     ids::mix,     false);

    addAndMakeVisible (linkButton);
    linkButton.setTooltip ("Formant follows pitch (natural speed-change voice)");
    linkAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (processor.apvts, ids::link, linkButton);

    setSize (540, 330);
}

Vox44Editor::~Vox44Editor()
{
    setLookAndFeel (nullptr);
}

void Vox44Editor::setupKnob (Knob& k, const juce::String& title, const char* paramId, bool bipolar)
{
    k.title = title;
    k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 96, 24);
    k.slider.setTextBoxIsEditable (true);
    k.slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    k.slider.getProperties().set ("bipolar", bipolar);
    k.slider.setMouseDragSensitivity (180);
    addAndMakeVisible (k.slider);
    k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, paramId, k.slider);
}

void Vox44Editor::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff222226), 0.f, 0.f,
                                             juce::Colour (0xff111113), 0.f, area.getHeight(), false));
    g.fillAll();

    // inner panel
    auto panel = area.reduced (14.f);
    g.setColour (juce::Colour (0xff17171a));
    g.fillRoundedRectangle (panel, 10.f);
    g.setColour (juce::Colour (0xff34343a));
    g.drawRoundedRectangle (panel, 10.f, 1.5f);

    // header
    g.setColour (Vox44LookAndFeel::amber());
    g.setFont (juce::FontOptions (28.f, juce::Font::bold));
    g.drawText ("VOX 44", 34, 26, 220, 34, juce::Justification::centredLeft);
    g.setColour (juce::Colour (0xff8d8a82));
    g.setFont (juce::FontOptions (11.f));
    g.drawText ("pitch + formant   ·   by Lorstar44", 36, 58, 260, 16, juce::Justification::centredLeft);

    // knob titles
    g.setColour (juce::Colour (0xffe9e4d8));
    g.setFont (juce::FontOptions (13.f, juce::Font::bold));
    for (auto* k : { &pitch, &formant, &mix })
        g.drawText (k->title, k->titleArea, juce::Justification::centred);

    // thin rule under header
    g.setColour (juce::Colour (0xff2a2a2e));
    g.drawLine (34.f, 84.f, area.getWidth() - 34.f, 84.f, 1.f);
}

void Vox44Editor::resized()
{
    const int colW = 150, gap = 10;
    const int total = colW * 3 + gap * 2;
    int x = (getWidth() - total) / 2;
    const int top = 96;

    for (auto* k : { &pitch, &formant, &mix })
    {
        k->titleArea = { x, top, colW, 18 };
        k->slider.setBounds (x, top + 22, colW, 190);   // knob + text box below
        x += colW + gap;
    }

    // link switch sits in the header, top right
    linkButton.setBounds (getWidth() - 34 - 64, 38, 64, 22);
}
