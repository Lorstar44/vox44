#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    // keeps the wet signal from ever exceeding 0 dBFS; transparent below 0.9
    inline float softLimit (float x) noexcept
    {
        const float a = std::abs (x);
        if (a <= 0.9f) return x;
        const float y = 0.9f + 0.1f * std::tanh ((a - 0.9f) / 0.1f);
        return x < 0.f ? -y : y;
    }

    juce::String semitoneText (float v)
    {
        return (v > 0.005f ? "+" : "") + juce::String (v, 1) + " st";
    }

    float parseNumber (const juce::String& t)
    {
        return t.retainCharacters ("+-0123456789.").getFloatValue();
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout Vox44Processor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto semis = AudioParameterFloatAttributes()
                     .withStringFromValueFunction ([] (float v, int) { return semitoneText (v); })
                     .withValueFromStringFunction ([] (const String& t) { return parseNumber (t); });

    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::pitch, 1 }, "Pitch",
                                                       NormalisableRange<float> (-12.f, 12.f, 0.01f), 0.f, semis));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::formant, 1 }, "Formant",
                                                       NormalisableRange<float> (-12.f, 12.f, 0.01f), 0.f, semis));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::mix, 1 }, "Mix",
                                                       NormalisableRange<float> (0.f, 1.f, 0.001f), 1.f,
                                                       AudioParameterFloatAttributes()
                                                           .withStringFromValueFunction ([] (float v, int) { return String (juce::roundToInt (v * 100.f)) + " %"; })
                                                           .withValueFromStringFunction ([] (const String& t) { return jlimit (0.f, 1.f, parseNumber (t) / 100.f); })));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::link, 1 }, "Link", false));
    return layout;
}

Vox44Processor::Vox44Processor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "VOX44", createLayout())
{
    pitchParam   = apvts.getRawParameterValue (ids::pitch);
    formantParam = apvts.getRawParameterValue (ids::formant);
    mixParam     = apvts.getRawParameterValue (ids::mix);
    linkParam    = apvts.getRawParameterValue (ids::link);
}

bool Vox44Processor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return out == layouts.getMainInputChannelSet();
}

void Vox44Processor::prepareToPlay (double sampleRate, int)
{
    for (auto& s : shifters)
    {
        s.prepare (sampleRate);
        s.setShift (*pitchParam, *formantParam);
        s.reset();
    }

    const int latency = shifters[0].getLatencySamples();
    setLatencySamples (latency);

    for (auto& d : dryDelay)
        d.assign ((size_t) latency, 0.f);
    dryPos = 0;

    mixSmoothed.reset (sampleRate, 0.03);
    mixSmoothed.setCurrentAndTargetValue (*mixParam);
}

void Vox44Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int numCh = juce::jmin (buffer.getNumChannels(), getTotalNumInputChannels(), (int) shifters.size());

    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    const float pitch = pitchParam->load();
    float formant = formantParam->load();
    if (linkParam->load() > 0.5f)      // linked: formants follow the pitch (natural "speed-change" voice)
        formant += pitch;
    formant = juce::jlimit (-24.f, 24.f, formant);

    for (auto& s : shifters)
        s.setShift (pitch, formant);

    mixSmoothed.setTargetValue (mixParam->load());

    const int delayLen = (int) dryDelay[0].size();
    if (delayLen == 0) return; // not prepared

    for (int i = 0; i < numSamples; ++i)
    {
        const float m = mixSmoothed.getNextValue();
        for (int ch = 0; ch < numCh; ++ch)
        {
            float* data = buffer.getWritePointer (ch);
            const float in = data[i];
            const float wet = softLimit (shifters[(size_t) ch].process (in));
            float& slot = dryDelay[(size_t) ch][(size_t) dryPos];
            const float dry = slot;
            slot = in;
            data[i] = dry * (1.f - m) + wet * m;
        }
        if (++dryPos >= delayLen) dryPos = 0;
    }
}

juce::AudioProcessorEditor* Vox44Processor::createEditor()
{
    return new Vox44Editor (*this);
}

void Vox44Processor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void Vox44Processor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new Vox44Processor();
}
