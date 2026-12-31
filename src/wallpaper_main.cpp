#include <windows.h>
#include <shellapi.h>
#include <vector>
#include <string>
#include <algorithm>
#include <cwchar>
#include <cstdint>
#include "resource.h"
#include "settings.h"
#include "audio.h"
#include "renderer.h"
#include "snow_globes.h"

namespace
{
    constexpr UINT WM_TRAYICON       = WM_APP + 1;
    constexpr UINT ID_TRAY_ICON      = 1;
    constexpr UINT IDM_SETTINGS      = 4001;
    constexpr UINT IDM_PAUSE         = 4002;
    constexpr UINT IDM_AUTOSTART     = 4003;
    constexpr UINT IDM_SNOW_GLOBES   = 4004;
    constexpr UINT IDM_GROUP_BOXES   = 4005;
    constexpr UINT IDM_REFRESH_ICONS = 4006;
    constexpr UINT IDM_RESET_LAYOUT  = 4007;
    constexpr UINT IDM_SOUND         = 4008;
    constexpr UINT IDM_EXIT          = 4009;

    const wchar_t* kRunKeyPath       = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    const wchar_t* kRunValueName     = L"FireplaceWallpaper";

    struct MonitorInfoEx
    {
        RECT rect;
        bool isPrimary;
    };

    struct AppState
    {
        HINSTANCE hInst = nullptr;
        HWND msgHwnd = nullptr;
        HWND hostWorkerW = nullptr;
        NOTIFYICONDATAW nid{};
        std::vector<MonitorInfoEx> monitors;
        std::vector<HWND> windows;
        FireplaceRenderer renderer;
        SnowGlobeIcons snowGlobes;
        AudioEngine audio;
        Settings settings;
        bool audioActive = false;
        bool paused = false;
        bool shouldExit = false;
    };

    AppState g_app;

    BOOL CALLBACK MonitorEnumProc(HMONITOR hMon, HDC, LPRECT, LPARAM)
    {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hMon, &mi))
        {
            MonitorInfoEx info;
            info.rect = mi.rcMonitor;
            info.isPrimary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
            g_app.monitors.push_back(info);
        }
        return TRUE;
    }

    HWND FindWorkerW()
    {
        HWND progman = FindWindowW(L"Progman", nullptr);
        if (!progman)
            return nullptr;

        // Ask Progman to spawn a WorkerW behind the desktop icons (SHELLDLL_DefView)
        DWORD_PTR result = 0;
        SendMessageTimeoutW(progman, 0x052C, 0x0D, 0x1, SMTO_NORMAL, 1000, &result);
        SendMessageTimeoutW(progman, 0x052C, 0x0D, 0x0, SMTO_NORMAL, 1000, &result);

        HWND workerW = nullptr;
        EnumWindows([](HWND topHandle, LPARAM lParam) -> BOOL {
            HWND shellView = FindWindowExW(topHandle, nullptr, L"SHELLDLL_DefView", nullptr);
            if (shellView)
            {
                HWND* out = reinterpret_cast<HWND*>(lParam);
                *out = FindWindowExW(nullptr, topHandle, L"WorkerW", nullptr);
                return FALSE;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&workerW));

        // Windows 11 24H2+ fallback: WorkerW may live as a child of Progman
        if (!workerW)
            workerW = FindWindowExW(progman, nullptr, L"WorkerW", nullptr);

        return workerW ? workerW : progman;
    }

    bool IsAutostartEnabled()
    {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
            return false;
        wchar_t buf[MAX_PATH * 2]{};
        DWORD size = sizeof(buf);
        DWORD type = 0;
        bool exists = (RegQueryValueExW(hKey, kRunValueName, nullptr, &type, reinterpret_cast<BYTE*>(buf), &size) == ERROR_SUCCESS &&
                       (type == REG_SZ || type == REG_EXPAND_SZ));
        RegCloseKey(hKey);
        return exists;
    }

    void SetAutostartEnabled(bool enable)
    {
        HKEY hKey = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS)
            return;
        if (enable)
        {
            wchar_t path[MAX_PATH]{};
            GetModuleFileNameW(nullptr, path, MAX_PATH);
            std::wstring quoted = L"\"";
            quoted += path;
            quoted += L"\"";
            RegSetValueExW(hKey, kRunValueName, 0, REG_SZ,
                reinterpret_cast<const BYTE*>(quoted.c_str()),
                static_cast<DWORD>((quoted.size() + 1) * sizeof(wchar_t)));
        }
        else
        {
            RegDeleteValueW(hKey, kRunValueName);
        }
        RegCloseKey(hKey);
    }

    HWND FindDesktopListViewForRecovery()
    {
        HWND progman = FindWindowW(L"Progman", nullptr);
        if (progman)
        {
            HWND shellView = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
            if (shellView)
            {
                HWND lv = FindWindowExW(shellView, nullptr, L"SysListView32", nullptr);
                if (lv) return lv;
            }
        }
        HWND found = nullptr;
        EnumWindows([](HWND top, LPARAM lp) -> BOOL {
            HWND shellView = FindWindowExW(top, nullptr, L"SHELLDLL_DefView", nullptr);
            if (shellView)
            {
                HWND lv = FindWindowExW(shellView, nullptr, L"SysListView32", nullptr);
                if (lv)
                {
                    *reinterpret_cast<HWND*>(lp) = lv;
                    return FALSE;
                }
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&found));
        return found;
    }

    int RunIconWatchdog(const wchar_t* args)
    {
        unsigned long parentPid = 0;
        unsigned long long hwndVal = 0;
        wchar_t eventName[128]{};
        if (swscanf_s(args, L"%lu %llx %127ls", &parentPid, &hwndVal, eventName, static_cast<unsigned>(_countof(eventName))) < 2)
            return 0;

        HANDLE hParent = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(parentPid));
        if (!hParent)
        {
            HWND lv = reinterpret_cast<HWND>(static_cast<uintptr_t>(hwndVal));
            if (!lv || !IsWindow(lv)) lv = FindDesktopListViewForRecovery();
            if (lv) { ShowWindow(lv, SW_SHOW); InvalidateRect(lv, nullptr, TRUE); }
            return 0;
        }

        HANDLE hStop = (eventName[0] != L'\0') ? OpenEventW(SYNCHRONIZE, FALSE, eventName) : nullptr;
        HANDLE handles[2] = { hParent, hStop };
        DWORD count = hStop ? 2u : 1u;
        DWORD waitRes = WaitForMultipleObjects(count, handles, FALSE, INFINITE);

        if (waitRes == WAIT_OBJECT_0)
        {
            HWND lv = reinterpret_cast<HWND>(static_cast<uintptr_t>(hwndVal));
            if (!lv || !IsWindow(lv)) lv = FindDesktopListViewForRecovery();
            if (lv)
            {
                ShowWindow(lv, SW_SHOW);
                InvalidateRect(lv, nullptr, TRUE);
            }
            HKEY hKey = nullptr;
            if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Fireplace", 0, KEY_WRITE, &hKey) == ERROR_SUCCESS)
            {
                DWORD zero = 0;
                RegSetValueExW(hKey, L"IconsHiddenByApp", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&zero), sizeof(zero));
                RegCloseKey(hKey);
            }
            SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, nullptr, SPIF_SENDCHANGE);
        }

        if (hStop) CloseHandle(hStop);
        CloseHandle(hParent);
        return 0;
    }

    void InitRenderer()
    {
        if (g_app.windows.empty() || g_app.monitors.empty())
            return;

        g_app.renderer.Shutdown();
        const RECT& pr = g_app.monitors[0].rect;
        g_app.renderer.Initialize(g_app.windows[0], pr.right - pr.left, pr.bottom - pr.top, g_app.settings, false, true);
        for (size_t i = 1; i < g_app.windows.size(); ++i)
        {
            const RECT& mr = g_app.monitors[i].rect;
            g_app.renderer.AddSecondaryWindow(g_app.windows[i], mr.right - mr.left, mr.bottom - mr.top);
        }
        g_app.snowGlobes.SyncToRenderer();
    }

    void DestroyWallpaperWindows()
    {
        g_app.renderer.Shutdown();
        for (HWND hw : g_app.windows)
            DestroyWindow(hw);
        g_app.windows.clear();
    }

    void CreateWallpaperWindows()
    {
        DestroyWallpaperWindows();

        g_app.monitors.clear();
        EnumDisplayMonitors(nullptr, nullptr, MonitorEnumProc, 0);
        if (g_app.monitors.empty())
        {
            RECT r{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
            g_app.monitors.push_back({ r, true });
        }
        std::stable_partition(g_app.monitors.begin(), g_app.monitors.end(),
            [](const MonitorInfoEx& m) { return m.isPrimary; });

        g_app.hostWorkerW = FindWorkerW();
        if (!g_app.hostWorkerW)
            return;

        for (size_t i = 0; i < g_app.monitors.size(); ++i)
        {
            RECT r = g_app.monitors[i].rect;
            int w = r.right - r.left;
            int h = r.bottom - r.top;

            POINT pt{ r.left, r.top };
            ScreenToClient(g_app.hostWorkerW, &pt);

            HWND hw = CreateWindowExW(
                WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                L"FireplaceWallpaperClass",
                L"Fireplace Wallpaper",
                WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                pt.x, pt.y, w, h,
                g_app.hostWorkerW,
                nullptr, g_app.hInst, nullptr);

            if (hw)
            {
                g_app.windows.push_back(hw);
            }
        }

        InitRenderer();
        if (!g_app.monitors.empty())
            g_app.snowGlobes.UpdateLayout(g_app.monitors[0].rect);
    }

    void SyncAudioState()
    {
        bool wantAudio = g_app.settings.wallpaperSoundEnabled && !g_app.paused && !g_app.shouldExit;
        if (wantAudio && !g_app.audioActive)
        {
            g_app.audio.Start(g_app.settings);
            g_app.audioActive = true;
        }
        else if (!wantAudio && g_app.audioActive)
        {
            g_app.audio.BeginFadeOut();
            Sleep(120);
            g_app.audio.Stop();
            g_app.audioActive = false;
        }
    }

    void RestartAudioWithSettings()
    {
        if (g_app.audioActive)
        {
            g_app.audio.Stop();
            g_app.audioActive = false;
        }
        SyncAudioState();
    }

    void ShowTrayMenu(HWND hwnd)
    {
        POINT pt{};
        GetCursorPos(&pt);

        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, IDM_SETTINGS, L"Settings...");
        AppendMenuW(menu, MF_STRING | (g_app.settings.wallpaperSoundEnabled ? MF_CHECKED : 0), IDM_SOUND, L"Sound");
        AppendMenuW(menu, MF_STRING | (g_app.snowGlobes.IsEnabled() ? MF_CHECKED : 0), IDM_SNOW_GLOBES, L"Snow Globe Icons");
        AppendMenuW(menu, MF_STRING | (g_app.snowGlobes.IsGroupedInBoxes() ? MF_CHECKED : 0), IDM_GROUP_BOXES, L"Group in Gift Boxes");
        AppendMenuW(menu, MF_STRING, IDM_REFRESH_ICONS, L"Refresh Icons");
        AppendMenuW(menu, MF_STRING, IDM_RESET_LAYOUT, L"Reset Globe Layout");
        AppendMenuW(menu, MF_STRING | (g_app.paused ? MF_CHECKED : 0), IDM_PAUSE, L"Pause");
        AppendMenuW(menu, MF_STRING | (IsAutostartEnabled() ? MF_CHECKED : 0), IDM_AUTOSTART, L"Start with Windows");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, IDM_EXIT, L"Exit");

        SetForegroundWindow(hwnd);
        TrackPopupMenu(menu, TPM_BOTTOMALIGN | TPM_LEFTALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
        PostMessageW(hwnd, WM_NULL, 0, 0);
        DestroyMenu(menu);
    }

    void AddTrayIcon(HWND hwnd)
    {
        g_app.nid = {};
        g_app.nid.cbSize = sizeof(g_app.nid);
        g_app.nid.hWnd = hwnd;
        g_app.nid.uID = ID_TRAY_ICON;
        g_app.nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        g_app.nid.uCallbackMessage = WM_TRAYICON;
        HICON hTrayIcon = static_cast<HICON>(LoadImageW(
            g_app.hInst,
            MAKEINTRESOURCEW(IDI_MAIN),
            IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON),
            GetSystemMetrics(SM_CYSMICON),
            LR_DEFAULTCOLOR));
        g_app.nid.hIcon = hTrayIcon ? hTrayIcon : LoadIconW(g_app.hInst, MAKEINTRESOURCEW(IDI_MAIN));
        wcscpy_s(g_app.nid.szTip, L"Fireplace Live Wallpaper");
        Shell_NotifyIconW(NIM_ADD, &g_app.nid);
    }

    void RemoveTrayIcon()
    {
        Shell_NotifyIconW(NIM_DELETE, &g_app.nid);
        if (g_app.nid.hIcon)
        {
            DestroyIcon(g_app.nid.hIcon);
            g_app.nid.hIcon = nullptr;
        }
    }

    bool IsDesktopCoveredByMaximizedWindow()
    {
        if (g_app.monitors.empty()) return false;
        HWND fg = GetForegroundWindow();
        if (!fg || !IsWindowVisible(fg) || IsIconic(fg)) return false;

        DWORD fgPid = 0;
        GetWindowThreadProcessId(fg, &fgPid);
        if (fgPid == GetCurrentProcessId())
            return false;

        wchar_t cls[64]{};
        GetClassNameW(fg, cls, 64);
        if (wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0 ||
            wcscmp(cls, L"Shell_TrayWnd") == 0 || wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0 ||
            wcscmp(cls, L"FireplaceSnowGlobeOverlayClass") == 0)
            return false;

        QUERY_USER_NOTIFICATION_STATE quns = QUNS_ACCEPTS_NOTIFICATIONS;
        if (SUCCEEDED(SHQueryUserNotificationState(&quns)))
        {
            if (quns == QUNS_RUNNING_D3D_FULL_SCREEN || quns == QUNS_PRESENTATION_MODE)
                return true;
        }

        RECT wr{};
        if (!GetWindowRect(fg, &wr)) return false;
        const RECT& mr = g_app.monitors[0].rect;
        int mw = mr.right - mr.left;
        int mh = mr.bottom - mr.top;
        if (mw <= 0 || mh <= 0) return false;

        int ix = std::max(0L, std::min(wr.right, mr.right) - std::max(wr.left, mr.left));
        int iy = std::max(0L, std::min(wr.bottom, mr.bottom) - std::max(wr.top, mr.top));
        // If a foreground app covers >= 94% of the primary monitor, auto-pause GPU rendering!
        return (static_cast<double>(ix) * static_cast<double>(iy)) >= (static_cast<double>(mw) * static_cast<double>(mh) * 0.94);
    }

    LRESULT CALLBACK WallpaperWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        if (msg == WM_ERASEBKGND)
            return 1;
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    LRESULT CALLBACK MessageWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        switch (msg)
        {
        case WM_TRAYICON:
            if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU)
            {
                ShowTrayMenu(hwnd);
            }
            else if (lParam == WM_LBUTTONDBLCLK)
            {
                if (ShowSettingsDialog(g_app.hInst, hwnd, g_app.settings))
                {
                    g_app.snowGlobes.SetBoxNames(g_app.settings.boxNameFolders, g_app.settings.boxNameApps, g_app.settings.boxNameFiles);
                    InitRenderer();
                    RestartAudioWithSettings();
                }
                return 0;
            }
            return 0;

        case WM_COMMAND:
            switch (LOWORD(wParam))
            {
            case IDM_SETTINGS:
                if (ShowSettingsDialog(g_app.hInst, hwnd, g_app.settings))
                {
                    g_app.snowGlobes.SetBoxNames(g_app.settings.boxNameFolders, g_app.settings.boxNameApps, g_app.settings.boxNameFiles);
                    InitRenderer();
                    RestartAudioWithSettings();
                }
                return 0;

            case IDM_SOUND:
                g_app.settings.wallpaperSoundEnabled = !g_app.settings.wallpaperSoundEnabled;
                SaveSettings(g_app.settings);
                SyncAudioState();
                return 0;

            case IDM_SNOW_GLOBES:
                g_app.snowGlobes.SetEnabled(!g_app.snowGlobes.IsEnabled());
                return 0;

            case IDM_GROUP_BOXES:
                g_app.snowGlobes.SetGroupedInBoxes(!g_app.snowGlobes.IsGroupedInBoxes());
                return 0;

            case IDM_REFRESH_ICONS:
                g_app.snowGlobes.RefreshIcons();
                return 0;

            case IDM_RESET_LAYOUT:
                g_app.snowGlobes.ResetLayout();
                return 0;

            case IDM_PAUSE:
                g_app.paused = !g_app.paused;
                SyncAudioState();
                return 0;

            case IDM_AUTOSTART:
                SetAutostartEnabled(!IsAutostartEnabled());
                return 0;

            case IDM_EXIT:
                g_app.shouldExit = true;
                PostQuitMessage(0);
                return 0;
            }
            break;

        case WM_DISPLAYCHANGE:
            CreateWallpaperWindows();
            return 0;

        case WM_DESTROY:
            g_app.shouldExit = true;
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR lpCmdLine, int)
{
    if (lpCmdLine)
    {
        const wchar_t* tag = wcsstr(lpCmdLine, L"--watch-icons ");
        if (tag)
            return RunIconWatchdog(tag + 14);
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);

    // Ensure single instance
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\FireplaceWallpaperMutex");
    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

    g_app.hInst = hInst;
    LoadSettings(g_app.settings);

    // Register wallpaper surface class
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WallpaperWndProc;
    wc.hInstance = hInst;
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = L"FireplaceWallpaperClass";
    RegisterClassExW(&wc);

    // Register hidden message / tray owner window class
    WNDCLASSEXW mwc{};
    mwc.cbSize = sizeof(mwc);
    mwc.lpfnWndProc = MessageWndProc;
    mwc.hInstance = hInst;
    mwc.lpszClassName = L"FireplaceWallpaperMsgClass";
    RegisterClassExW(&mwc);

    g_app.msgHwnd = CreateWindowExW(0, mwc.lpszClassName, L"Fireplace Live Wallpaper",
        0, 0, 0, 0, 0, nullptr, nullptr, hInst, nullptr);
    if (!g_app.msgHwnd)
    {
        if (hMutex) CloseHandle(hMutex);
        return 1;
    }

    AddTrayIcon(g_app.msgHwnd);
    CreateWallpaperWindows();
    g_app.snowGlobes.SetBoxNames(g_app.settings.boxNameFolders, g_app.settings.boxNameApps, g_app.settings.boxNameFiles);
    if (!g_app.monitors.empty())
        g_app.snowGlobes.Initialize(hInst, g_app.monitors[0].rect, &g_app.renderer);
    SyncAudioState();

    LARGE_INTEGER freq{}, last{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&last);

    MSG msg{};
    while (!g_app.shouldExit)
    {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT) { g_app.shouldExit = true; break; }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (g_app.shouldExit) break;

        if (g_app.paused || !g_app.renderer.IsDeviceOk() || IsDesktopCoveredByMaximizedWindow())
        {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 120, QS_ALLINPUT);
            QueryPerformanceCounter(&last);
            continue;
        }

        LARGE_INTEGER frameStart{};
        QueryPerformanceCounter(&frameStart);
        float dt = static_cast<float>(frameStart.QuadPart - last.QuadPart) / static_cast<float>(freq.QuadPart);
        last = frameStart;
        dt = std::max(0.001f, std::min(dt, 0.1f));

        float burst = 0.0f;
        if (g_app.audioActive)
            g_app.audio.ConsumeCrackleBurst(burst);

        float liveI = 1.0f;
        g_app.renderer.RenderFrame(dt, burst, liveI);
        if (g_app.audioActive)
            g_app.audio.SetFireIntensity(liveI);
        g_app.snowGlobes.Tick(dt);

        // Pace live wallpaper to user's chosen FPS limit while waking immediately on mouse/tray messages
        int targetFps = GetTargetFps(g_app.settings.fpsLimit);
        if (targetFps > 0)
        {
            double targetFrameSec = 1.0 / static_cast<double>(targetFps);
            LARGE_INTEGER frameEnd{};
            QueryPerformanceCounter(&frameEnd);
            double elapsed = static_cast<double>(frameEnd.QuadPart - frameStart.QuadPart) / static_cast<double>(freq.QuadPart);
            if (elapsed < targetFrameSec)
            {
                DWORD waitMs = static_cast<DWORD>((targetFrameSec - elapsed) * 1000.0);
                if (waitMs > 0)
                    MsgWaitForMultipleObjects(0, nullptr, FALSE, waitMs, QS_ALLINPUT);
            }
        }
    }

    if (g_app.audioActive)
    {
        g_app.audio.BeginFadeOut();
        Sleep(155);
        g_app.audio.Stop();
        g_app.audioActive = false;
    }
    g_app.snowGlobes.Shutdown();
    RemoveTrayIcon();
    DestroyWallpaperWindows();
    // Ask Windows to repaint the static desktop wallpaper cleanly on exit
    SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, nullptr, SPIF_SENDCHANGE);
    if (g_app.msgHwnd) DestroyWindow(g_app.msgHwnd);
    if (hMutex) CloseHandle(hMutex);
    return 0;
}
