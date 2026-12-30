#include "audio.h"
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <avrt.h>
#include <cmath>
#include <vector>
#include <random>
#include <algorithm>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace
{
    constexpr double kTwoPi = 2.0 * M_PI;

    double MidiToFreq(int midi)
    {
        return 440.0 * std::pow(2.0, (midi - 69) / 12.0);
    }

    // MIDI notes
    constexpr int G4 = 67, A4 = 69, B4 = 71, C5 = 72, D5 = 74;
    constexpr int G3 = 55, B3 = 59, D4 = 62, C4 = 60, E4 = 64, A3 = 57, Fs4 = 66, Cs4 = 61;

    struct NoteEvent
    {
        float beatStart;
        float duration;
        int   midi;
        float velocity;
    };

    struct ChordEvent
    {
        int   bar;      // 0..15
        int   notes[4]; // warm pad triad/seventh
        int   bass;
    };

    // Exact Jingle Bells chorus melody from specification (G major, 4/4)
    const NoteEvent kMelody[] = {
        // Bar 1: B4(1) B4(1) B4(2)
        {  0.0f, 0.9f, B4, 0.85f }, {  1.0f, 0.9f, B4, 0.80f }, {  2.0f, 1.8f, B4, 0.90f },
        // Bar 2: B4(1) B4(1) B4(2)
        {  4.0f, 0.9f, B4, 0.85f }, {  5.0f, 0.9f, B4, 0.80f }, {  6.0f, 1.8f, B4, 0.90f },
        // Bar 3: B4(1) D5(1) G4(1.5) A4(0.5)
        {  8.0f, 0.9f, B4, 0.85f }, {  9.0f, 0.9f, D5, 0.95f }, { 10.0f, 1.4f, G4, 0.85f }, { 11.5f, 0.48f, A4, 0.78f },
        // Bar 4: B4(4)
        { 12.0f, 3.6f, B4, 0.92f },
        // Bar 5: C5(1) C5(1) C5(1.5) C5(0.5)
        { 16.0f, 0.9f, C5, 0.90f }, { 17.0f, 0.9f, C5, 0.82f }, { 18.0f, 1.4f, C5, 0.92f }, { 19.5f, 0.48f, C5, 0.78f },
        // Bar 6: C5(1) B4(1) B4(1) B4(0.5) B4(0.5)
        { 20.0f, 0.9f, C5, 0.88f }, { 21.0f, 0.9f, B4, 0.85f }, { 22.0f, 0.9f, B4, 0.82f }, { 23.0f, 0.48f, B4, 0.76f }, { 23.5f, 0.48f, B4, 0.72f },
        // Bar 7: B4(1) A4(1) A4(1) B4(1)
        { 24.0f, 0.9f, B4, 0.84f }, { 25.0f, 0.9f, A4, 0.82f }, { 26.0f, 0.9f, A4, 0.80f }, { 27.0f, 0.9f, B4, 0.86f },
        // Bar 8: A4(2) D5(2)
        { 28.0f, 1.85f, A4, 0.88f }, { 30.0f, 1.85f, D5, 0.96f },
        // Bar 9: B4(1) B4(1) B4(2)
        { 32.0f, 0.9f, B4, 0.86f }, { 33.0f, 0.9f, B4, 0.80f }, { 34.0f, 1.8f, B4, 0.90f },
        // Bar 10: B4(1) B4(1) B4(2)
        { 36.0f, 0.9f, B4, 0.86f }, { 37.0f, 0.9f, B4, 0.80f }, { 38.0f, 1.8f, B4, 0.90f },
        // Bar 11: B4(1) D5(1) G4(1.5) A4(0.5)
        { 40.0f, 0.9f, B4, 0.85f }, { 41.0f, 0.9f, D5, 0.95f }, { 42.0f, 1.4f, G4, 0.85f }, { 43.5f, 0.48f, A4, 0.78f },
        // Bar 12: B4(4)
        { 44.0f, 3.6f, B4, 0.92f },
        // Bar 13: C5(1) C5(1) C5(1.5) C5(0.5)
        { 48.0f, 0.9f, C5, 0.90f }, { 49.0f, 0.9f, C5, 0.82f }, { 50.0f, 1.4f, C5, 0.92f }, { 51.5f, 0.48f, C5, 0.78f },
        // Bar 14: C5(1) B4(1) B4(1) B4(0.5) B4(0.5)
        { 52.0f, 0.9f, C5, 0.88f }, { 53.0f, 0.9f, B4, 0.85f }, { 54.0f, 0.9f, B4, 0.82f }, { 55.0f, 0.48f, B4, 0.76f }, { 55.5f, 0.48f, B4, 0.72f },
        // Bar 15: D5(1) D5(1) C5(1) A4(1)
        { 56.0f, 0.9f, D5, 0.92f }, { 57.0f, 0.9f, D5, 0.88f }, { 58.0f, 0.9f, C5, 0.86f }, { 59.0f, 0.9f, A4, 0.82f },
        // Bar 16: G4(4)
        { 60.0f, 4.2f, G4, 0.95f },
    };

    // Chords: G G G G | C G A7 D7 | G G G G | C G D7 G
    const ChordEvent kChords[16] = {
        {  0, { G3, B3, D4, 0   }, 43 }, // G
        {  1, { G3, B3, D4, 0   }, 43 }, // G
        {  2, { G3, B3, D4, 0   }, 43 }, // G
        {  3, { G3, B3, D4, 0   }, 43 }, // G
        {  4, { C4, E4, G4, 0   }, 48 }, // C
        {  5, { G3, B3, D4, 0   }, 43 }, // G
        {  6, { A3, Cs4, E4, G4 }, 45 }, // A7
        {  7, { D4, Fs4, A4, C5 }, 50 }, // D7
        {  8, { G3, B3, D4, 0   }, 43 }, // G
        {  9, { G3, B3, D4, 0   }, 43 }, // G
        { 10, { G3, B3, D4, 0   }, 43 }, // G
        { 11, { G3, B3, D4, 0   }, 43 }, // G
        { 12, { C4, E4, G4, 0   }, 48 }, // C
        { 13, { G3, B3, D4, 0   }, 43 }, // G
        { 14, { D4, Fs4, A4, C5 }, 50 }, // D7
        { 15, { G3, B3, D4, 0   }, 43 }, // G
    };

    struct MusicBoxVoice
    {
        bool   active = false;
        double phase = 0.0;
        double freq = 440.0;
        double env = 0.0;
        double age = 0.0;
        double decay = 1.8;
        float  vel = 0.0f;
        float  pan = 0.0f;
    };

    struct PadVoice
    {
        double phase = 0.0;
        double freq = 220.0;
        double env = 0.0;
        double targetEnv = 0.0;
    };

    struct CrackleVoice
    {
        bool  active = false;
        float env = 0.0f;
        float decay = 0.008f;
        float freq = 1800.0f;
        float phase = 0.0f;
        float pan = 0.0f;
    };

    struct SimpleComb
    {
        std::vector<float> buf;
        size_t idx = 0;
        float lp = 0.0f;
        float feedback = 0.62f;
        float damp = 0.45f;

        void Init(size_t len, float fb, float d)
        {
            buf.assign(len, 0.0f);
            idx = 0; lp = 0.0f; feedback = fb; damp = d;
        }
        float Process(float in)
        {
            float out = buf[idx];
            lp = out * (1.0f - damp) + lp * damp;
            buf[idx] = in + lp * feedback;
            idx = (idx + 1) % buf.size();
            return out;
        }
    };

    struct SimpleAllpass
    {
        std::vector<float> buf;
        size_t idx = 0;
        float gain = 0.5f;

        void Init(size_t len)
        {
            buf.assign(len, 0.0f);
            idx = 0;
        }
        float Process(float in)
        {
            float b = buf[idx];
            float out = -in + b;
            buf[idx] = in + b * gain;
            idx = (idx + 1) % buf.size();
            return out;
        }
    };
}

AudioEngine::AudioEngine() = default;

AudioEngine::~AudioEngine()
{
    Stop();
}

void AudioEngine::Start(const Settings& s)
{
    if (m_running.exchange(true)) return;
    m_fadingOut.store(false);
    m_musicGain.store(s.musicVolume / 100.0f);
    m_fireGain.store(s.fireVolume / 100.0f);
    m_thread = std::thread(&AudioEngine::ThreadProc, this);
}

void AudioEngine::BeginFadeOut()
{
    m_fadingOut.store(true);
}

void AudioEngine::Stop()
{
    m_fadingOut.store(true);
    m_running.store(false);
    if (m_thread.joinable())
        m_thread.join();
}

bool AudioEngine::ConsumeCrackleBurst(float& outStrength)
{
    float v = m_pendingBurst.exchange(0.0f, std::memory_order_relaxed);
    if (v > 0.01f)
    {
        outStrength = v;
        return true;
    }
    return false;
}

void AudioEngine::ThreadProc()
{
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool comInit = SUCCEEDED(hr);

    DWORD taskIdx = 0;
    HANDLE hMmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIdx);

    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* device = nullptr;
    IAudioClient* client = nullptr;
    IAudioRenderClient* render = nullptr;
    WAVEFORMATEX* mixFmt = nullptr;

    auto cleanup = [&]() {
        if (mixFmt) { CoTaskMemFree(mixFmt); mixFmt = nullptr; }
        if (render) { render->Release(); render = nullptr; }
        if (client) { client->Stop(); client->Release(); client = nullptr; }
        if (device) { device->Release(); device = nullptr; }
        if (enumerator) { enumerator->Release(); enumerator = nullptr; }
    };

    hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                          __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));
    if (FAILED(hr) || !enumerator)
    {
        if (hMmcss) AvRevertMmThreadCharacteristics(hMmcss);
        if (comInit) CoUninitialize();
        return;
    }

    hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
    if (FAILED(hr) || !device)
    {
        cleanup();
        if (hMmcss) AvRevertMmThreadCharacteristics(hMmcss);
        if (comInit) CoUninitialize();
        return;
    }

    hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client));
    if (FAILED(hr) || !client)
    {
        cleanup();
        if (hMmcss) AvRevertMmThreadCharacteristics(hMmcss);
        if (comInit) CoUninitialize();
        return;
    }

    hr = client->GetMixFormat(&mixFmt);
    if (FAILED(hr) || !mixFmt)
    {
        cleanup();
        if (hMmcss) AvRevertMmThreadCharacteristics(hMmcss);
        if (comInit) CoUninitialize();
        return;
    }

    // Request 48 kHz float stereo if supported, otherwise adapt to mix format
    int channels = mixFmt->nChannels;
    unsigned int sampleRate = mixFmt->nSamplesPerSec;
    bool isFloat = (mixFmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT);
    if (mixFmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && mixFmt->cbSize >= 22)
    {
        auto* ext = reinterpret_cast<WAVEFORMATEXTENSIBLE*>(mixFmt);
        if (ext->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT)
            isFloat = true;
    }

    REFERENCE_TIME bufferDuration = 600000; // 60 ms low latency shared buffer
    hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, bufferDuration, 0, mixFmt, nullptr);
    if (FAILED(hr))
    {
        cleanup();
        if (hMmcss) AvRevertMmThreadCharacteristics(hMmcss);
        if (comInit) CoUninitialize();
        return;
    }

    UINT32 bufferFrames = 0;
    client->GetBufferSize(&bufferFrames);
    hr = client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&render));
    if (FAILED(hr) || !render)
    {
        cleanup();
        if (hMmcss) AvRevertMmThreadCharacteristics(hMmcss);
        if (comInit) CoUninitialize();
        return;
    }

    client->Start();

    std::vector<float> tempBuf;
    while (m_running.load(std::memory_order_relaxed))
    {
        UINT32 padding = 0;
        hr = client->GetCurrentPadding(&padding);
        if (FAILED(hr)) break; // Device disconnected - continue visuals silently!

        UINT32 avail = bufferFrames - padding;
        if (avail > 0)
        {
            BYTE* data = nullptr;
            hr = render->GetBuffer(avail, &data);
            if (FAILED(hr)) break;

            if (isFloat)
            {
                RenderFrames(reinterpret_cast<float*>(data), avail, channels, sampleRate);
            }
            else
            {
                tempBuf.resize(static_cast<size_t>(avail) * channels);
                RenderFrames(tempBuf.data(), avail, channels, sampleRate);
                if (mixFmt->wBitsPerSample == 16)
                {
                    auto* dst = reinterpret_cast<int16_t*>(data);
                    for (size_t i = 0; i < tempBuf.size(); ++i)
                    {
                        float v = std::max(-1.0f, std::min(1.0f, tempBuf[i]));
                        dst[i] = static_cast<int16_t>(v * 32767.0f);
                    }
                }
            }
            render->ReleaseBuffer(avail, 0);
        }
        Sleep(8);
    }

    cleanup();
    if (hMmcss) AvRevertMmThreadCharacteristics(hMmcss);
    if (comInit) CoUninitialize();
}

void AudioEngine::RenderFrames(float* outInterleaved, unsigned int frames, int channels, unsigned int sampleRate)
{
    static thread_local bool initialized = false;
    static thread_local std::mt19937 rng(0xC021FACE);
    static thread_local std::uniform_real_distribution<float> dist01(0.0f, 1.0f);
    static thread_local std::uniform_real_distribution<float> distN(-1.0f, 1.0f);

    static thread_local MusicBoxVoice voices[32];
    static thread_local PadVoice pad[4];
    static thread_local CrackleVoice crackles[10];
    static thread_local SimpleComb combL[4], combR[4];
    static thread_local SimpleAllpass apL[2], apR[2];

    static thread_local double masterTime = 0.0;
    static thread_local float masterFade = 0.0f;
    static thread_local float noiseLP1 = 0.0f, noiseLP2 = 0.0f;
    static thread_local float sleighEnv = 0.0f;
    static thread_local double sleighPhase = 0.0;
    static thread_local double bassPhase = 0.0, bassEnv = 0.0, bassFreq = 98.0;

    static thread_local int variation = 0;
    static thread_local bool inPause = true;
    static thread_local double pauseTimer = 0.8; // start energetic music right after quick fade-in
    static thread_local double songBeat = 0.0;
    static thread_local double bpm = 120.0;
    static thread_local size_t nextNoteIdx = 0;
    static thread_local int lastBar = -1;
    static thread_local int lastArpStep = -1;
    static thread_local int lastBellStep = -1;
    static thread_local double nextCrackleTime = 0.6;

    if (!initialized)
    {
        initialized = true;
        float scale = sampleRate / 48000.0f;
        // Small warm wooden room reverb
        combL[0].Init(static_cast<size_t>(1116 * scale), 0.64f, 0.42f);
        combL[1].Init(static_cast<size_t>(1356 * scale), 0.62f, 0.45f);
        combL[2].Init(static_cast<size_t>(1491 * scale), 0.60f, 0.48f);
        combL[3].Init(static_cast<size_t>(1617 * scale), 0.58f, 0.50f);
        combR[0].Init(static_cast<size_t>(1139 * scale), 0.64f, 0.42f);
        combR[1].Init(static_cast<size_t>(1379 * scale), 0.62f, 0.45f);
        combR[2].Init(static_cast<size_t>(1514 * scale), 0.60f, 0.48f);
        combR[3].Init(static_cast<size_t>(1640 * scale), 0.58f, 0.50f);
        apL[0].Init(static_cast<size_t>(225 * scale));
        apL[1].Init(static_cast<size_t>(341 * scale));
        apR[0].Init(static_cast<size_t>(248 * scale));
        apR[1].Init(static_cast<size_t>(364 * scale));
    }

    const double dt = 1.0 / sampleRate;
    const float musicGain = m_musicGain.load(std::memory_order_relaxed);
    const float fireGain  = m_fireGain.load(std::memory_order_relaxed);
    const float fireInt   = m_fireIntensity.load(std::memory_order_relaxed);
    const bool  fadingOut = m_fadingOut.load(std::memory_order_relaxed);

    auto triggerVoice = [&](int midi, float vel, float decaySec, float pan) {
        int chosen = 0;
        double lowestEnv = 1e9;
        for (int vi = 0; vi < 32; ++vi)
        {
            if (!voices[vi].active)
            {
                chosen = vi;
                break;
            }
            if (voices[vi].env < lowestEnv)
            {
                lowestEnv = voices[vi].env;
                chosen = vi;
            }
        }
        auto& v = voices[chosen];
        v.active = true;
        v.phase = 0.0;
        v.freq = MidiToFreq(midi);
        v.env = 1.0;
        v.age = 0.0;
        v.decay = decaySec;
        v.vel = vel * (0.93f + dist01(rng) * 0.14f); // subtle humanization, never drops out
        v.pan = pan;
    };

    for (unsigned int i = 0; i < frames; ++i)
    {
        masterTime += dt;

        // Smooth 3 s fade-in on startup, 150 ms fade-out on exit
        if (fadingOut)
            masterFade = std::max(0.0f, masterFade - static_cast<float>(dt / 0.15));
        else
            masterFade = std::min(1.0f, masterFade + static_cast<float>(dt / 3.0));

        // --- Music Sequencer (4 variations + 8-20 s pauses) ---
        if (inPause)
        {
            pauseTimer -= dt;
            for (int p = 0; p < 4; ++p) pad[p].targetEnv = 0.0;
            if (pauseTimer <= 0.0)
            {
                inPause = false;
                songBeat = 0.0;
                nextNoteIdx = 0;
                lastBar = -1;
                lastArpStep = -1;
                lastBellStep = -1;
                bpm = 114.0 + dist01(rng) * 12.0; // Energetic 114..126 BPM
            }
        }
        else
        {
            const double beatsPerSec = bpm / 60.0;
            songBeat += dt * beatsPerSec;

            // Deterministic note triggering (fixes premature/dropped notes from per-sample jitter)
            const size_t numNotes = sizeof(kMelody) / sizeof(kMelody[0]);
            while (nextNoteIdx < numNotes && songBeat >= kMelody[nextNoteIdx].beatStart)
            {
                const auto& n = kMelody[nextNoteIdx++];
                int midi = n.midi + ((variation == 2) ? 12 : 0); // Variation 2: octave higher
                float pan = std::max(-0.45f, std::min(0.45f, (midi - 70) * 0.03f));
                triggerVoice(midi, n.velocity, (variation == 2) ? 1.8f : 1.55f, pan);
            }

            // Bar chord updates (always keep warm pad alive so accompaniment never vanishes!)
            int bar = std::min(15, static_cast<int>(songBeat / 4.0));
            if (bar != lastBar && songBeat < 64.0)
            {
                lastBar = bar;
                const auto& ch = kChords[bar];
                double padLevel = (variation == 0) ? 0.18 : 0.26;
                for (int p = 0; p < 4; ++p)
                {
                    int chordNote = (ch.notes[p] > 0) ? ch.notes[p] : (ch.notes[0] + 12);
                    pad[p].freq = MidiToFreq(chordNote);
                    pad[p].targetEnv = padLevel;
                }
                // Steady warm bass on beat 1
                bassFreq = MidiToFreq(ch.bass);
                bassEnv = 0.56;
            }

            // Crisp rhythmic sleigh bells & chime pulse!
            if (songBeat < 64.0)
            {
                int bellSub = (variation == 2 || variation == 3) ? 2 : 1; // 8th-note energy on upbeat variations
                int bellStep = static_cast<int>(songBeat * bellSub);
                if (bellStep != lastBellStep)
                {
                    lastBellStep = bellStep;
                    bool onBeat = (bellStep % bellSub == 0);
                    sleighEnv = onBeat ? 0.55f : 0.30f;

                    // Extra bouncy fifth bass hit on beat 3
                    if (onBeat && ((bellStep / bellSub) % 4 == 2))
                    {
                        bassFreq = MidiToFreq(kChords[bar].bass + 7);
                        bassEnv = 0.36;
                    }
                }
            }

            // Lively harp/bell arpeggio on variations 1 & 3
            if ((variation == 1 || variation == 3) && songBeat < 64.0)
            {
                int arpStep = static_cast<int>(songBeat * 2.0);
                if (arpStep != lastArpStep)
                {
                    lastArpStep = arpStep;
                    const auto& ch = kChords[bar];
                    int idx = arpStep % 3;
                    if (ch.notes[idx] > 0)
                        triggerVoice(ch.notes[idx] + 12, 0.34f, 1.15f, (idx - 1) * 0.30f);
                }
            }

            if (songBeat >= 65.0)
            {
                inPause = true;
                pauseTimer = 4.0 + dist01(rng) * 4.0; // Lively 4–8 s pause
                variation = (variation + 1) % 4;
            }
        }

        // --- Render Sparkling Festive Bell / Celesta ---
        float musicL = 0.0f, musicR = 0.0f;
        for (auto& v : voices)
        {
            if (!v.active) continue;
            v.age += dt;
            v.phase += kTwoPi * v.freq * dt;
            double attack = std::min(1.0, v.age / 0.003); // crisp bell strike
            v.env = std::exp(-v.age / v.decay);
            if (v.env < 0.0005 && v.age > 0.1)
            {
                v.active = false;
                continue;
            }
            // Rich bell harmonic & inharmonic partials (handbell / sleigh chime shimmer)
            double fm = std::sin(v.phase * 2.76) * 0.45 * std::exp(-v.age * 5.2);
            double s = std::sin(v.phase + fm)
                     + 0.34 * std::sin(v.phase * 2.0)  * std::exp(-v.age * 2.0)
                     + 0.22 * std::sin(v.phase * 2.76) * std::exp(-v.age * 3.4)
                     + 0.14 * std::sin(v.phase * 4.07) * std::exp(-v.age * 5.6)
                     + 0.08 * std::sin(v.phase * 5.40) * std::exp(-v.age * 8.0);
            float out = static_cast<float>(s * attack * v.env * v.vel * 0.26);
            musicL += out * (0.5f - v.pan * 0.5f);
            musicR += out * (0.5f + v.pan * 0.5f);
        }

        // --- Render Warm Pad ---
        float padSum = 0.0f;
        for (int p = 0; p < 4; ++p)
        {
            pad[p].env += (pad[p].targetEnv - pad[p].env) * dt * 0.9;
            if (pad[p].env > 0.001)
            {
                pad[p].phase += kTwoPi * pad[p].freq * dt;
                double s = std::sin(pad[p].phase) * 0.7 + std::sin(pad[p].phase * 1.003) * 0.3;
                padSum += static_cast<float>(s * pad[p].env * 0.11);
            }
        }
        musicL += padSum * 0.95f;
        musicR += padSum * 1.05f;

        // --- Render Soft Bass ---
        if (bassEnv > 0.001)
        {
            bassPhase += kTwoPi * bassFreq * dt;
            bassEnv *= std::exp(-dt * 1.15);
            float b = static_cast<float>(std::sin(bassPhase) * bassEnv * 0.18);
            musicL += b;
            musicR += b;
        }

        // --- Crisp Sparkling Sleigh Bells (ringing metallic jingle + shimmer) ---
        if (sleighEnv > 0.0005f)
        {
            sleighEnv *= static_cast<float>(std::exp(-dt * 11.5));
            sleighPhase += kTwoPi * 3520.0 * dt;
            double bells = std::sin(sleighPhase)
                         + 0.85 * std::sin(sleighPhase * 1.43)
                         + 0.70 * std::sin(sleighPhase * 1.91)
                         + 0.55 * std::sin(sleighPhase * 2.67);
            float shimmer = (static_cast<float>(bells) * 0.14f + distN(rng) * 0.28f) * sleighEnv * 0.42f;
            musicL += shimmer * 0.88f;
            musicR += shimmer * 1.12f;
        }

        // --- Small Wooden Room Reverb ---
        float revInL = musicL, revInR = musicR;
        float wetL = 0.0f, wetR = 0.0f;
        for (int c = 0; c < 4; ++c)
        {
            wetL += combL[c].Process(revInL);
            wetR += combR[c].Process(revInR);
        }
        wetL = apL[1].Process(apL[0].Process(wetL * 0.25f));
        wetR = apR[1].Process(apR[0].Process(wetR * 0.25f));

        musicL = (musicL * 0.72f + wetL * 0.28f) * musicGain;
        musicR = (musicR * 0.72f + wetR * 0.28f) * musicGain;

        // --- Fireplace Sound Synthesis ---
        // Low rumble from double-pole low-pass filtered noise
        float wn = distN(rng);
        noiseLP1 += (wn - noiseLP1) * 0.014f;
        noiseLP2 += (noiseLP1 - noiseLP2) * 0.008f;
        float rumbleMod = 0.82f + 0.18f * static_cast<float>(std::sin(masterTime * 0.9) * std::cos(masterTime * 0.37));
        float rumble = noiseLP2 * 0.65f * rumbleMod * fireInt;

        // Random crackles & pops synced with GPU spark bursts
        if (masterTime >= nextCrackleTime)
        {
            float strength = 0.35f + dist01(rng) * 0.65f;
            for (auto& cr : crackles)
            {
                if (!cr.active)
                {
                    cr.active = true;
                    cr.env = strength;
                    cr.decay = 0.0025f + dist01(rng) * 0.008f;
                    cr.freq = 900.0f + dist01(rng) * 2600.0f;
                    cr.phase = 0.0f;
                    cr.pan = distN(rng) * 0.55f;
                    break;
                }
            }
            if (strength > 0.68f)
                m_pendingBurst.store(strength, std::memory_order_relaxed);
            nextCrackleTime = masterTime + 0.25 + std::pow(dist01(rng), 1.8) * 1.65;
        }

        float crkL = 0.0f, crkR = 0.0f;
        for (auto& cr : crackles)
        {
            if (!cr.active) continue;
            cr.phase += static_cast<float>(kTwoPi * cr.freq * dt);
            cr.env *= static_cast<float>(std::exp(-dt / cr.decay));
            if (cr.env < 0.002f) { cr.active = false; continue; }
            float pop = (std::sin(cr.phase) * 0.55f + distN(rng) * 0.45f) * cr.env * 0.42f;
            crkL += pop * (0.5f - cr.pan * 0.5f);
            crkR += pop * (0.5f + cr.pan * 0.5f);
        }

        float fireL = (rumble * 0.96f + crkL) * fireGain;
        float fireR = (rumble * 1.04f + crkR) * fireGain;

        // Soft limiter to guarantee zero clipping
        float outL = std::tanh((musicL + fireL) * masterFade);
        float outR = std::tanh((musicR + fireR) * masterFade);

        if (channels >= 2)
        {
            outInterleaved[i * channels + 0] = outL;
            outInterleaved[i * channels + 1] = outR;
            for (int ch = 2; ch < channels; ++ch)
                outInterleaved[i * channels + ch] = 0.0f;
        }
        else if (channels == 1)
        {
            outInterleaved[i] = 0.5f * (outL + outR);
        }
    }
}
