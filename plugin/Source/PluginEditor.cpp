#include "PluginEditor.h"

namespace
{
const auto bg      = juce::Colour (0xff0e0f12);
const auto card    = juce::Colour (0xff17191e);
const auto line    = juce::Colour (0xff262a31);
const auto text    = juce::Colour (0xffe9ebef);
const auto dim     = juce::Colour (0xff8b919c);
const auto accent  = juce::Colour (0xff3ddc97);
const auto warn    = juce::Colour (0xfff5b941);
const auto bad     = juce::Colour (0xffff6b6b);

juce::Font font (float h, bool bold = false)
{
    return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain));
}
}

MasterLinkEditor::MasterLinkEditor (MasterLinkProcessor& p)
    : AudioProcessorEditor (p), processor (p)
{
    lnf.setColourScheme ({ bg, card, card, line, text, accent, bg, card, text });
    lnf.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0b0c0f));
    lnf.setColour (juce::TextEditor::outlineColourId, line);
    lnf.setColour (juce::TextEditor::focusedOutlineColourId, accent);
    lnf.setColour (juce::TextEditor::textColourId, text);
    lnf.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2a2e36));
    lnf.setColour (juce::TextButton::textColourOffId, text);
    lnf.setColour (juce::Label::textColourId, text);
    setLookAndFeel (&lnf);

    streamButton.onClick = [this]
    {
        applySettings();
        processor.getEngine().setStreaming (! processor.getEngine().isStreaming());
        timerCallback();
    };
    addAndMakeVisible (streamButton);

    copyButton.onClick = [this]
    {
        juce::SystemClipboard::copyTextToClipboard (processor.getEngine().getListenUrl());
        copyButton.setButtonText ("Copied!");
        copiedTicks = 30;
    };
    addAndMakeVisible (copyButton);

    newSessionButton.onClick = [this]
    {
        sessionEdit.setText (masterlink::StreamEngine::makeSessionId(), false);
        applySettings();
    };
    addAndMakeVisible (newSessionButton);

    linkLabel.setFont (font (13.0f));
    linkLabel.setColour (juce::Label::textColourId, accent);
    linkLabel.setMinimumHorizontalScale (0.6f);
    addAndMakeVisible (linkLabel);

    statusLabel.setFont (font (14.0f));
    addAndMakeVisible (statusLabel);
    listenersLabel.setFont (font (13.0f));
    listenersLabel.setColour (juce::Label::textColourId, dim);
    listenersLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (listenersLabel);

    const auto s = processor.getEngine().getSettings();
    setupField (relayEdit, relayLabel, "Relay server");
    setupField (sessionEdit, sessionLabel, "Session");
    setupField (passwordEdit, passwordLabel, "Password", true);
    setupField (keyEdit, keyLabel, "Relay key", true);
    relayEdit.setText (s.relayUrl, false);
    sessionEdit.setText (s.sessionId, false);
    passwordEdit.setText (s.password, false);
    keyEdit.setText (s.sourceKey, false);
    sessionEdit.setInputRestrictions (64, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-");
    passwordEdit.setTextToShowWhenEmpty ("optional", dim);
    keyEdit.setTextToShowWhenEmpty ("optional", dim);

    setSize (460, 420);
    refreshLink();
    timerCallback();
    startTimerHz (20);
}

MasterLinkEditor::~MasterLinkEditor()
{
    applySettings();
    setLookAndFeel (nullptr);
}

void MasterLinkEditor::setupField (juce::TextEditor& ed, juce::Label& label, const juce::String& name, bool isPassword)
{
    label.setText (name, juce::dontSendNotification);
    label.setFont (font (13.0f));
    label.setColour (juce::Label::textColourId, dim);
    addAndMakeVisible (label);

    ed.setFont (font (14.0f));
    ed.setIndents (8, 6);
    if (isPassword)
        ed.setPasswordCharacter ((juce::juce_wchar) 0x2022);
    ed.onReturnKey = [this] { applySettings(); };
    ed.onFocusLost = [this] { applySettings(); };
    addAndMakeVisible (ed);
}

void MasterLinkEditor::applySettings()
{
    auto& engine = processor.getEngine();
    auto s = engine.getSettings();
    masterlink::StreamEngine::Settings n;
    n.relayUrl = relayEdit.getText().trim();
    n.sessionId = sessionEdit.getText().trim();
    n.password = passwordEdit.getText();
    n.sourceKey = keyEdit.getText();
    if (n.relayUrl != s.relayUrl || n.sessionId != s.sessionId || n.password != s.password || n.sourceKey != s.sourceKey)
    {
        engine.setSettings (n);
        refreshLink();
    }
}

void MasterLinkEditor::refreshLink()
{
    linkLabel.setText (processor.getEngine().getListenUrl(), juce::dontSendNotification);
}

void MasterLinkEditor::timerCallback()
{
    auto& engine = processor.getEngine();
    using State = masterlink::StreamEngine::State;
    const auto state = engine.getState();
    const bool streaming = engine.isStreaming();

    streamButton.setButtonText (streaming ? "Stop streaming" : "Start streaming");
    streamButton.setColour (juce::TextButton::buttonColourId, streaming ? juce::Colour (0xff2a2e36) : accent);
    streamButton.setColour (juce::TextButton::textColourOffId, streaming ? text : juce::Colour (0xff06120c));

    juce::String msg = engine.getStatusMessage();
    switch (state)
    {
        case State::idle:       statusColour = dim;    msg = "Not streaming"; break;
        case State::connecting: statusColour = warn;   break;
        case State::live:       statusColour = accent; break;
        case State::error:      statusColour = bad;    break;
    }
    statusLabel.setText (msg, juce::dontSendNotification);

    const auto n = engine.getListenerCount();
    listenersLabel.setText (state == State::live ? juce::String (n) + (n == 1 ? " listener" : " listeners") : juce::String(),
                            juce::dontSendNotification);

    for (int ch = 0; ch < 2; ++ch)
    {
        const auto peak = processor.getPeak (ch);
        meter[ch] = juce::jmax (peak, meter[ch] * 0.85f);
    }

    if (linkLabel.getText() != engine.getListenUrl())
        refreshLink();

    if (copiedTicks > 0 && --copiedTicks == 0)
        copyButton.setButtonText ("Copy link");

    repaint (statusDotArea);
    repaint (meterArea);
}

void MasterLinkEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);

    auto header = getLocalBounds().reduced (20).removeFromTop (28);
    g.setFont (font (22.0f, true));
    g.setColour (text);
    const auto masterW = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), "Master");
    g.drawText ("Master", header, juce::Justification::centredLeft);
    g.setColour (accent);
    g.drawText ("Link", header.withTrimmedLeft (masterW), juce::Justification::centredLeft);

    g.setColour (statusColour);
    g.fillEllipse (statusDotArea.toFloat().withSizeKeepingCentre (10.0f, 10.0f));

    // Meters, dB scale -60..0
    auto m = meterArea.toFloat();
    const auto barH = (m.getHeight() - 4.0f) / 2.0f;
    for (int ch = 0; ch < 2; ++ch)
    {
        auto bar = juce::Rectangle<float> (m.getX(), m.getY() + (float) ch * (barH + 4.0f), m.getWidth(), barH);
        g.setColour (juce::Colour (0xff0b0c0f));
        g.fillRoundedRectangle (bar, 3.0f);
        const auto db = juce::Decibels::gainToDecibels (meter[ch], -60.0f);
        const auto frac = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        juce::ColourGradient grad (accent, bar.getX(), 0, bad, bar.getRight(), 0, false);
        grad.addColour (0.7, accent);
        grad.addColour (0.88, warn);
        g.setGradientFill (grad);
        g.saveState();
        g.reduceClipRegion (bar.withWidth (bar.getWidth() * frac).toNearestInt());
        g.fillRoundedRectangle (bar, 3.0f);
        g.restoreState();
    }

    // Settings card
    auto settingsArea = relayLabel.getBounds().getUnion (keyEdit.getBounds()).expanded (12);
    g.setColour (card);
    g.fillRoundedRectangle (settingsArea.toFloat(), 10.0f);
    g.setColour (line);
    g.drawRoundedRectangle (settingsArea.toFloat().reduced (0.5f), 10.0f, 1.0f);
}

void MasterLinkEditor::resized()
{
    auto r = getLocalBounds().reduced (20);
    r.removeFromTop (28 + 10);

    auto statusRow = r.removeFromTop (22);
    statusDotArea = statusRow.removeFromLeft (16);
    listenersLabel.setBounds (statusRow.removeFromRight (110));
    statusLabel.setBounds (statusRow);
    r.removeFromTop (10);

    streamButton.setBounds (r.removeFromTop (44));
    r.removeFromTop (10);

    auto linkRow = r.removeFromTop (30);
    copyButton.setBounds (linkRow.removeFromRight (96));
    linkRow.removeFromRight (8);
    linkLabel.setBounds (linkRow);
    r.removeFromTop (10);

    meterArea = r.removeFromTop (16);
    r.removeFromTop (24);

    r.reduce (12, 12);
    auto row = [&r] { auto x = r.removeFromTop (28); r.removeFromTop (6); return x; };
    auto layout = [] (juce::Rectangle<int> rr, juce::Label& l, juce::Component& c)
    {
        l.setBounds (rr.removeFromLeft (92));
        c.setBounds (rr);
    };
    layout (row(), relayLabel, relayEdit);
    {
        auto rr = row();
        newSessionButton.setBounds (rr.removeFromRight (56));
        rr.removeFromRight (6);
        layout (rr, sessionLabel, sessionEdit);
    }
    layout (row(), passwordLabel, passwordEdit);
    layout (row(), keyLabel, keyEdit);
}
