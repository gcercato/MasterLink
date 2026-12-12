#include "StreamEngine.h"

namespace masterlink
{

StreamEngine::StreamEngine() : juce::Thread ("MasterLink streamer")
{
    fifoData.resize ((size_t) fifo.getTotalSize() * numChannels);
    scratch.resize ((size_t) framesPerPacket * numChannels);
    startThread();
}

StreamEngine::~StreamEngine()
{
    wantStreaming = false;
    signalThreadShouldExit();
    notify();
    stopThread (4000);
    if (socket != nullptr)
        socket->close();
}

// ---------------------------------------------------------------- settings

void StreamEngine::setSettings (const Settings& s)
{
    const juce::ScopedLock sl (settingsLock);
    settings = s;
    settingsChanged = true;
}

StreamEngine::Settings StreamEngine::getSettings() const
{
    const juce::ScopedLock sl (settingsLock);
    return settings;
}

void StreamEngine::setStreaming (bool shouldStream)
{
    wantStreaming = shouldStream;
    notify();
}

juce::String StreamEngine::getStatusMessage() const
{
    const juce::ScopedLock sl (status->lock);
    return status->message;
}

void StreamEngine::setState (State s, const juce::String& message)
{
    {
        const juce::ScopedLock sl (status->lock);
        status->message = message;
    }
    status->state = s;
    if (s != State::live)
        status->listeners = 0;
}

static juce::String trimSlash (juce::String s)
{
    s = s.trim();
    while (s.endsWithChar ('/'))
        s = s.dropLastCharacters (1);
    return s;
}

juce::String StreamEngine::toWebSocketUrl (const juce::String& relayUrl)
{
    auto u = trimSlash (relayUrl);
    if (u.startsWithIgnoreCase ("https://")) return "wss://" + u.substring (8);
    if (u.startsWithIgnoreCase ("http://"))  return "ws://" + u.substring (7);
    if (u.startsWithIgnoreCase ("ws://") || u.startsWithIgnoreCase ("wss://")) return u;
    return "wss://" + u;
}

juce::String StreamEngine::getListenUrl() const
{
    const auto s = getSettings();
    juce::String publicUrl;
    {
        const juce::ScopedLock sl (status->lock);
        publicUrl = status->publicUrl;
    }
    if (publicUrl.isNotEmpty() && status->state == State::live)
        return trimSlash (publicUrl) + "/listen/" + s.sessionId;

    auto u = trimSlash (s.relayUrl);
    if (u.startsWithIgnoreCase ("wss://")) u = "https://" + u.substring (6);
    else if (u.startsWithIgnoreCase ("ws://")) u = "http://" + u.substring (5);
    else if (! u.containsIgnoreCase ("://")) u = "https://" + u;
    return u + "/listen/" + s.sessionId;
}

juce::String StreamEngine::makeSessionId()
{
    static constexpr const char* alphabet = "abcdefghjkmnpqrstuvwxyz23456789";
    juce::Random r;
    r.setSeedRandomly();
    juce::String id;
    for (int i = 0; i < 10; ++i)
        id += juce::String::charToString ((juce::juce_wchar) alphabet[r.nextInt (31)]);
    return id;
}

// ---------------------------------------------------------------- audio thread

void StreamEngine::prepare (double sr)
{
    sampleRate = sr;
    notify();
}

void StreamEngine::pushAudio (const float* const* channels, int numIn, int numSamples) noexcept
{
    if (! wantStreaming || numIn <= 0 || numSamples <= 0)
        return;

    const auto scope = fifo.write (numSamples);
    if (scope.blockSize1 + scope.blockSize2 < numSamples)
        fifoOverflowed = true;

    const float* left = channels[0];
    const float* right = numIn > 1 ? channels[1] : channels[0];
    int src = 0;
    scope.forEach ([&] (int index)
    {
        auto* dst = fifoData.data() + (size_t) index * numChannels;
        dst[0] = left[src];
        dst[1] = right[src];
        ++src;
    });
}

// ---------------------------------------------------------------- network thread

bool StreamEngine::sendHello()
{
    const auto s = getSettings();
    auto* obj = new juce::DynamicObject();
    obj->setProperty ("type", "hello");
    obj->setProperty ("codec", "pcm_s24le");
    obj->setProperty ("sampleRate", (int) std::lround (sampleRate.load()));
    obj->setProperty ("channels", numChannels);
    obj->setProperty ("bitsPerSample", 24);
    obj->setProperty ("client", "MasterLink " MASTERLINK_VERSION);
    if (s.password.isNotEmpty())
        obj->setProperty ("password", s.password);

    sentSampleRate = sampleRate;
    return socket->sendText (juce::JSON::toString (juce::var (obj), true));
}

bool StreamEngine::connectAndSayHello()
{
    const auto s = getSettings();
    if (s.relayUrl.trim().isEmpty() || s.sessionId.isEmpty())
    {
        setState (State::error, "Set a relay server and session first");
        return false;
    }

    auto url = toWebSocketUrl (s.relayUrl) + "/ws/source/" + juce::URL::addEscapeChars (s.sessionId, true);
    if (s.sourceKey.isNotEmpty())
        url << "?key=" << juce::URL::addEscapeChars (s.sourceKey, true);

    socket = WebSocketClient::create();
    std::weak_ptr<Status> weakStatus = status;
    socket->onText = [weakStatus] (const juce::String& text)
    {
        if (auto st = weakStatus.lock())
        {
            const auto msg = juce::JSON::parse (text);
            if (msg["type"].toString() == "status")
            {
                st->listeners = (int) msg["listeners"];
                const auto tunnelUrl = msg["publicUrl"].toString();
                // Only accept a Cloudflare quick-tunnel or https address.
                const juce::ScopedLock sl (st->lock);
                st->publicUrl = tunnelUrl.startsWith ("https://") ? tunnelUrl : juce::String();
            }
        }
    };

    if (! socket->connect (url, 8000))
    {
        setState (State::error, socket->getLastError());
        return false;
    }
    return sendHello();
}

bool StreamEngine::sendPending (bool flushAll)
{
    while (fifo.getNumReady() >= framesPerPacket || (flushAll && fifo.getNumReady() > 0))
    {
        const int frames = juce::jmin (framesPerPacket, fifo.getNumReady());
        {
            const auto scope = fifo.read (frames);
            int i = 0;
            scope.forEach ([&] (int index)
            {
                const auto* src = fifoData.data() + (size_t) index * numChannels;
                scratch[(size_t) i * numChannels]     = src[0];
                scratch[(size_t) i * numChannels + 1] = src[1];
                ++i;
            });
        }

        packet.resize (4 + (size_t) frames * numChannels * 3);
        auto* p = packet.data();
        const auto seq = sequence++;
        p[0] = (juce::uint8) seq; p[1] = (juce::uint8) (seq >> 8);
        p[2] = (juce::uint8) (seq >> 16); p[3] = (juce::uint8) (seq >> 24);
        p += 4;
        for (int n = 0; n < frames * numChannels; ++n)
        {
            const float v = juce::jlimit (-1.0f, 1.0f, scratch[(size_t) n]);
            const auto q = (juce::int32) std::lrint (v * 8388607.0f);
            *p++ = (juce::uint8) q;
            *p++ = (juce::uint8) (q >> 8);
            *p++ = (juce::uint8) (q >> 16);
        }

        if (! socket->sendBinary (packet.data(), packet.size()))
            return false;
    }
    return true;
}

void StreamEngine::run()
{
    int backoffMs = 500;

    auto dropBufferedAudio = [this]
    {
        const auto ready = fifo.getNumReady();
        if (ready > 0)
            fifo.read (ready); // ScopedRead finishes the read on destruction
    };

    while (! threadShouldExit())
    {
        if (! wantStreaming)
        {
            if (socket != nullptr)
            {
                sendPending (true);
                socket->close();
                socket.reset();
            }
            dropBufferedAudio();
            if (status->state != State::idle)
                setState (State::idle);
            wait (100);
            continue;
        }

        if (settingsChanged.exchange (false) && socket != nullptr)
        {
            socket->close();
            socket.reset();
        }

        if (socket == nullptr || ! socket->isConnected())
        {
            if (socket != nullptr)
            {
                setState (State::error, "Reconnecting: " + socket->getLastError());
                socket.reset();
                wait (backoffMs);
                backoffMs = juce::jmin (backoffMs * 2, 10000);
                continue;
            }

            setState (State::connecting, "Connecting...");
            if (! connectAndSayHello())
            {
                if (socket != nullptr)
                    setState (State::error, socket->getLastError());
                socket.reset();
                wait (backoffMs);
                backoffMs = juce::jmin (backoffMs * 2, 10000);
                continue;
            }

            backoffMs = 500;
            dropBufferedAudio(); // start fresh: don't send audio from before we connected
            fifoOverflowed = false;
            setState (State::live, "Streaming");
            continue;
        }

        if (! juce::exactlyEqual (sampleRate.load(), sentSampleRate))
        {
            dropBufferedAudio();
            sendHello();
        }

        if (fifoOverflowed.exchange (false))
            setState (State::live, "Network too slow: some audio was dropped");

        sendPending (false);
        wait (10);
    }
}

} // namespace masterlink
