#pragma once

#include <juce_core/juce_core.h>
#include <functional>
#include <memory>

namespace masterlink
{

/** Minimal client-side WebSocket used to push audio to the relay.

    connect() blocks until the socket is open or fails. sendText/sendBinary
    may be called from one sending thread; onText is called from an internal
    thread. On macOS the implementation uses NSURLSession, which handles both
    ws:// and wss:// (TLS). Elsewhere a portable implementation handles ws://.
*/
class WebSocketClient
{
public:
    virtual ~WebSocketClient() = default;

    virtual bool connect (const juce::String& url, int timeoutMs) = 0;
    virtual bool sendText (const juce::String& text) = 0;
    virtual bool sendBinary (const void* data, size_t size) = 0;
    virtual bool isConnected() const = 0;
    virtual void close() = 0;

    /** Last error or close reason, for display. */
    virtual juce::String getLastError() const = 0;

    /** Called with each text message received. Set before connect(). */
    std::function<void (const juce::String&)> onText;

    /** Creates the best implementation for this platform. */
    static std::unique_ptr<WebSocketClient> create();

    /** Portable ws:// client built on juce::StreamingSocket. */
    static std::unique_ptr<WebSocketClient> createPlain();
};

} // namespace masterlink
