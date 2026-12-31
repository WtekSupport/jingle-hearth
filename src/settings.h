#pragma once
#include <windows.h>

enum class QualityMode : DWORD
{
    Auto   = 0,
    Low    = 1,
    Medium = 2,
    High   = 3,
};

enum class ResolutionMode : DWORD
{
    Auto     = 0,
    Scale50  = 1,
    Scale75  = 2,
    Scale100 = 3,
};

enum class FpsLimit : DWORD
{
    Fps24     = 0,
    Fps30     = 1,
    Fps45     = 2,
    Fps60     = 3,
    Unlimited = 4,
};

inline int GetTargetFps(FpsLimit limit)
{
    switch (limit)
    {
    case FpsLimit::Fps24:     return 24;
    case FpsLimit::Fps30:     return 30;
    case FpsLimit::Fps45:     return 45;
    case FpsLimit::Fps60:     return 60;
    case FpsLimit::Unlimited: return 0;
    default:                  return 30;
    }
}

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
    ResolutionMode resolution = ResolutionMode::Auto;
    FpsLimit fpsLimit = FpsLimit::Fps30;
    FireIntensity intensity = FireIntensity::Calm;
    OtherMonitorsMode otherMonitors = OtherMonitorsMode::Glow;
    bool decorEnabled = true;
    bool clockEnabled = false;
    bool wallpaperSoundEnabled = false;
    wchar_t boxNameFolders[64] = L"Folders & System";
    wchar_t boxNameApps[64]    = L"Apps";
    wchar_t boxNameFiles[64]   = L"Files & Media";

    static Settings Defaults() { return Settings{}; }
};

void LoadSettings(Settings& out);
void SaveSettings(const Settings& s);
bool ShowSettingsDialog(HINSTANCE hInst, HWND parent, Settings& s);
