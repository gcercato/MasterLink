#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "StreamEngine.h"

class MasterLinkProcessor final : public juce::AudioProcessor
{
public:
    MasterLinkProcessor();
    ~MasterLinkProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "MasterLink"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    masterlink::StreamEngine& getEngine() noexcept { return engine; }

    /** Peak levels of the last blocks (for the meter), 0..1. */
    float getPeak (int channel) noexcept { return peaks[channel & 1].exchange (0.0f); }

    static constexpr const char* defaultRelayUrl = "http://localhost:8080";

private:
    masterlink::StreamEngine engine;
    std::atomic<float> peaks[2] { 0.0f, 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MasterLinkProcessor)
};
