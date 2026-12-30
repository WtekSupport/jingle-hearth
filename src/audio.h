#pragma once
#include <atomic>
#include <thread>
#include "settings.h"

class AudioEngine
{
public:
    AudioEngine();
    ~AudioEngine();

    void Start(const Settings& s);
    void BeginFadeOut(); // 150 ms smooth fade out
    void Stop();

    // Shared real-time link between renderer and audio
    void SetFireIntensity(float level) { m_fireIntensity.store(level, std::memory_order_relaxed); }
    bool ConsumeCrackleBurst(float& outStrength); // true when audio triggered a crackle pop

private:
    void ThreadProc();
    void RenderFrames(float* outInterleaved, unsigned int frames, int channels, unsigned int sampleRate);

    std::atomic<bool> m_running{ false };
    std::atomic<bool> m_fadingOut{ false };
    std::atomic<float> m_musicGain{ 0.35f };
    std::atomic<float> m_fireGain{ 0.50f };
    std::atomic<float> m_fireIntensity{ 1.0f };
    std::atomic<float> m_pendingBurst{ 0.0f };

    std::thread m_thread;
};
