#pragma once
#include <array>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "FormantPitchShifter.h"

namespace ids
{
    inline constexpr const char* pitch   = "pitch";
    inline constexpr const char* formant = "formant";
    inline constexpr const char* mix     = "mix";
    inline constexpr const char* link    = "link";
}

class Vox44Processor : public juce::AudioProcessor
{
public:
    Vox44Processor();
    ~Vox44Processor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    std::atomic<float>* pitchParam   = nullptr;
    std::atomic<float>* formantParam = nullptr;
    std::atomic<float>* mixParam     = nullptr;
    std::atomic<float>* linkParam    = nullptr;

    std::array<vox::FormantPitchShifter, 2> shifters;
    std::array<std::vector<float>, 2> dryDelay;   // keeps the dry path time-aligned with the wet path
    int dryPos = 0;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> mixSmoothed;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Vox44Processor)
};
