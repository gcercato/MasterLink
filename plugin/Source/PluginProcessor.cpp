#include "PluginProcessor.h"
#include "PluginEditor.h"

MasterLinkProcessor::MasterLinkProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    masterlink::StreamEngine::Settings s;
    s.relayUrl = defaultRelayUrl;
    s.sessionId = masterlink::StreamEngine::makeSessionId();
    engine.setSettings (s);
}

bool MasterLinkProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void MasterLinkProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
}

void MasterLinkProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numIn = getTotalNumInputChannels();
    for (auto ch = numIn; ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    // Audio passes through untouched; we only copy it for streaming.
    const auto n = buffer.getNumSamples();
    for (int ch = 0; ch < juce::jmin (2, numIn); ++ch)
    {
        const auto mag = buffer.getMagnitude (ch, 0, n);
        if (mag > peaks[ch].load())
            peaks[ch] = mag;
    }
    if (numIn == 1)
        peaks[1] = peaks[0].load();

    engine.pushAudio (buffer.getArrayOfReadPointers(), numIn, n);
}

juce::AudioProcessorEditor* MasterLinkProcessor::createEditor()
{
    return new MasterLinkEditor (*this);
}

void MasterLinkProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    const auto s = engine.getSettings();
    juce::ValueTree state ("MasterLink");
    state.setProperty ("relayUrl", s.relayUrl, nullptr);
    state.setProperty ("sessionId", s.sessionId, nullptr);
    state.setProperty ("password", s.password, nullptr);
    state.setProperty ("sourceKey", s.sourceKey, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void MasterLinkProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        const auto state = juce::ValueTree::fromXml (*xml);
        if (! state.hasType ("MasterLink"))
            return;
        auto s = engine.getSettings();
        s.relayUrl  = state.getProperty ("relayUrl", s.relayUrl).toString();
        s.sessionId = state.getProperty ("sessionId", s.sessionId).toString();
        s.password  = state.getProperty ("password", "").toString();
        s.sourceKey = state.getProperty ("sourceKey", "").toString();
        engine.setSettings (s);
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MasterLinkProcessor();
}
