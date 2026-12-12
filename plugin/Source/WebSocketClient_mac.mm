// macOS WebSocket client on NSURLSessionWebSocketTask: supports ws:// and wss://.
// Compiled without ARC (JUCE's default), so retains/releases are manual.

#include "WebSocketClient.h"
#import <Foundation/Foundation.h>

namespace masterlink
{
namespace
{

struct SharedState
{
    std::atomic<bool> connected { false };
    std::atomic<int> pendingSends { 0 };
    std::function<void (const juce::String&)> onText;

    juce::CriticalSection errorLock;
    juce::String lastError;

    void setError (const juce::String& e)
    {
        const juce::ScopedLock sl (errorLock);
        lastError = e;
    }
};

juce::String describe (NSURLSessionWebSocketTask* task, NSError* err)
{
    if (task != nil && task.closeCode != NSURLSessionWebSocketCloseCodeInvalid)
    {
        if (task.closeReason != nil && task.closeReason.length > 0)
            return juce::String::fromUTF8 ((const char*) task.closeReason.bytes, (int) task.closeReason.length);
        return "Relay closed the connection (" + juce::String ((int) task.closeCode) + ")";
    }
    if (err != nil)
        return juce::String::fromUTF8 ([[err localizedDescription] UTF8String]);
    return "Connection lost";
}

void receiveNext (NSURLSessionWebSocketTask* task, std::shared_ptr<SharedState> st)
{
    [task receiveMessageWithCompletionHandler: ^(NSURLSessionWebSocketMessage* msg, NSError* err)
    {
        if (err != nil || msg == nil)
        {
            if (st->connected.exchange (false))
                st->setError (describe (task, err));
            return;
        }
        if (st->connected && msg.type == NSURLSessionWebSocketMessageTypeString && msg.string != nil && st->onText)
            st->onText (juce::String::fromUTF8 ([msg.string UTF8String]));

        if (st->connected)
            receiveNext (task, st);
    }];
}

class MacWebSocketClient final : public WebSocketClient
{
public:
    ~MacWebSocketClient() override { close(); }

    bool connect (const juce::String& url, int timeoutMs) override
    {
        close();
        state = std::make_shared<SharedState>();
        state->onText = onText;

        @autoreleasepool
        {
            NSURL* nsurl = [NSURL URLWithString: [NSString stringWithUTF8String: url.toRawUTF8()]];
            if (nsurl == nil)
            {
                state->setError ("Invalid relay address");
                return false;
            }

            NSURLSessionConfiguration* cfg = [NSURLSessionConfiguration ephemeralSessionConfiguration];
            cfg.timeoutIntervalForRequest = 60.0;
            session = [[NSURLSession sessionWithConfiguration: cfg] retain];
            task = [[session webSocketTaskWithURL: nsurl] retain];
            task.maximumMessageSize = 1 << 20;
            [task resume];

            // The handshake has no completion callback without a delegate, so
            // confirm the socket is open with a ping/pong round trip.
            auto opened = std::make_shared<juce::WaitableEvent>();
            auto ok = std::make_shared<std::atomic<bool>> (false);
            auto st = state;
            NSURLSessionWebSocketTask* t = task;
            [task sendPingWithPongReceiveHandler: ^(NSError* err)
            {
                if (err == nil) *ok = true;
                else st->setError (describe (t, err));
                opened->signal();
            }];

            if (! opened->wait (timeoutMs) || ! *ok)
            {
                if (getLastError().isEmpty())
                    state->setError ("Can't reach the relay");
                closeTask();
                return false;
            }

            state->connected = true;
            receiveNext (task, state);
        }
        return true;
    }

    bool sendText (const juce::String& text) override
    {
        @autoreleasepool
        {
            auto* m = [[[NSURLSessionWebSocketMessage alloc] initWithString: [NSString stringWithUTF8String: text.toRawUTF8()]] autorelease];
            return send (m);
        }
    }

    bool sendBinary (const void* data, size_t size) override
    {
        @autoreleasepool
        {
            auto* d = [NSData dataWithBytes: data length: size];
            auto* m = [[[NSURLSessionWebSocketMessage alloc] initWithData: d] autorelease];
            return send (m);
        }
    }

    bool isConnected() const override { return state != nullptr && state->connected; }

    void close() override
    {
        if (state != nullptr)
            state->connected = false;
        closeTask();
    }

    juce::String getLastError() const override
    {
        if (state == nullptr) return {};
        const juce::ScopedLock sl (state->errorLock);
        return state->lastError;
    }

private:
    bool send (NSURLSessionWebSocketMessage* m)
    {
        if (! isConnected() || task == nil)
            return false;

        // Back-pressure: if the network can't keep up, wait (up to ~5 s) before giving up.
        for (int i = 0; state->pendingSends > 64; ++i)
        {
            if (i > 2500 || ! state->connected)
            {
                if (state->connected.exchange (false))
                    state->setError ("Upload too slow for the stream");
                return false;
            }
            juce::Thread::sleep (2);
        }

        ++state->pendingSends;
        auto st = state;
        NSURLSessionWebSocketTask* t = task;
        [task sendMessage: m completionHandler: ^(NSError* err)
        {
            --st->pendingSends;
            if (err != nil && st->connected.exchange (false))
                st->setError (describe (t, err));
        }];
        return true;
    }

    void closeTask()
    {
        if (task != nil)
        {
            [task cancelWithCloseCode: NSURLSessionWebSocketCloseCodeNormalClosure reason: nil];
            [task release];
            task = nil;
        }
        if (session != nil)
        {
            [session invalidateAndCancel];
            [session release];
            session = nil;
        }
    }

    std::shared_ptr<SharedState> state;
    NSURLSession* session = nil;
    NSURLSessionWebSocketTask* task = nil;
};

} // namespace

std::unique_ptr<WebSocketClient> createMacWebSocketClient()
{
    return std::make_unique<MacWebSocketClient>();
}

} // namespace masterlink
