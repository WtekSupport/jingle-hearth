#include <windows.h>
#include <cwctype>
#include <cstdlib>
#include <vector>
#include <string>
#include <algorithm>
#include "settings.h"
#include "audio.h"
#include "renderer.h"

namespace
{
    enum class RunMode
    {
        Config,
        Preview,
        Fullscreen
    };

    struct MonitorInfoEx
    {
        RECT rect;
        bool isPrimary;
    };

    std::vector<MonitorInfoEx> g_monitors;
    bool g_shouldExit = false;
    DWORD g_startTick = 0;
    POINT g_initialMouse{};
    bool g_mouseInit = false;

    BOOL CALLBACK MonitorEnumProc(HMONITOR hMon, HDC, LPRECT, LPARAM)
    {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hMon, &mi))
        {
            MonitorInfoEx info;
            info.rect = mi.rcMonitor;
            info.isPrimary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
            g_monitors.push_back(info);
        }
        return TRUE;
    }

    RunMode ParseCommandLine(LPWSTR cmdLine, HWND& outParent)
    {
        outParent = nullptr;
        if (!cmdLine || !*cmdLine)
            return RunMode::Config;

        std::wstring s(cmdLine);
        // Trim leading whitespace
        size_t pos = s.find_first_not_of(L" \t");
        if (pos == std::wstring::npos) return RunMode::Config;
        s = s.substr(pos);

        if (s[0] == L'/' || s[0] == L'-')
        {
            wchar_t ch = towlower(s[1]);
            if (ch == L's')
                return RunMode::Fullscreen;
            if (ch == L'p')
            {
                std::wstring rest = s.substr(2);
                size_t p = rest.find_first_not_of(L" \t:");
                if (p != std::wstring::npos)
                    outParent = reinterpret_cast<HWND>(static_cast<uintptr_t>(_wcstoui64(rest.c_str() + p, nullptr, 10)));
                return RunMode::Preview;
            }
            if (ch == L'c')
            {
                std::wstring rest = s.substr(2);
                size_t p = rest.find_first_not_of(L" \t:");
                if (p != std::wstring::npos)
                    outParent = reinterpret_cast<HWND>(static_cast<uintptr_t>(_wcstoui64(rest.c_str() + p, nullptr, 10)));
                return RunMode::Config;
            }
        }
        return RunMode::Config;
    }

    LRESULT CALLBACK ScreensaverWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        switch (msg)
        {
        case WM_CREATE:
            g_startTick = GetTickCount();
            GetCursorPos(&g_initialMouse);
            g_mouseInit = true;
            return 0;

        case WM_SETCURSOR:
            SetCursor(nullptr);
            return TRUE;

        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_MOUSEWHEEL:
        case WM_TOUCH:
            g_shouldExit = true;
            PostQuitMessage(0);
            return 0;

        case WM_MOUSEMOVE:
            if (GetTickCount() - g_startTick > 500)
            {
                POINT pt{};
                GetCursorPos(&pt);
                if (!g_mouseInit)
                {
                    g_initialMouse = pt;
                    g_mouseInit = true;
                }
                else
                {
                    int dx = std::abs(pt.x - g_initialMouse.x);
                    int dy = std::abs(pt.y - g_initialMouse.y);
                    if (dx > 10 || dy > 10)
                    {
                        g_shouldExit = true;
                        PostQuitMessage(0);
                    }
                }
            }
            return 0;

        case WM_CLOSE:
        case WM_DESTROY:
            g_shouldExit = true;
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    LRESULT CALLBACK PreviewWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        if (msg == WM_DESTROY)
        {
            g_shouldExit = true;
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR cmdLine, int)
{
    // Per-Monitor DPI Awareness v2
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    HWND parentHwnd = nullptr;
    RunMode mode = ParseCommandLine(cmdLine, parentHwnd);

    Settings settings;
    LoadSettings(settings);

    if (mode == RunMode::Config)
    {
        ShowSettingsDialog(hInst, parentHwnd, settings);
        return 0;
    }

    if (mode == RunMode::Preview)
    {
        if (!parentHwnd || !IsWindow(parentHwnd)) return 0;
        RECT rc{};
        GetClientRect(parentHwnd, &rc);
        UINT w = std::max(16L, rc.right - rc.left);
        UINT h = std::max(16L, rc.bottom - rc.top);

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = PreviewWndProc;
        wc.hInstance = hInst;
        wc.lpszClassName = L"FireplacePreviewClass";
        RegisterClassExW(&wc);

        HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Fireplace",
            WS_CHILD | WS_VISIBLE, 0, 0, w, h, parentHwnd, nullptr, hInst, nullptr);
        if (!hwnd) return 0;

        FireplaceRenderer renderer;
        renderer.Initialize(hwnd, w, h, settings, true);

        LARGE_INTEGER freq{}, last{};
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&last);

        MSG msg{};
        while (!g_shouldExit)
        {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
            {
                if (msg.message == WM_QUIT) { g_shouldExit = true; break; }
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (g_shouldExit || !IsWindow(parentHwnd)) break;

            LARGE_INTEGER now{};
            QueryPerformanceCounter(&now);
            float dt = static_cast<float>(now.QuadPart - last.QuadPart) / static_cast<float>(freq.QuadPart);
            last = now;
            dt = std::max(0.001f, std::min(dt, 0.1f));

            float liveI = 1.0f;
            renderer.RenderFrame(dt, 0.0f, liveI);
            Sleep(16);
        }
        renderer.Shutdown();
        DestroyWindow(hwnd);
        return 0;
    }

    // Fullscreen mode (/s)
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = ScreensaverWndProc;
    wc.hInstance = hInst;
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = L"FireplaceScreensaverClass";
    RegisterClassExW(&wc);

    g_monitors.clear();
    EnumDisplayMonitors(nullptr, nullptr, MonitorEnumProc, 0);
    if (g_monitors.empty())
    {
        RECT r{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
        g_monitors.push_back({ r, true });
    }

    // Ensure primary monitor is first
    std::stable_partition(g_monitors.begin(), g_monitors.end(), [](const MonitorInfoEx& m) { return m.isPrimary; });

    std::vector<HWND> windows;
    for (size_t i = 0; i < g_monitors.size(); ++i)
    {
        const RECT& r = g_monitors[i].rect;
        HWND hw = CreateWindowExW(
            WS_EX_TOPMOST, wc.lpszClassName, L"Fireplace",
            WS_POPUP | WS_VISIBLE,
            r.left, r.top, r.right - r.left, r.bottom - r.top,
            nullptr, nullptr, hInst, nullptr);
        if (hw) windows.push_back(hw);
    }
    if (windows.empty()) return 0;

    ShowCursor(FALSE);
    SetForegroundWindow(windows[0]);

    const RECT& pr = g_monitors[0].rect;
    FireplaceRenderer renderer;
    renderer.Initialize(windows[0], pr.right - pr.left, pr.bottom - pr.top, settings, false);
    for (size_t i = 1; i < windows.size(); ++i)
    {
        const RECT& mr = g_monitors[i].rect;
        renderer.AddSecondaryWindow(windows[i], mr.right - mr.left, mr.bottom - mr.top);
    }

    AudioEngine audio;
    audio.Start(settings);

    LARGE_INTEGER freq{}, last{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&last);

    MSG msg{};
    while (!g_shouldExit)
    {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT) { g_shouldExit = true; break; }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (g_shouldExit) break;

        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        float dt = static_cast<float>(now.QuadPart - last.QuadPart) / static_cast<float>(freq.QuadPart);
        last = now;
        dt = std::max(0.001f, std::min(dt, 0.1f));

        float burst = 0.0f;
        audio.ConsumeCrackleBurst(burst);

        float liveI = 1.0f;
        if (renderer.IsDeviceOk())
        {
            renderer.RenderFrame(dt, burst, liveI);
            audio.SetFireIntensity(liveI);
        }
        else
        {
            // Fallback: keep black window responsive until user exits
            Sleep(30);
        }
    }

    // Smooth 150 ms fade-out on exit (total shutdown <= 300 ms)
    audio.BeginFadeOut();
    Sleep(155);
    audio.Stop();
    renderer.Shutdown();

    for (HWND hw : windows)
        DestroyWindow(hw);
    ShowCursor(TRUE);
    return 0;
}
