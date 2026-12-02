#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Presets.h"

namespace
{
    struct DimensionInfo { const char* name; const char* lo; const char* hi; };
    constexpr DimensionInfo kInfo[5] = {
        { "Space",    "Closet", "Cathedral" },
        { "Surface",  "Velvet", "Glass" },
        { "Distance", "Near",   "Far" },
        { "Texture",  "Mist",   "Gravel" },
        { "Motion",   "Frozen", "Breathing" },
    };
}

juce::AudioProcessorValueTreeState::ParameterLayout FiverbProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const auto& init = fiverb::kPresets[0].values;

    for (int i = 0; i < 5; ++i)
    {
        const auto info = kInfo[i];
        // Hosts show e.g. "78 · Cathedral" in automation lanes, so even there you see words.
        auto toText = [info] (float v, int)
        {
            const auto n = juce::String (juce::roundToInt (v));
            if (v <= 33.5f) return n + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + info.lo;
            if (v >= 66.5f) return n + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + info.hi;
            return n;
        };
        auto fromText = [] (const juce::String& t) { return t.getFloatValue(); };

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { kDimensionIds[i], 1 },
            juce::String (info.name) + " (" + info.lo + " - " + info.hi + ")",
            juce::NormalisableRange<float> (0.0f, 100.0f, 0.0f),
            init[(size_t) i],
            juce::AudioParameterFloatAttributes()
                .withStringFromValueFunction (toText)
                .withValueFromStringFunction (fromText)));
    }

    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { kWetOnlyId, 1 }, "100% Wet (send mode)", false));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { kBypassId, 1 }, "Bypass", false));
    return layout;
}

FiverbProcessor::FiverbProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "FIVERB", createLayout())
{
    for (int i = 0; i < 5; ++i)
        dims[(size_t) i] = apvts.getRawParameterValue (kDimensionIds[i]);
    wetOnly = apvts.getRawParameterValue (kWetOnlyId);
    bypassParam = dynamic_cast<juce::AudioParameterBool*> (apvts.getParameter (kBypassId));
    jassert (bypassParam != nullptr);
}

bool FiverbProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;
    const auto in = layouts.getMainInputChannelSet();
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void FiverbProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
    fiverb::Dimensions d;
    d.space    = dims[0]->load() * 0.01f;
    d.surface  = dims[1]->load() * 0.01f;
    d.distance = dims[2]->load() * 0.01f;
    d.texture  = dims[3]->load() * 0.01f;
    d.motion   = dims[4]->load() * 0.01f;
    engine.setDimensions (d);
    engine.setWetOnly (wetOnly->load() > 0.5f);
    engine.snapToTarget();

    dryCopy.setSize (2, juce::jmax (1, samplesPerBlock));
    processedMix.reset (sampleRate, 0.03);
    processedMix.setCurrentAndTargetValue (bypassParam->get() ? 0.0f : 1.0f);
}

void FiverbProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numIn  = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    const int n = buffer.getNumSamples();
    if (n == 0 || numOut < 2)
        return;

    if (numIn == 1)
        buffer.copyFrom (1, 0, buffer, 0, 0, n);   // mono in -> feed both sides
    for (int ch = juce::jmax (numIn, 2); ch < numOut; ++ch)
        buffer.clear (ch, 0, n);

    fiverb::Dimensions d;
    d.space    = dims[0]->load() * 0.01f;
    d.surface  = dims[1]->load() * 0.01f;
    d.distance = dims[2]->load() * 0.01f;
    d.texture  = dims[3]->load() * 0.01f;
    d.motion   = dims[4]->load() * 0.01f;
    engine.setDimensions (d);
    engine.setWetOnly (wetOnly->load() > 0.5f);

    processedMix.setTargetValue (bypassParam->get() ? 0.0f : 1.0f);
    const bool fading = processedMix.isSmoothing() || processedMix.getTargetValue() < 1.0f;

    if (fading)
    {
        // Only allocates if the host hands us a bigger block than announced.
        dryCopy.setSize (2, n, false, false, true);
        dryCopy.copyFrom (0, 0, buffer, 0, 0, n);
        dryCopy.copyFrom (1, 0, buffer, 1, 0, n);
    }

    // Keep the engine running even when bypassed, so un-bypassing does not start from silence.
    float* L = buffer.getWritePointer (0);
    float* R = buffer.getWritePointer (1);
    engine.process (L, R, L, R, n);

    if (fading)
    {
        const float* dL = dryCopy.getReadPointer (0);
        const float* dR = dryCopy.getReadPointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float m = processedMix.getNextValue();
            L[i] = dL[i] + m * (L[i] - dL[i]);
            R[i] = dR[i] + m * (R[i] - dR[i]);
        }
    }
}

int FiverbProcessor::getNumPrograms() { return (int) fiverb::kPresets.size(); }

const juce::String FiverbProcessor::getProgramName (int index)
{
    if (juce::isPositiveAndBelow (index, getNumPrograms()))
        return fiverb::kPresets[(size_t) index].name;
    return {};
}

void FiverbProcessor::setCurrentProgram (int index)
{
    if (! juce::isPositiveAndBelow (index, getNumPrograms()))
        return;
    currentProgram = index;
    const auto& values = fiverb::kPresets[(size_t) index].values;
    for (int i = 0; i < 5; ++i)
        if (auto* p = apvts.getParameter (kDimensionIds[i]))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (values[(size_t) i]));
            p->endChangeGesture();
        }
}

bool FiverbProcessor::isProgramModified() const
{
    const auto& values = fiverb::kPresets[(size_t) currentProgram.load()].values;
    for (int i = 0; i < 5; ++i)
        if (std::abs (dims[(size_t) i]->load() - values[(size_t) i]) > 0.5f)
            return true;
    return false;
}

void FiverbProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("program", currentProgram.load(), nullptr);
    state.setProperty ("version", JucePlugin_VersionString, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void FiverbProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto state = juce::ValueTree::fromXml (*xml);
            currentProgram = juce::jlimit (0, getNumPrograms() - 1, (int) state.getProperty ("program", 0));
            apvts.replaceState (state);
        }
}

juce::AudioProcessorEditor* FiverbProcessor::createEditor() { return new FiverbEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FiverbProcessor(); }
