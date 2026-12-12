#include "WebSocketClient.h"

namespace masterlink
{

#if JUCE_MAC
std::unique_ptr<WebSocketClient> createMacWebSocketClient(); // WebSocketClient_mac.mm
#endif

namespace
{

/** RFC 6455 client over a plain TCP socket (ws:// only). */
class PlainWebSocketClient final : public WebSocketClient,
                                   private juce::Thread
{
public:
    PlainWebSocketClient() : juce::Thread ("MasterLink WS reader") {}
    ~PlainWebSocketClient() override { close(); }

    bool connect (const juce::String& urlString, int timeoutMs) override
    {
        close();
        lastError = {};

        juce::URL url (urlString);
        const auto scheme = urlString.upToFirstOccurrenceOf ("://", false, false).toLowerCase();
        if (scheme != "ws")
            return fail ("Only ws:// is supported by this build (got " + scheme + "://)");

        auto hostPort = urlString.fromFirstOccurrenceOf ("://", false, false).upToFirstOccurrenceOf ("/", false, false);
        auto pathAndQuery = "/" + urlString.fromFirstOccurrenceOf ("://", false, false).fromFirstOccurrenceOf ("/", false, false);
        auto host = hostPort.upToLastOccurrenceOf (":", false, false);
        int port = 80;
        if (hostPort.containsChar (':'))
            port = hostPort.fromLastOccurrenceOf (":", false, false).getIntValue();
        else
            host = hostPort;

        socket = std::make_unique<juce::StreamingSocket>();
        if (! socket->connect (host, port, timeoutMs))
            return fail ("Can't reach " + hostPort);

        juce::uint8 keyBytes[16];
        for (auto& b : keyBytes) b = (juce::uint8) random.nextInt (256);
        const auto key = juce::Base64::toBase64 (keyBytes, sizeof (keyBytes));

        juce::String req;
        req << "GET " << pathAndQuery << " HTTP/1.1\r\n"
            << "Host: " << hostPort << "\r\n"
            << "Upgrade: websocket\r\n"
            << "Connection: Upgrade\r\n"
            << "Sec-WebSocket-Key: " << key << "\r\n"
            << "Sec-WebSocket-Version: 13\r\n"
            << "User-Agent: MasterLink\r\n\r\n";

        const auto reqUtf8 = req.toStdString();
        if (socket->write (reqUtf8.data(), (int) reqUtf8.size()) != (int) reqUtf8.size())
            return fail ("Handshake write failed");

        // Read the HTTP response headers byte by byte (they're short).
        std::string response;
        const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
        while (response.find ("\r\n\r\n") == std::string::npos)
        {
            if (juce::Time::getMillisecondCounter() > deadline || response.size() > 8192)
                return fail ("Handshake timed out");
            if (socket->waitUntilReady (true, 100) != 1)
                continue;
            char c;
            if (socket->read (&c, 1, true) != 1)
                return fail ("Connection closed during handshake");
            response.push_back (c);
        }

        if (response.rfind ("HTTP/1.1 101", 0) != 0)
            return fail ("Relay refused the connection: " + juce::String (response.substr (0, response.find ("\r\n"))));

        connected = true;
        startThread();
        return true;
    }

    bool sendText (const juce::String& text) override
    {
        const auto s = text.toStdString();
        return sendFrame (0x1, s.data(), s.size());
    }

    bool sendBinary (const void* data, size_t size) override
    {
        return sendFrame (0x2, data, size);
    }

    bool isConnected() const override { return connected; }

    void close() override
    {
        if (socket != nullptr && connected)
            sendFrame (0x8, "\x03\xe8", 2); // 1000 normal closure
        connected = false;
        signalThreadShouldExit();
        stopThread (1000);
        socket.reset();
    }

    juce::String getLastError() const override
    {
        const juce::ScopedLock sl (errorLock);
        return lastError;
    }

private:
    bool fail (const juce::String& message)
    {
        {
            const juce::ScopedLock sl (errorLock);
            lastError = message;
        }
        connected = false;
        if (socket != nullptr)
            socket->close();
        return false;
    }

    bool sendFrame (int opcode, const void* data, size_t size)
    {
        if (socket == nullptr || ! connected)
            return false;

        const juce::ScopedLock sl (writeLock);
        frame.clear();
        frame.push_back ((juce::uint8) (0x80 | opcode));
        if (size < 126)
        {
            frame.push_back ((juce::uint8) (0x80 | size));
        }
        else if (size < 65536)
        {
            frame.push_back (0x80 | 126);
            frame.push_back ((juce::uint8) (size >> 8));
            frame.push_back ((juce::uint8) size);
        }
        else
        {
            frame.push_back (0x80 | 127);
            for (int i = 7; i >= 0; --i)
                frame.push_back ((juce::uint8) ((juce::uint64) size >> (8 * i)));
        }

        juce::uint8 mask[4];
        for (auto& m : mask) m = (juce::uint8) random.nextInt (256);
        frame.insert (frame.end(), mask, mask + 4);

        const auto* bytes = static_cast<const juce::uint8*> (data);
        const auto start = frame.size();
        frame.resize (start + size);
        for (size_t i = 0; i < size; ++i)
            frame[start + i] = bytes[i] ^ mask[i & 3];

        if (socket->write (frame.data(), (int) frame.size()) != (int) frame.size())
        {
            fail ("Connection lost");
            return false;
        }
        return true;
    }

    bool readExact (void* dest, size_t n)
    {
        auto* p = static_cast<char*> (dest);
        while (n > 0)
        {
            if (threadShouldExit()) return false;
            const auto ready = socket->waitUntilReady (true, 100);
            if (ready < 0) return false;
            if (ready == 0) continue;
            const auto got = socket->read (p, (int) n, false);
            if (got <= 0) return false;
            p += got;
            n -= (size_t) got;
        }
        return true;
    }

    void run() override
    {
        std::vector<char> payload;
        while (! threadShouldExit() && connected)
        {
            juce::uint8 h[2];
            if (! readExact (h, 2)) break;
            const int opcode = h[0] & 0x0f;
            juce::uint64 len = h[1] & 0x7f;
            if (len == 126)
            {
                juce::uint8 e[2];
                if (! readExact (e, 2)) break;
                len = ((juce::uint64) e[0] << 8) | e[1];
            }
            else if (len == 127)
            {
                juce::uint8 e[8];
                if (! readExact (e, 8)) break;
                len = 0;
                for (auto b : e) len = (len << 8) | b;
            }
            if (len > (1u << 20)) { fail ("Oversized message from relay"); break; }

            payload.resize ((size_t) len);
            if (len > 0 && ! readExact (payload.data(), (size_t) len)) break;

            if (opcode == 0x1 && onText)
                onText (juce::String::fromUTF8 (payload.data(), (int) payload.size()));
            else if (opcode == 0x9)
                sendFrame (0xA, payload.data(), payload.size()); // pong
            else if (opcode == 0x8)
            {
                juce::String reason = "Relay closed the connection";
                if (payload.size() > 2)
                    reason = juce::String::fromUTF8 (payload.data() + 2, (int) payload.size() - 2);
                fail (reason);
                return;
            }
        }
        if (connected && ! threadShouldExit())
            fail ("Connection lost");
    }

    std::unique_ptr<juce::StreamingSocket> socket;
    std::atomic<bool> connected { false };
    juce::CriticalSection writeLock, errorLock;
    juce::String lastError;
    std::vector<juce::uint8> frame;
    juce::Random random;
};

} // namespace

std::unique_ptr<WebSocketClient> WebSocketClient::createPlain()
{
    return std::make_unique<PlainWebSocketClient>();
}

std::unique_ptr<WebSocketClient> WebSocketClient::create()
{
   #if JUCE_MAC
    return createMacWebSocketClient();
   #else
    return createPlain();
   #endif
}

} // namespace masterlink
