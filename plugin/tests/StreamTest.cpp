// Streams a test tone through StreamEngine (the plugin's streaming core), no DAW needed.
// Usage: masterlink_streamtest <relayUrl> <sessionId> [seconds] [password]
#include <juce_core/juce_core.h>
#include "StreamEngine.h"

int main (int argc, char* argv[])
{
    const juce::String relay = argc > 1 ? argv[1] : "http://localhost:8080";
    const juce::String session = argc > 2 ? argv[2] : "enginetest";
    const int seconds = argc > 3 ? juce::String (argv[3]).getIntValue() : 10;
    const juce::String password = argc > 4 ? argv[4] : "";

    masterlink::StreamEngine engine;
    masterlink::StreamEngine::Settings s;
    s.relayUrl = relay; s.sessionId = session; s.password = password;
    engine.setSettings (s);
    constexpr double sr = 44100.0;
    engine.prepare (sr);
    engine.setStreaming (true);
    std::printf ("listen at %s\n", engine.getListenUrl().toRawUTF8());

    constexpr int block = 256;
    std::vector<float> l (block), r (block);
    const float* chans[] { l.data(), r.data() };
    juce::int64 t = 0;
    const auto start = juce::Time::getMillisecondCounterHiRes();
    int lastPrint = -1;
    while (true)
    {
        const auto elapsed = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0;
        if (elapsed > seconds) break;
        while ((double) t < elapsed * sr)
        {
            for (int i = 0; i < block; ++i, ++t)
            {
                const auto sec = (double) t / sr;
                l[(size_t) i] = (float) (0.25 * std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * sec));
                r[(size_t) i] = (float) (0.25 * std::sin (2.0 * juce::MathConstants<double>::pi * 660.0 * sec));
            }
            engine.pushAudio (chans, 2, block);
        }
        if ((int) elapsed != lastPrint)
        {
            lastPrint = (int) elapsed;
            std::printf ("t=%ds state=%d listeners=%d link=%s msg=%s\n", lastPrint, (int) engine.getState(),
                         engine.getListenerCount(), engine.getListenUrl().toRawUTF8(), engine.getStatusMessage().toRawUTF8());
            std::fflush (stdout);
        }
        juce::Thread::sleep (5);
    }
    engine.setStreaming (false);
    juce::Thread::sleep (300);
    return 0;
}
