#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/FiverbEngine.h"

class FiverbProcessor final : public juce::AudioProcessor
{
public:
    FiverbProcessor();

    // The five dimensions, in display order. Parameter IDs are stable — never rename them,
    // saved sessions depend on them.
    static constexpr const char* kDimensionIds[5] = { "space", "surface", "distance", "texture", "motion" };
    static constexpr const char* kBypassId = "bypass";
    static constexpr const char* kWetOnlyId = "wetOnly";

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 15.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram.load(); }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    // True when the sliders no longer match the loaded preset exactly.
    bool isProgramModified() const;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    juce::AudioProcessorValueTreeState apvts;

private:
    fiverb::Engine engine;
    std::array<std::atomic<float>*, 5> dims {};
    std::atomic<float>* wetOnly = nullptr;
    juce::AudioParameterBool* bypassParam = nullptr;

    juce::SmoothedValue<float> processedMix; // 1 = processed, 0 = bypassed (click-free crossfade)
    juce::AudioBuffer<float> dryCopy;
    std::atomic<int> currentProgram { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FiverbProcessor)
};
