#pragma once

#include "WebSocketClient.h"

namespace masterlink
{

/** Takes audio from the audio thread (lock-free) and streams it to the relay
    from a background thread, reconnecting when the connection drops. */
class StreamEngine : private juce::Thread
{
public:
    enum class State { idle, connecting, live, error };

    struct Settings
    {
        juce::String relayUrl;   // http(s)://host[:port]
        juce::String sessionId;
        juce::String password;
        juce::String sourceKey;
    };

    StreamEngine();
    ~StreamEngine() override;

    // ---- message thread
    void setSettings (const Settings&);
    Settings getSettings() const;
    void setStreaming (bool shouldStream);
    bool isStreaming() const noexcept { return wantStreaming; }

    State getState() const noexcept { return status->state; }
    int getListenerCount() const noexcept { return status->listeners; }
    juce::String getStatusMessage() const;

    /** The link a client opens in Chrome. Uses the relay's public (tunnel)
        address when it reports one, otherwise the relay server address. */
    juce::String getListenUrl() const;

    // ---- audio thread
    void prepare (double sampleRate);
    void pushAudio (const float* const* channels, int numChannels, int numSamples) noexcept;

    static juce::String makeSessionId();
    static juce::String toWebSocketUrl (const juce::String& relayUrl);

private:
    void run() override;
    bool connectAndSayHello();
    bool sendHello();
    bool sendPending (bool flushAll);
    void setState (State, const juce::String& message = {});

    struct Status
    {
        std::atomic<State> state { State::idle };
        std::atomic<int> listeners { 0 };
        juce::CriticalSection lock;
        juce::String message;
        juce::String publicUrl; // set when the relay has a public tunnel address
    };
    std::shared_ptr<Status> status = std::make_shared<Status>();

    mutable juce::CriticalSection settingsLock;
    Settings settings;
    std::atomic<bool> settingsChanged { false };

    std::atomic<bool> wantStreaming { false };
    std::atomic<double> sampleRate { 48000.0 };
    double sentSampleRate = 0.0;

    static constexpr int numChannels = 2;
    static constexpr int framesPerPacket = 4096;
    juce::AbstractFifo fifo { 1 << 18 }; // ~5 s at 48 kHz
    std::vector<float> fifoData;
    std::atomic<bool> fifoOverflowed { false };

    std::unique_ptr<WebSocketClient> socket;
    juce::uint32 sequence = 0;
    std::vector<juce::uint8> packet;
    std::vector<float> scratch;
};

} // namespace masterlink
