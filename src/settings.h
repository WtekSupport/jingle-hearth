#pragma once
#include <windows.h>

enum class QualityMode : DWORD
{
    Auto   = 0,
    Low    = 1,
    Medium = 2,
    High   = 3,
};

enum class FireIntensity : DWORD
{
    Smoldering = 0, // Smoldering embers
    Calm       = 1, // Medium fire
    Bright     = 2, // Large roaring fire
};

enum class OtherMonitorsMode : DWORD
{
    Glow  = 0, // Warm glow
    Black = 1, // Pure black
};

struct Settings
{
    int musicVolume = 35;                                  // 0..100
    int fireVolume  = 50;                                  // 0..100
    QualityMode quality = QualityMode::Auto;
    FireIntensity intensity = FireIntensity::Calm;
    OtherMonitorsMode otherMonitors = OtherMonitorsMode::Glow;
    bool decorEnabled = true;
    bool clockEnabled = false;
    bool wallpaperSoundEnabled = false;

    static Settings Defaults() { return Settings{}; }
};

void LoadSettings(Settings& out);
void SaveSettings(const Settings& s);
bool ShowSettingsDialog(HINSTANCE hInst, HWND parent, Settings& s);
