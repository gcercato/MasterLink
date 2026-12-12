#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"

class MasterLinkEditor final : public juce::AudioProcessorEditor,
                               private juce::Timer
{
public:
    explicit MasterLinkEditor (MasterLinkProcessor&);
    ~MasterLinkEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void applySettings();
    void refreshLink();
    void setupField (juce::TextEditor&, juce::Label&, const juce::String& label, bool isPassword = false);

    MasterLinkProcessor& processor;
    juce::LookAndFeel_V4 lnf;

    juce::TextButton streamButton, copyButton { "Copy link" }, newSessionButton { "New" };
    juce::Label linkLabel, statusLabel, listenersLabel;
    juce::Label relayLabel, sessionLabel, passwordLabel, keyLabel;
    juce::TextEditor relayEdit, sessionEdit, passwordEdit, keyEdit;

    juce::Rectangle<int> statusDotArea, meterArea;
    juce::Colour statusColour;
    float meter[2] { 0.0f, 0.0f };
    juce::String copiedFlash;
    int copiedTicks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MasterLinkEditor)
};
