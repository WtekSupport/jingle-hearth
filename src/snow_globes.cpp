#include "snow_globes.h"
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <objbase.h>
#include <gdiplus.h>
#include <cmath>
#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <cstdio>

#pragma comment(lib, "gdiplus.lib")

namespace
{
    SnowGlobeIcons* g_instance = nullptr;

    // Exact physical 3D shelf surface bounds (matching shaders/scene.hlsl)
    constexpr float kMantelY     = 1.442f;
    constexpr float kMantelXMin  = -1.48f;
    constexpr float kMantelXMax  =  1.48f;
    constexpr float kMantelZMin  =  0.27f;
    constexpr float kMantelZMax  =  0.50f;

    // Wide stone hearth tabletop
    constexpr float kHearthY     = 0.022f;
    constexpr float kHearthXMin  = -1.96f;
    constexpr float kHearthXMax  =  1.96f;
    constexpr float kHearthZMin  =  0.58f;
    constexpr float kHearthZMax  =  1.20f;

    // Two side wall shelves (left above antique clock, right beside Christmas tree)
    constexpr float kSideShelfY  = 0.822f;
    constexpr float kSideZMin    = 0.22f;
    constexpr float kSideZMax    = 0.46f;
    constexpr float kLeftXMin    = -1.96f;
    constexpr float kLeftXMax    = -1.04f;
    constexpr float kRightXMin   =  1.04f;
    constexpr float kRightXMax   =  1.72f;

    // Christmas tree hanging ornament canopy on the right (z = 0.68 cleanly in front of pine boughs)
    constexpr float kTreeXMin    = 1.18f;
    constexpr float kTreeXMax    = 1.84f;
    constexpr float kTreeYMin    = 0.18f;
    constexpr float kTreeYMax    = 1.88f;
    constexpr float kTreeZ       = 0.68f;

    constexpr float kGravity     = -7.2f;

    float ClampF(float v, float lo, float hi)
    {
        return (v < lo) ? lo : (v > hi ? hi : v);
    }

    bool IsInTreeZone(float x, float y)
    {
        if (x < 1.16f || x > 2.40f || y < 0.14f || y > 2.08f)
            return false;
        if (x < 1.36f && y >= 0.78f && y <= 0.98f)
            return false;
        return true;
    }

    void VecNorm(float v[3])
    {
        float l = std::sqrt(v[0]*v[0] + v[1]*v[1] + v[2]*v[2]);
        if (l > 1e-6f) { v[0]/=l; v[1]/=l; v[2]/=l; }
    }

    void VecCross(const float a[3], const float b[3], float o[3])
    {
        o[0] = a[1]*b[2] - a[2]*b[1];
        o[1] = a[2]*b[0] - a[0]*b[2];
        o[2] = a[0]*b[1] - a[1]*b[0];
    }

    float VecDot(const float a[3], const float b[3])
    {
        return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
    }

    void SetIconsHiddenFlag(bool hidden)
    {
        HKEY hKey = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Fireplace", 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS)
        {
            DWORD v = hidden ? 1u : 0u;
            RegSetValueExW(hKey, L"IconsHiddenByApp", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&v), sizeof(v));
            RegCloseKey(hKey);
        }
    }

    bool GetIconsHiddenFlag()
    {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Fireplace", 0, KEY_READ, &hKey) != ERROR_SUCCESS)
            return false;
        DWORD v = 0, sz = sizeof(v), type = 0;
        bool res = (RegQueryValueExW(hKey, L"IconsHiddenByApp", nullptr, &type, reinterpret_cast<BYTE*>(&v), &sz) == ERROR_SUCCESS &&
                    type == REG_DWORD && v != 0);
        RegCloseKey(hKey);
        return res;
    }

    std::wstring GetLayoutFilePath()
    {
        wchar_t appData[MAX_PATH]{};
        if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, appData)))
        {
            std::wstring dir = std::wstring(appData) + L"\\FireplaceWallpaper";
            CreateDirectoryW(dir.c_str(), nullptr);
            return dir + L"\\globes_layout_v2.txt";
        }
        return L"";
    }

    void RasterizeIconRGBA(HICON hIcon, UINT size, uint8_t* dstRGBA)
    {
        std::memset(dstRGBA, 0, static_cast<size_t>(size) * size * 4);
        if (!hIcon) return;

        Gdiplus::Bitmap target(static_cast<INT>(size), static_cast<INT>(size), PixelFormat32bppARGB);
        {
            Gdiplus::Graphics g(&target);
            g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
            g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            g.Clear(Gdiplus::Color(0, 0, 0, 0));

            Gdiplus::Bitmap* src = Gdiplus::Bitmap::FromHICON(hIcon);
            if (src)
            {
                g.DrawImage(src, 0, 0, static_cast<INT>(size), static_cast<INT>(size));
                delete src;
            }
        }

        Gdiplus::Rect rc(0, 0, static_cast<INT>(size), static_cast<INT>(size));
        Gdiplus::BitmapData bd{};
        if (target.LockBits(&rc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) == Gdiplus::Ok)
        {
            const uint8_t* srcBytes = static_cast<const uint8_t*>(bd.Scan0);
            for (UINT y = 0; y < size; ++y)
            {
                const uint8_t* row = srcBytes + y * bd.Stride;
                uint8_t* out = dstRGBA + y * size * 4;
                for (UINT x = 0; x < size; ++x)
                {
                    out[x * 4 + 0] = row[x * 4 + 2];
                    out[x * 4 + 1] = row[x * 4 + 1];
                    out[x * 4 + 2] = row[x * 4 + 0];
                    out[x * 4 + 3] = row[x * 4 + 3];
                }
            }
            target.UnlockBits(&bd);
        }
    }

    int ClassifyItemCategory(IShellFolder* desktop, LPITEMIDLIST pidl, const std::wstring& name)
    {
        SFGAOF attrs = SFGAO_FOLDER | SFGAO_LINK | SFGAO_FILESYSTEM;
        LPCITEMIDLIST cpidl = pidl;
        if (SUCCEEDED(desktop->GetAttributesOf(1, &cpidl, &attrs)))
        {
            if ((attrs & SFGAO_FOLDER) || !(attrs & SFGAO_FILESYSTEM))
                return 0; // Folders & System
            if (attrs & SFGAO_LINK)
                return 1; // Apps & Shortcuts
        }
        // Check extension for documents/media vs apps
        size_t dot = name.rfind(L'.');
        if (dot != std::wstring::npos)
        {
            std::wstring ext = name.substr(dot);
            for (auto& c : ext) c = towlower(c);
            if (ext == L".exe" || ext == L".bat" || ext == L".cmd" || ext == L".lnk" || ext == L".url")
                return 1;
            return 2; // Documents & Files
        }
        return 1;
    }
}

SnowGlobeIcons::SnowGlobeIcons() = default;

SnowGlobeIcons::~SnowGlobeIcons()
{
    Shutdown();
}

bool SnowGlobeIcons::Initialize(HINSTANCE hInst, const RECT& primaryMonitorRect, FireplaceRenderer* renderer)
{
    m_hInst = hInst;
    m_renderer = renderer;
    m_monitorRect = primaryMonitorRect;
    m_width = std::max(64L, primaryMonitorRect.right - primaryMonitorRect.left);
    m_height = std::max(64L, primaryMonitorRect.bottom - primaryMonitorRect.top);
    g_instance = this;

    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    m_comInit = SUCCEEDED(hr);

    Gdiplus::GdiplusStartupInput gsi;
    if (Gdiplus::GdiplusStartup(&m_gdipToken, &gsi, nullptr) != Gdiplus::Ok)
        m_gdipToken = 0;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = OverlayWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"FireplaceSnowGlobeOverlayClass";
    wc.style = CS_DBLCLKS;
    RegisterClassExW(&wc);

    m_hwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        wc.lpszClassName,
        L"Fireplace Snow Globe Icons",
        WS_POPUP,
        primaryMonitorRect.left,
        primaryMonitorRect.top,
        m_width,
        m_height,
        nullptr, nullptr, hInst, nullptr);

    if (!m_hwnd)
        return false;

    if (m_enabled)
    {
        HideOriginalIcons();
        EnumerateDesktopItems();
        InitSceneProps();
        if (m_groupedInBoxes)
            BuildGiftBoxes();
        else
            ApplyDefaultShelfLayout();
        LoadSavedLayout();
        UpdateProjections();
        BuildGPUData();
        SyncToRenderer();
        ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
        KeepAboveDesktop();
        RenderHitAndTooltipOverlay();
    }
    return true;
}

void SnowGlobeIcons::Shutdown()
{
    if (m_needSaveAfterSettle)
        SaveLayout();

    if (m_renderer)
        m_renderer->ClearSnowGlobes();

    RestoreOriginalIcons();
    ClearItems();

    if (m_hwnd)
    {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }

    if (m_gdipToken)
    {
        Gdiplus::GdiplusShutdown(m_gdipToken);
        m_gdipToken = 0;
    }

    if (m_comInit)
    {
        CoUninitialize();
        m_comInit = false;
    }
    g_instance = nullptr;
}

HWND SnowGlobeIcons::FindDesktopListView()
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

HWND SnowGlobeIcons::FindDesktopTopWindow() const
{
    HWND lv = m_desktopListView;
    if (!lv || !IsWindow(lv))
    {
        HWND progman = FindWindowW(L"Progman", nullptr);
        if (progman && FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr))
            return progman;

        HWND found = nullptr;
        EnumWindows([](HWND top, LPARAM lp) -> BOOL {
            if (FindWindowExW(top, nullptr, L"SHELLDLL_DefView", nullptr))
            {
                *reinterpret_cast<HWND*>(lp) = top;
                return FALSE;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&found));
        return found ? found : progman;
    }

    return GetAncestor(lv, GA_ROOT);
}

void SnowGlobeIcons::StartIconWatchdog(HWND listView)
{
    StopIconWatchdog();
    if (!listView) return;

    DWORD pid = GetCurrentProcessId();
    wchar_t eventName[128]{};
    swprintf_s(eventName, L"Local\\FireplaceIconWatchdog_%lu_%llu",
        static_cast<unsigned long>(pid), static_cast<unsigned long long>(GetTickCount64()));

    m_watchdogStopEvent = CreateEventW(nullptr, TRUE, FALSE, eventName);
    if (!m_watchdogStopEvent) return;

    wchar_t exePath[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) == 0)
        return;

    wchar_t cmdLine[MAX_PATH + 256]{};
    swprintf_s(cmdLine, L"\"%ls\" --watch-icons %lu %llx %ls",
        exePath,
        static_cast<unsigned long>(pid),
        static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(listView)),
        eventName);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exePath, cmdLine, nullptr, nullptr, FALSE,
        CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, nullptr, &si, &pi))
    {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

void SnowGlobeIcons::StopIconWatchdog()
{
    if (m_watchdogStopEvent)
    {
        SetEvent(m_watchdogStopEvent);
        CloseHandle(m_watchdogStopEvent);
        m_watchdogStopEvent = nullptr;
    }
}

void SnowGlobeIcons::HideOriginalIcons()
{
    m_desktopListView = FindDesktopListView();
    m_desktopTopHwnd = FindDesktopTopWindow();
    if (m_desktopListView && !m_hidOriginal)
    {
        bool prevHiddenByUs = GetIconsHiddenFlag();
        m_wasListViewVisible = prevHiddenByUs || (IsWindowVisible(m_desktopListView) != FALSE);
        if (m_wasListViewVisible)
        {
            SetIconsHiddenFlag(true);
            StartIconWatchdog(m_desktopListView);
            ShowWindow(m_desktopListView, SW_HIDE);
        }
        m_hidOriginal = true;
    }
}

void SnowGlobeIcons::RestoreOriginalIcons()
{
    StopIconWatchdog();
    if (m_hidOriginal || GetIconsHiddenFlag())
    {
        if (!m_desktopListView || !IsWindow(m_desktopListView))
            m_desktopListView = FindDesktopListView();
        if (m_desktopListView && (m_wasListViewVisible || GetIconsHiddenFlag()))
        {
            ShowWindow(m_desktopListView, SW_SHOW);
            InvalidateRect(m_desktopListView, nullptr, TRUE);
        }
        SetIconsHiddenFlag(false);
        m_hidOriginal = false;
    }
}

void SnowGlobeIcons::SetEnabled(bool enabled)
{
    if (m_enabled == enabled) return;
    m_enabled = enabled;
    if (m_enabled)
    {
        HideOriginalIcons();
        EnumerateDesktopItems();
        InitSceneProps();
        if (m_groupedInBoxes)
            BuildGiftBoxes();
        else
            ApplyDefaultShelfLayout();
        LoadSavedLayout();
        UpdateProjections();
        BuildGPUData();
        SyncToRenderer();
        if (m_hwnd)
        {
            ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
            KeepAboveDesktop();
        }
        m_overlayDirty = true;
        RenderHitAndTooltipOverlay();
    }
    else
    {
        m_openBoxIndex = -1;
        if (m_renderer)
            m_renderer->ClearSnowGlobes();
        if (m_hwnd)
            ShowWindow(m_hwnd, SW_HIDE);
        RestoreOriginalIcons();
    }
}

void SnowGlobeIcons::SetGroupedInBoxes(bool grouped)
{
    if (m_groupedInBoxes == grouped) return;
    m_groupedInBoxes = grouped;
    m_openBoxIndex = -1;
    m_hoverBox = -1;
    m_hoverGlobe = -1;
    m_hoverPanelItem = -1;
    if (!m_enabled) return;

    if (m_groupedInBoxes)
        BuildGiftBoxes();
    else
    {
        m_boxes.clear();
        for (auto& it : m_items) it.boxIndex = -1;
        ApplyDefaultShelfLayout();
    }
    UpdateProjections();
    RefreshGPUOrderAndUpload();
    m_overlayDirty = true;
    RenderHitAndTooltipOverlay();
}

void SnowGlobeIcons::ClearItems()
{
    for (auto& it : m_items)
    {
        if (it.pidl) { CoTaskMemFree(it.pidl); it.pidl = nullptr; }
        if (it.icon) { DestroyIcon(it.icon); it.icon = nullptr; }
    }
    m_items.clear();
    m_boxes.clear();
    m_gpuItems.clear();
    m_iconAtlasRGBA.clear();
    m_iconCount = 0;
    m_hoverGlobe = -1;
    m_selectedGlobe = -1;
    m_hoverBox = -1;
    m_hoverProp = -1;
    m_openBoxIndex = -1;
    m_hoverPanelItem = -1;
    m_selectedPanelItem = -1;
    m_dragKind = DragKind::None;
    m_dragIndex = -1;
    m_isDragging = false;
}

void SnowGlobeIcons::EnumerateDesktopItems()
{
    ClearItems();

    IShellFolder* desktop = nullptr;
    if (FAILED(SHGetDesktopFolder(&desktop)) || !desktop)
        return;

    IEnumIDList* enumList = nullptr;
    HRESULT hr = desktop->EnumObjects(nullptr, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &enumList);
    if (SUCCEEDED(hr) && enumList)
    {
        LPITEMIDLIST pidl = nullptr;
        ULONG fetched = 0;
        while (enumList->Next(1, &pidl, &fetched) == S_OK && fetched == 1)
        {
            if (m_items.size() >= 200)
            {
                CoTaskMemFree(pidl);
                break;
            }

            STRRET str{};
            std::wstring name;
            if (SUCCEEDED(desktop->GetDisplayNameOf(pidl, SHGDN_NORMAL, &str)))
            {
                wchar_t* psz = nullptr;
                if (SUCCEEDED(StrRetToStrW(&str, pidl, &psz)) && psz)
                {
                    name = psz;
                    CoTaskMemFree(psz);
                }
            }

            if (name.empty() || _wcsicmp(name.c_str(), L"desktop.ini") == 0)
            {
                CoTaskMemFree(pidl);
                continue;
            }

            SHFILEINFOW sfi{};
            DWORD_PTR res = SHGetFileInfoW(
                reinterpret_cast<LPCWSTR>(pidl),
                0,
                &sfi,
                sizeof(sfi),
                SHGFI_PIDL | SHGFI_ICON | SHGFI_LARGEICON);

            GlobeItem item;
            item.name = name;
            item.pidl = pidl;
            item.icon = (res != 0 && sfi.hIcon) ? sfi.hIcon : nullptr;
            // Temporarily store category in shelfRow until layout assigns it
            item.shelfRow = ClassifyItemCategory(desktop, pidl, name);

            unsigned int h = 2166136261u;
            for (wchar_t ch : name) { h ^= static_cast<unsigned int>(ch); h *= 16777619u; }
            item.seed = h;

            m_items.push_back(std::move(item));
        }
        enumList->Release();
    }

    desktop->Release();
}

void SnowGlobeIcons::GetCameraBasis(float camPos[3], float camRight[3], float camUp[3], float camFwd[3], float& aspect) const
{
    aspect = static_cast<float>(m_width) / static_cast<float>(std::max(1, m_height));
    float dist = 3.25f;
    if (aspect < 1.3f)
        dist = 3.25f * (1.45f / std::max(aspect, 0.5f));
    else if (aspect > 2.2f)
        dist = 3.05f;

    camPos[0] = 0.0f;
    camPos[1] = 0.92f;
    camPos[2] = dist;

    float target[3] = { 0.0f, 0.68f, 0.0f };
    camFwd[0] = target[0] - camPos[0];
    camFwd[1] = target[1] - camPos[1];
    camFwd[2] = target[2] - camPos[2];
    VecNorm(camFwd);

    float worldUp[3] = { 0.0f, 1.0f, 0.0f };
    VecCross(camFwd, worldUp, camRight);
    VecNorm(camRight);
    VecCross(camRight, camFwd, camUp);
    VecNorm(camUp);
}

bool SnowGlobeIcons::ProjectWorldToScreen(float wx, float wy, float wz, float& outX, float& outY, float* outZ) const
{
    float camPos[3], camRight[3], camUp[3], camFwd[3], aspect = 1.777f;
    GetCameraBasis(camPos, camRight, camUp, camFwd, aspect);

    float rel[3] = { wx - camPos[0], wy - camPos[1], wz - camPos[2] };
    float z = VecDot(rel, camFwd);
    if (outZ) *outZ = z;
    if (z <= 0.1f) return false;

    constexpr float fovScale = 0.42f;
    float ndcX = VecDot(rel, camRight) / (z * fovScale * aspect);
    float ndcY = VecDot(rel, camUp) / (z * fovScale);

    outX = (ndcX * 0.5f + 0.5f) * static_cast<float>(m_width);
    outY = (0.5f - ndcY * 0.5f) * static_cast<float>(m_height);
    return true;
}

void SnowGlobeIcons::ScreenToWorldRay(int sx, int sy, float ro[3], float rd[3]) const
{
    float camRight[3], camUp[3], camFwd[3], aspect = 1.777f;
    GetCameraBasis(ro, camRight, camUp, camFwd, aspect);

    float u = static_cast<float>(sx) / static_cast<float>(std::max(1, m_width));
    float v = static_cast<float>(sy) / static_cast<float>(std::max(1, m_height));
    float ndcX = u * 2.0f - 1.0f;
    float ndcY = 1.0f - v * 2.0f;

    constexpr float fovScale = 0.42f;
    rd[0] = camFwd[0] + ndcX * aspect * fovScale * camRight[0] + ndcY * fovScale * camUp[0];
    rd[1] = camFwd[1] + ndcX * aspect * fovScale * camRight[1] + ndcY * fovScale * camUp[1];
    rd[2] = camFwd[2] + ndcX * aspect * fovScale * camRight[2] + ndcY * fovScale * camUp[2];
    VecNorm(rd);
}

// Strict frustum clamp: guarantees NO globe, ornament, or gift box can EVER be pushed off-screen!
void SnowGlobeIcons::ClampToVisibleScreen(float& wx, float& wy, float wz, float marginWorld) const
{
    float camPos[3], camRight[3], camUp[3], camFwd[3], aspect = 1.777f;
    GetCameraBasis(camPos, camRight, camUp, camFwd, aspect);

    float rel[3] = { wx - camPos[0], wy - camPos[1], wz - camPos[2] };
    float zCam = std::max(0.5f, VecDot(rel, camFwd));
    constexpr float fovScale = 0.42f;

    // Visible half-width & half-height at this depth
    float maxHalfX = zCam * fovScale * aspect - marginWorld;
    float maxHalfY = zCam * fovScale - marginWorld;
    if (maxHalfX < 0.2f) maxHalfX = 0.2f;
    if (maxHalfY < 0.2f) maxHalfY = 0.2f;

    // Project onto camera plane and clamp X & Y cleanly within [0.02..0.98] of screen
    float centerYAtZ = camPos[1] + (camFwd[1] / std::min(-0.1f, camFwd[2])) * (wz - camPos[2]);
    wx = ClampF(wx, -maxHalfX, maxHalfX);
    wy = ClampF(wy, centerYAtZ - maxHalfY, centerYAtZ + maxHalfY);
}

void SnowGlobeIcons::InitSceneProps()
{
    m_props.clear();
    ScenePropPositions def{};

    auto addProp = [&](int id, const wchar_t* name, const float pos[3], float ctrY, float hitR, float wr, int row) {
        SceneProp p;
        p.id = id;
        p.name = name;
        p.wx = pos[0]; p.wy = pos[1]; p.wz = pos[2];
        p.centerOffsetY = ctrY;
        p.hitWorldRadius = hitR;
        p.worldRadius = wr;
        p.shelfRow = row;
        p.resting = true;
        m_props.push_back(std::move(p));
    };

    addProp(0, L"Star",   def.star,  0.162f, 0.16f, 0.09f, 0);
    addProp(1, L"Bunny",  def.bunny, 0.165f, 0.15f, 0.09f, 0);
    addProp(2, L"Clock",  def.clock, 0.240f, 0.22f, 0.14f, 1);

    static const float kCandleH[6] = { 0.145f, 0.095f, 0.115f, 0.155f, 0.105f, 0.080f };
    for (int i = 0; i < 6; ++i)
    {
        int row = (i < 4) ? 0 : 1;
        addProp(3 + i, L"Candle", def.candles[i], kCandleH[i], 0.095f, 0.045f, row);
    }
}

void SnowGlobeIcons::SyncPropsToRenderer()
{
    if (!m_renderer || m_props.size() < 9) return;
    ScenePropPositions pos{};
    pos.star[0]  = m_props[0].wx; pos.star[1]  = m_props[0].wy; pos.star[2]  = m_props[0].wz;
    pos.bunny[0] = m_props[1].wx; pos.bunny[1] = m_props[1].wy; pos.bunny[2] = m_props[1].wz;
    pos.clock[0] = m_props[2].wx; pos.clock[1] = m_props[2].wy; pos.clock[2] = m_props[2].wz;
    for (int i = 0; i < 6; ++i)
    {
        pos.candles[i][0] = m_props[3 + i].wx;
        pos.candles[i][1] = m_props[3 + i].wy;
        pos.candles[i][2] = m_props[3 + i].wz;
    }
    m_renderer->SetScenePropPositions(pos);
}

void SnowGlobeIcons::SetBoxNames(const wchar_t* folders, const wchar_t* apps, const wchar_t* files)
{
    m_boxCategoryNames[0] = (folders && folders[0]) ? folders : L"Folders & System";
    m_boxCategoryNames[1] = (apps && apps[0])       ? apps    : L"Apps";
    m_boxCategoryNames[2] = (files && files[0])     ? files   : L"Files & Media";

    for (auto& box : m_boxes)
    {
        int c = std::max(0, std::min(2, box.category));
        if (box.catTotal <= 1)
            box.name = m_boxCategoryNames[c];
        else
            box.name = m_boxCategoryNames[c] + L" " + std::to_wstring(box.catSubIndex + 1);
    }

    if (m_enabled && m_hwnd)
    {
        m_overlayDirty = true;
        RenderHitAndTooltipOverlay();
    }
}

void SnowGlobeIcons::BuildGiftBoxes()
{
    m_boxes.clear();
    m_openBoxIndex = -1;
    if (m_items.empty()) return;

    // Bucket desktop items by category (0=Folders & System, 1=Apps, 2=Files & Media)
    std::vector<int> cats[3];
    for (int i = 0; i < static_cast<int>(m_items.size()); ++i)
    {
        int c = std::max(0, std::min(2, m_items[i].shelfRow));
        cats[c].push_back(i);
    }

    const int kColors[3]         = { 1, 0, 2 }; // Emerald, Crimson, Royal Blue
    constexpr size_t kMaxPerBox  = 12;

    for (int c = 0; c < 3; ++c)
    {
        if (cats[c].empty()) continue;
        size_t total = cats[c].size();
        size_t numBoxes = (total + kMaxPerBox - 1) / kMaxPerBox;
        size_t perBox = (total + numBoxes - 1) / numBoxes;

        for (size_t b = 0; b < numBoxes; ++b)
        {
            GiftBox box;
            box.category = c;
            box.catSubIndex = static_cast<int>(b);
            box.catTotal = static_cast<int>(numBoxes);
            if (numBoxes == 1)
                box.name = m_boxCategoryNames[c];
            else
                box.name = m_boxCategoryNames[c] + L" " + std::to_wstring(b + 1);
            box.colorVariant = (kColors[c] + static_cast<int>(b)) % 4;
            box.worldRadius = 0.082f;
            int boxIdx = static_cast<int>(m_boxes.size());
            m_boxes.push_back(box);

            size_t start = b * perBox;
            size_t end = std::min(total, start + perBox);
            for (size_t k = start; k < end; ++k)
            {
                auto& it = m_items[cats[c][k]];
                it.boxIndex = boxIdx;
                it.worldRadius = 0.056f;
                it.resting = true;
            }
        }
    }

    // Arrange the closed 3D Gift Boxes neatly across the mantelpiece, side shelves, and wide hearth tabletop!
    size_t nb = m_boxes.size();
    for (size_t i = 0; i < nb; ++i)
    {
        auto& box = m_boxes[i];
        box.vx = box.vy = box.vz = 0.0f;
        box.resting = true;
        box.openAmt = 0.0f;

        if (nb <= 6)
        {
            // Cozy single row along the wide hearth tabletop!
            float t = (nb <= 1) ? 0.5f : static_cast<float>(i) / static_cast<float>(nb - 1);
            box.wx = -1.10f + t * 2.20f;
            box.wy = kHearthY;
            box.wz = 0.86f;
            box.shelfRow = 1;
        }
        else
        {
            // Distribute across Hearth tabletop (front), Mantelpiece (single row), and Left/Right side shelves
            size_t hearthSlots = std::min<size_t>(8, (nb + 1) / 2);
            size_t mantelSlots = std::min<size_t>(6, nb - hearthSlots);
            if (i < hearthSlots)
            {
                float t = (hearthSlots <= 1) ? 0.5f : static_cast<float>(i) / static_cast<float>(hearthSlots - 1);
                box.wx = -1.48f + t * 2.96f;
                box.wy = kHearthY;
                box.wz = 0.88f;
                box.shelfRow = 1;
            }
            else if (i < hearthSlots + mantelSlots)
            {
                size_t mi = i - hearthSlots;
                float t = (mantelSlots <= 1) ? 0.5f : static_cast<float>(mi) / static_cast<float>(mantelSlots - 1);
                box.wx = -1.18f + t * 2.36f;
                box.wy = kMantelY;
                box.wz = 0.40f;
                box.shelfRow = 0;
            }
            else
            {
                size_t si = i - hearthSlots - mantelSlots;
                bool leftSide = (si % 2 == 0);
                box.wx = leftSide ? (-1.52f + (si / 2) * 0.22f) : (1.28f + (si / 2) * 0.20f);
                box.wy = kSideShelfY;
                box.wz = 0.36f;
                box.shelfRow = leftSide ? 2 : 3;
            }
        }
        ClampToVisibleScreen(box.wx, box.wy, box.wz, box.worldRadius * 1.4f);
    }
}

void SnowGlobeIcons::ApplyDefaultShelfLayout()
{
    const size_t n = m_items.size();
    if (n == 0) return;

    size_t topCount   = std::min<size_t>(14, (n <= 14) ? n : std::max<size_t>(6, std::min<size_t>(14, n / 3)));
    size_t rem        = n - topCount;
    size_t leftCount  = (rem >= 6)  ? std::min<size_t>(18, std::max<size_t>(2, rem / 6)) : 0;
    size_t rightCount = (rem >= 10) ? std::min<size_t>(12, std::max<size_t>(2, rem / 8)) : 0;
    rem -= (leftCount + rightCount);

    size_t treeCount  = (rem >= 6)  ? std::min<size_t>(28, std::max<size_t>(4, (rem * 35) / 100)) : 0;
    size_t botCount   = rem - treeCount;

    auto layoutSurface = [&](size_t startIdx, size_t count, float shelfY, float xMin, float xMax, float zBack, float zFront, int shelfRow, size_t maxSingleRow, size_t maxDepthRows)
    {
        if (count == 0) return;
        float spanX = xMax - xMin;
        size_t depthRows = std::max<size_t>(1, std::min<size_t>(maxDepthRows, (count + maxSingleRow - 1) / maxSingleRow));
        size_t perRow = (count + depthRows - 1) / depthRows;
        float slotW = spanX / static_cast<float>(std::max<size_t>(1, perRow));
        float r = ClampF(slotW * 0.42f, 0.030f, 0.064f);

        for (size_t i = 0; i < count; ++i)
        {
            size_t row = i / perRow;
            size_t col = i % perRow;
            size_t colsInRow = (row + 1 == depthRows) ? (count - row * perRow) : perRow;

            float rowFrac = (depthRows <= 1) ? 0.65f : static_cast<float>(row) / static_cast<float>(depthRows - 1);
            float wz = zBack + rowFrac * (zFront - zBack);

            float pad = r * 1.15f;
            float stagger = (depthRows > 1) ? (slotW * 0.24f) : 0.0f;
            float rowMin = xMin + pad + ((row % 2 == 1) ? stagger : 0.0f);
            float rowMax = xMax - pad - ((row % 2 == 0) ? stagger : 0.0f);
            if (rowMax < rowMin) { rowMin = xMin + pad; rowMax = xMax - pad; }

            float t = (colsInRow <= 1) ? 0.5f : static_cast<float>(col) / static_cast<float>(colsInRow - 1);
            float wx = (colsInRow <= 1) ? (0.5f * (rowMin + rowMax)) : (rowMin + t * (rowMax - rowMin));

            auto& item = m_items[startIdx + i];
            item.boxIndex = -1;
            item.wx = wx;
            item.wy = shelfY;
            item.wz = wz;
            item.vx = item.vy = item.vz = 0.0f;
            item.swayAngle = item.swayVel = 0.0f;
            item.resting = true;
            item.worldRadius = r;
            item.shelfRow = shelfRow;
            ClampToVisibleScreen(item.wx, item.wy, item.wz, item.worldRadius * 1.25f);
        }
    };

    auto layoutTreeOrnaments = [&](size_t startIdx, size_t count)
    {
        if (count == 0) return;
        size_t cols = (count <= 8) ? 2 : ((count <= 18) ? 3 : 4);
        size_t rows = (count + cols - 1) / cols;
        float r = (count <= 12) ? 0.056f : ((count <= 20) ? 0.048f : 0.042f);

        for (size_t i = 0; i < count; ++i)
        {
            size_t row = i / cols;
            size_t col = i % cols;
            size_t colsInRow = (row + 1 == rows) ? (count - row * cols) : cols;

            float ty = (rows <= 1) ? 1.15f : (1.74f - static_cast<float>(row) / static_cast<float>(rows - 1) * 1.38f);
            float leftEdge  = 1.34f - (1.74f - ty) * 0.08f;
            float rightEdge = 1.78f;
            float stagger   = (row % 2 == 1) ? 0.05f : 0.0f;
            float tx = (colsInRow <= 1)
                ? (0.5f * (leftEdge + rightEdge))
                : (leftEdge + stagger + static_cast<float>(col) / static_cast<float>(colsInRow - 1) * (rightEdge - leftEdge - stagger));

            auto& item = m_items[startIdx + i];
            item.boxIndex = -1;
            item.wx = ClampF(tx, kTreeXMin + 0.05f, kTreeXMax);
            item.wy = ClampF(ty, kTreeYMin + 0.06f, kTreeYMax - 0.06f);
            item.wz = kTreeZ;
            item.vx = item.vy = item.vz = 0.0f;
            item.swayAngle = item.swayVel = 0.0f;
            item.resting = true;
            item.worldRadius = r;
            item.shelfRow = 4;
            ClampToVisibleScreen(item.wx, item.wy, item.wz, item.worldRadius * 1.35f);
        }
    };

    size_t idx = 0;
    layoutSurface(idx, topCount,   kMantelY,    kMantelXMin, kMantelXMax, 0.34f, 0.46f, 0, 14, 1); idx += topCount;
    layoutSurface(idx, botCount,   kHearthY,    kHearthXMin, kHearthXMax, 0.58f, 1.16f, 1, 22, 4); idx += botCount;
    layoutSurface(idx, leftCount,  kSideShelfY, kLeftXMin,   kLeftXMax,   0.25f, 0.44f, 2, 7,  3); idx += leftCount;
    layoutSurface(idx, rightCount, kSideShelfY, kRightXMin,  kRightXMax,  0.25f, 0.44f, 3, 5,  3); idx += rightCount;
    layoutTreeOrnaments(idx, treeCount);
}

void SnowGlobeIcons::LoadSavedLayout()
{
    std::wstring path = GetLayoutFilePath();
    if (path.empty()) return;

    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rt, ccs=UTF-8") != 0 || !f)
        return;

    struct SavedEntry { std::wstring name; float x, y, z; int row; int boxIdx; };
    std::vector<SavedEntry> savedItems;
    std::vector<SavedEntry> savedBoxes;
    std::vector<SavedEntry> savedProps;

    wchar_t lineBuf[1024]{};
    while (fgetws(lineBuf, 1024, f))
    {
        size_t len = wcslen(lineBuf);
        while (len > 0 && (lineBuf[len - 1] == L'\n' || lineBuf[len - 1] == L'\r'))
            lineBuf[--len] = L'\0';
        if (len < 3) continue;
        wchar_t kind = lineBuf[0];
        wchar_t* tab = wcschr(lineBuf + 2, L'\t');
        if (!tab) continue;

        SavedEntry e{};
        e.name.assign(lineBuf + 2, tab);
        if (swscanf_s(tab + 1, L"%f %f %f %d %d", &e.x, &e.y, &e.z, &e.row, &e.boxIdx) == 5)
        {
            if (kind == L'B') savedBoxes.push_back(std::move(e));
            else if (kind == L'I') savedItems.push_back(std::move(e));
            else if (kind == L'P') savedProps.push_back(std::move(e));
        }
    }
    fclose(f);

    for (const auto& sp : savedProps)
    {
        int pid = sp.boxIdx;
        if (pid >= 0 && pid < static_cast<int>(m_props.size()))
        {
            auto& pr = m_props[pid];
            pr.wx = sp.x; pr.wy = sp.y; pr.wz = sp.z; pr.shelfRow = sp.row;
            // Snap resting props cleanly onto exact shelf surface heights (fixes legacy sunken offsets)
            float extraY = (pr.id >= 3) ? 0.002f : ((pr.id == 2) ? 0.001f : 0.0f);
            if (pr.shelfRow == 0)      pr.wy = 1.444f + extraY;
            else if (pr.shelfRow == 1) pr.wy = 0.025f + extraY;
            else if (pr.shelfRow == 2 || pr.shelfRow == 3) pr.wy = kSideShelfY + extraY;
            pr.vx = pr.vy = pr.vz = 0.0f;
            pr.resting = true;
            ClampToVisibleScreen(pr.wx, pr.wy, pr.wz, pr.worldRadius * 1.2f);
        }
    }

    for (auto& b : m_boxes)
    {
        for (const auto& s : savedBoxes)
        {
            if (s.name == b.name)
            {
                b.wx = s.x; b.wy = s.y; b.wz = s.z; b.shelfRow = s.row;
                ClampToVisibleScreen(b.wx, b.wy, b.wz, b.worldRadius * 1.4f);
                break;
            }
        }
    }

    for (auto& it : m_items)
    {
        for (const auto& s : savedItems)
        {
            if (s.name == it.name)
            {
                if (s.boxIdx >= 0 && s.boxIdx < static_cast<int>(m_boxes.size()) && m_groupedInBoxes)
                {
                    it.boxIndex = s.boxIdx;
                }
                else if (s.boxIdx < 0)
                {
                    it.boxIndex = -1;
                    it.wx = s.x; it.wy = s.y; it.wz = s.z; it.shelfRow = s.row;
                    ClampToVisibleScreen(it.wx, it.wy, it.wz, it.worldRadius * 1.3f);
                }
                it.vx = it.vy = it.vz = 0.0f;
                it.resting = true;
                break;
            }
        }
    }
}

void SnowGlobeIcons::SaveLayout() const
{
    std::wstring path = GetLayoutFilePath();
    if (path.empty()) return;

    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wt, ccs=UTF-8") != 0 || !f)
        return;

    for (const auto& b : m_boxes)
    {
        if (!b.resting) continue;
        fwprintf(f, L"B %ls\t%.4f %.4f %.4f %d 0\n", b.name.c_str(), b.wx, b.wy, b.wz, b.shelfRow);
    }
    for (const auto& it : m_items)
    {
        if (!it.resting) continue;
        fwprintf(f, L"I %ls\t%.4f %.4f %.4f %d %d\n", it.name.c_str(), it.wx, it.wy, it.wz, it.shelfRow, it.boxIndex);
    }
    for (const auto& pr : m_props)
    {
        if (!pr.resting) continue;
        fwprintf(f, L"P %ls\t%.4f %.4f %.4f %d %d\n", pr.name.c_str(), pr.wx, pr.wy, pr.wz, pr.shelfRow, pr.id);
    }
    fclose(f);
}

void SnowGlobeIcons::UpdateProjections()
{
    for (auto& it : m_items)
    {
        if (it.boxIndex >= 0) continue;
        bool isOrn = (it.shelfRow == 4);
        float sphereX = it.wx + (isOrn ? std::sin(it.swayAngle) * it.worldRadius * 0.35f : 0.0f);
        float sphereY = isOrn ? it.wy : (it.wy + it.worldRadius * 1.26f);
        float camZ = 3.0f;
        ProjectWorldToScreen(sphereX, sphereY, it.wz, it.screenCx, it.screenCy, &camZ);
        float baseX = 0.0f;
        ProjectWorldToScreen(it.wx, it.wy, it.wz, baseX, it.screenBaseY);
        it.screenRadius = std::max(14.0f, (it.worldRadius / (std::max(0.2f, camZ) * 0.42f)) * (0.5f * static_cast<float>(m_height)));
    }

    for (auto& b : m_boxes)
    {
        float camZ = 3.0f;
        ProjectWorldToScreen(b.wx, b.wy + b.worldRadius * 0.95f, b.wz, b.screenCx, b.screenCy, &camZ);
        float baseX = 0.0f;
        ProjectWorldToScreen(b.wx, b.wy, b.wz, baseX, b.screenBaseY);
        b.screenRadius = std::max(22.0f, (b.worldRadius * 1.30f / (std::max(0.2f, camZ) * 0.42f)) * (0.5f * static_cast<float>(m_height)));
    }

    for (auto& pr : m_props)
    {
        float camZ = 3.0f;
        ProjectWorldToScreen(pr.wx, pr.wy + pr.centerOffsetY, pr.wz, pr.screenCx, pr.screenCy, &camZ);
        float baseX = 0.0f;
        ProjectWorldToScreen(pr.wx, pr.wy, pr.wz, baseX, pr.screenBaseY);
        pr.screenRadius = std::max(18.0f, (pr.hitWorldRadius / (std::max(0.2f, camZ) * 0.42f)) * (0.5f * static_cast<float>(m_height)));
    }
}

void SnowGlobeIcons::UpdateLayout(const RECT& primaryMonitorRect)
{
    m_monitorRect = primaryMonitorRect;
    m_width = std::max(64L, primaryMonitorRect.right - primaryMonitorRect.left);
    m_height = std::max(64L, primaryMonitorRect.bottom - primaryMonitorRect.top);

    if (m_hwnd)
    {
        SetWindowPos(m_hwnd, nullptr,
            primaryMonitorRect.left, primaryMonitorRect.top,
            m_width, m_height,
            SWP_NOZORDER | SWP_NOACTIVATE);
        KeepAboveDesktop();
    }

    UpdateProjections();
    m_overlayDirty = true;
}

void SnowGlobeIcons::BuildGPUData()
{
    m_iconCount = static_cast<UINT>(m_items.size());
    m_iconAtlasRGBA.resize(static_cast<size_t>(m_iconCount) * m_iconSize * m_iconSize * 4);

    const size_t sliceBytes = static_cast<size_t>(m_iconSize) * m_iconSize * 4;
    for (UINT i = 0; i < m_iconCount; ++i)
    {
        m_items[i].iconIndex = i;
        RasterizeIconRGBA(m_items[i].icon, m_iconSize, m_iconAtlasRGBA.data() + static_cast<size_t>(i) * sliceBytes);
    }

    RefreshGPUOrderAndUpload();
}

void SnowGlobeIcons::RefreshGPUOrderAndUpload()
{
    m_gpuItems.clear();
    m_gpuItems.reserve(m_items.size() + m_boxes.size());

    // 1. Loose 3D Snow Globes & Christmas Tree Ornaments
    for (const auto& it : m_items)
    {
        if (it.boxIndex >= 0) continue; // hidden inside its Gift Box!
        SnowGlobeRenderItem g{};
        g.basePos[0]  = it.wx;
        g.basePos[1]  = it.wy;
        g.basePos[2]  = it.wz;
        g.radius      = it.worldRadius;
        g.iconIndex   = it.iconIndex;
        g.seed        = static_cast<float>(it.seed & 0xFFFFu) / 65535.0f;
        g.hoverAmt    = ClampF(std::max(it.hoverAmt, it.shakeEnergy), 0.0f, 1.5f);
        g.selectAmt   = it.selectAmt;
        g.ornamentAmt = (it.shelfRow == 4) ? 1.0f : 0.0f;
        g.swayAngle   = it.swayAngle;
        m_gpuItems.push_back(g);
    }

    // 2. 3D Wrapped Gift Boxes (mode 2: ornamentAmt = 2.0)
    for (size_t i = 0; i < m_boxes.size(); ++i)
    {
        const auto& b = m_boxes[i];
        SnowGlobeRenderItem g{};
        g.basePos[0]  = b.wx;
        g.basePos[1]  = b.wy;
        g.basePos[2]  = b.wz;
        g.radius      = b.worldRadius;
        g.iconIndex   = 0;
        g.seed        = static_cast<float>(i) * 0.17f;
        g.hoverAmt    = b.hoverAmt;
        g.selectAmt   = (static_cast<int>(i) == m_openBoxIndex) ? 1.0f : 0.0f;
        g.ornamentAmt = 2.0f;
        g.swayAngle   = 0.0f;
        g.pad0        = static_cast<float>(b.colorVariant);
        g.pad1        = b.openAmt;
        m_gpuItems.push_back(g);
    }

    // Sort back-to-front by world Z
    std::stable_sort(m_gpuItems.begin(), m_gpuItems.end(), [](const SnowGlobeRenderItem& a, const SnowGlobeRenderItem& b) {
        return a.basePos[2] < b.basePos[2];
    });

    if (m_renderer && m_enabled && !m_gpuItems.empty())
        m_renderer->UpdateSnowGlobeStates(m_gpuItems);
}

void SnowGlobeIcons::SyncToRenderer()
{
    if (!m_renderer) return;
    SyncPropsToRenderer();
    if (!m_enabled || (m_items.empty() && m_boxes.empty()))
    {
        m_renderer->ClearSnowGlobes();
        return;
    }
    RefreshGPUOrderAndUpload();
    m_renderer->SetSnowGlobes(m_gpuItems, m_iconAtlasRGBA, m_iconSize, m_iconCount);
}

void SnowGlobeIcons::KeepAboveDesktop()
{
    if (!m_hwnd || !m_enabled)
        return;

    if (!m_desktopTopHwnd || !IsWindow(m_desktopTopHwnd))
        m_desktopTopHwnd = FindDesktopTopWindow();

    if (!m_desktopTopHwnd)
        return;

    HWND above = GetWindow(m_desktopTopHwnd, GW_HWNDPREV);
    if (above == m_hwnd)
        return;

    SetWindowPos(m_hwnd, above ? above : HWND_TOP, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOREDRAW);
}

void SnowGlobeIcons::StepPhysics(float dt)
{
    static float sTreeClock = 0.0f;
    float subDt = std::min(dt, 0.033f);
    sTreeClock += subDt;
    bool anyMoved = false;
    bool allResting = true;

    auto clampShelfObj = [&](float& wx, float& wy, float& wz, int shelfRow, float r) {
        if (shelfRow == 0)
        {
            wx = ClampF(wx, kMantelXMin + r, kMantelXMax - r);
            wz = ClampF(wz, kMantelZMin, kMantelZMax);
        }
        else if (shelfRow == 2)
        {
            wx = ClampF(wx, kLeftXMin + r, kLeftXMax - r);
            wz = ClampF(wz, kSideZMin, kSideZMax);
        }
        else if (shelfRow == 3)
        {
            wx = ClampF(wx, kRightXMin + r, kRightXMax - r);
            wz = ClampF(wz, kSideZMin, kSideZMax);
        }
        else if (shelfRow == 4)
        {
            wx = ClampF(wx, kTreeXMin, kTreeXMax);
            wy = ClampF(wy, kTreeYMin, kTreeYMax);
            wz = kTreeZ;
        }
        else
        {
            wx = ClampF(wx, kHearthXMin + r, kHearthXMax - r);
            wz = ClampF(wz, kHearthZMin, kHearthZMax);
        }
        // ALWAYS keep strictly inside the visible screen!
        ClampToVisibleScreen(wx, wy, wz, r * 1.25f);
    };

    // 1. Active dragged Globe or Gift Box follows mouse via spring-damper physics
    if (m_isDragging && m_dragIndex >= 0)
    {
        float ro[3], rd[3];
        ScreenToWorldRay(m_dragCurPt.x, m_dragCurPt.y, ro, rd);

        if (m_dragKind == DragKind::Globe && m_dragIndex < static_cast<int>(m_items.size()))
        {
            auto& d = m_items[m_dragIndex];
            d.resting = false;
            allResting = false;

            float targetX = d.wx, targetY = d.wy;
            if (std::abs(rd[2]) > 0.001f)
            {
                float t = (m_dragPlaneZ - ro[2]) / rd[2];
                if (t > 0.2f && t < 10.0f)
                {
                    targetX = ro[0] + rd[0] * t;
                    targetY = (ro[1] + rd[1] * t) - (d.shelfRow == 4 ? 0.0f : d.worldRadius * 1.15f);
                }
            }

            bool overTree = false;
            if (std::abs(rd[2]) > 0.001f)
            {
                float tTree = (kTreeZ - ro[2]) / rd[2];
                if (tTree > 0.2f && tTree < 10.0f)
                {
                    float tx = ro[0] + rd[0] * tTree;
                    float ty = ro[1] + rd[1] * tTree;
                    if (IsInTreeZone(tx, ty))
                    {
                        overTree = true;
                        targetX = tx;
                        targetY = ty;
                    }
                }
            }

            float desiredZ = overTree ? kTreeZ : ((targetY > 1.05f) ? 0.39f : ((targetY > 0.55f && (targetX < -0.95f || targetX > 0.95f)) ? 0.35f : 0.85f));
            m_dragPlaneZ += (desiredZ - m_dragPlaneZ) * std::min(1.0f, subDt * 12.0f);

            // Clamp drag target strictly inside the visible screen so you can NEVER drag off-screen!
            ClampToVisibleScreen(targetX, targetY, m_dragPlaneZ, d.worldRadius * 1.35f);

            if (overTree) d.shelfRow = 4;
            else if (d.shelfRow == 4) d.shelfRow = 1;

            float kSpring = 26.0f, kDamp = 0.72f;
            d.vx = d.vx * kDamp + (targetX - d.wx) * kSpring * (1.0f - kDamp);
            d.vy = d.vy * kDamp + (targetY - d.wy) * kSpring * (1.0f - kDamp);
            d.vz = d.vz * kDamp + (m_dragPlaneZ - d.wz) * kSpring * (1.0f - kDamp);

            d.wx += d.vx * subDt;
            d.wy += d.vy * subDt;
            d.wz += d.vz * subDt;
            ClampToVisibleScreen(d.wx, d.wy, d.wz, d.worldRadius * 1.25f);

            d.swayAngle = overTree ? ClampF(-d.vx * 0.22f, -0.45f, 0.45f) : (d.swayAngle * 0.85f);
            float speed = std::sqrt(d.vx*d.vx + d.vy*d.vy + d.vz*d.vz);
            d.shakeEnergy = std::min(1.4f, std::max(d.shakeEnergy, speed * 0.45f));
            anyMoved = true;
        }
        else if (m_dragKind == DragKind::Box && m_dragIndex < static_cast<int>(m_boxes.size()))
        {
            auto& b = m_boxes[m_dragIndex];
            b.resting = false;
            allResting = false;

            float targetX = b.wx, targetY = b.wy;
            if (std::abs(rd[2]) > 0.001f)
            {
                float t = (m_dragPlaneZ - ro[2]) / rd[2];
                if (t > 0.2f && t < 10.0f)
                {
                    targetX = ro[0] + rd[0] * t;
                    targetY = (ro[1] + rd[1] * t) - b.worldRadius * 0.9f;
                }
            }
            float desiredZ = (targetY > 1.05f) ? 0.39f : ((targetY > 0.55f && (targetX < -0.95f || targetX > 0.95f)) ? 0.35f : 0.86f);
            m_dragPlaneZ += (desiredZ - m_dragPlaneZ) * std::min(1.0f, subDt * 12.0f);
            ClampToVisibleScreen(targetX, targetY, m_dragPlaneZ, b.worldRadius * 1.45f);

            float kSpring = 24.0f, kDamp = 0.72f;
            b.vx = b.vx * kDamp + (targetX - b.wx) * kSpring * (1.0f - kDamp);
            b.vy = b.vy * kDamp + (targetY - b.wy) * kSpring * (1.0f - kDamp);
            b.vz = b.vz * kDamp + (m_dragPlaneZ - b.wz) * kSpring * (1.0f - kDamp);
            b.wx += b.vx * subDt;
            b.wy += b.vy * subDt;
            b.wz += b.vz * subDt;
            ClampToVisibleScreen(b.wx, b.wy, b.wz, b.worldRadius * 1.4f);
            anyMoved = true;
        }
        else if (m_dragKind == DragKind::Prop && m_dragIndex < static_cast<int>(m_props.size()))
        {
            auto& pr = m_props[m_dragIndex];
            pr.resting = false;
            allResting = false;

            float targetX = pr.wx, targetY = pr.wy;
            if (std::abs(rd[2]) > 0.001f)
            {
                float t = (m_dragPlaneZ - ro[2]) / rd[2];
                if (t > 0.2f && t < 10.0f)
                {
                    targetX = ro[0] + rd[0] * t;
                    targetY = (ro[1] + rd[1] * t) - pr.centerOffsetY;
                }
            }
            float desiredZ = (targetY > 1.05f) ? 0.36f : ((targetY > 0.55f && (targetX < -0.95f || targetX > 0.95f)) ? 0.34f : 0.62f);
            m_dragPlaneZ += (desiredZ - m_dragPlaneZ) * std::min(1.0f, subDt * 12.0f);
            ClampToVisibleScreen(targetX, targetY, m_dragPlaneZ, pr.worldRadius * 1.25f);

            float kSpring = 26.0f, kDamp = 0.72f;
            pr.vx = pr.vx * kDamp + (targetX - pr.wx) * kSpring * (1.0f - kDamp);
            pr.vy = pr.vy * kDamp + (targetY - pr.wy) * kSpring * (1.0f - kDamp);
            pr.vz = pr.vz * kDamp + (m_dragPlaneZ - pr.wz) * kSpring * (1.0f - kDamp);
            pr.wx += pr.vx * subDt;
            pr.wy += pr.vy * subDt;
            pr.wz += pr.vz * subDt;
            ClampToVisibleScreen(pr.wx, pr.wy, pr.wz, pr.worldRadius * 1.2f);
            anyMoved = true;
        }
    }

    // Shared gravity + 4-shelf landing helper
    auto stepBodyGravity = [&](float& wx, float& wy, float& wz, float& vx, float& vy, float& vz, bool& resting, int& shelfRow, float r, float* shakeOut)
    {
        if (!resting)
        {
            allResting = false;
            float prevY = wy;
            vy += kGravity * subDt;
            float drag = std::exp(-1.4f * subDt);
            vx *= drag; vz *= drag;

            if (wy < kSideShelfY - 0.06f)
            {
                float targetZ = ClampF(wz, kHearthZMin + 0.04f, kHearthZMax - 0.04f);
                vz += (targetZ - wz) * 9.0f * subDt;
                float targetX = ClampF(wx, kHearthXMin + r, kHearthXMax - r);
                vx += (targetX - wx) * 5.0f * subDt;
            }

            wx += vx * subDt; wy += vy * subDt; wz += vz * subDt;

            auto land = [&](float shelfY, float xMin, float xMax, float zMin, float zMax, int rowId, float bounceCoef) {
                wy = shelfY;
                wx = ClampF(wx, xMin + r, xMax - r);
                wz = ClampF(wz, zMin, zMax);
                shelfRow = rowId;
                ClampToVisibleScreen(wx, wy, wz, r * 1.25f);

                float impact = std::abs(vy);
                if (impact > 0.24f)
                {
                    vy = impact * bounceCoef;
                    vx *= 0.62f; vz *= 0.62f;
                    if (shakeOut) *shakeOut = std::min(1.4f, *shakeOut + impact * 0.38f);
                }
                else
                {
                    vy = 0.0f; vx *= 0.55f; vz *= 0.55f;
                    if (std::abs(vx) < 0.03f && std::abs(vz) < 0.03f) { vx = vz = 0.0f; resting = true; }
                }
            };

            bool overMantel = (wx >= kMantelXMin + r * 0.4f && wx <= kMantelXMax - r * 0.4f && wz >= kMantelZMin - 0.14f && wz <= kMantelZMax + 0.14f);
            bool overLeft   = (wx >= kLeftXMin + r * 0.4f   && wx <= kLeftXMax - r * 0.4f   && wz >= kSideZMin - 0.16f   && wz <= kSideZMax + 0.16f);
            bool overRight  = (wx >= kRightXMin + r * 0.4f  && wx <= kRightXMax - r * 0.4f  && wz >= kSideZMin - 0.16f   && wz <= kSideZMax + 0.16f);

            if (overMantel && prevY >= kMantelY - 0.02f && wy <= kMantelY && vy <= 0.0f)
                land(kMantelY, kMantelXMin, kMantelXMax, kMantelZMin, kMantelZMax, 0, 0.34f);
            else if (overLeft && prevY >= kSideShelfY - 0.02f && wy <= kSideShelfY && vy <= 0.0f)
                land(kSideShelfY, kLeftXMin, kLeftXMax, kSideZMin, kSideZMax, 2, 0.33f);
            else if (overRight && prevY >= kSideShelfY - 0.02f && wy <= kSideShelfY && vy <= 0.0f)
                land(kSideShelfY, kRightXMin, kRightXMax, kSideZMin, kSideZMax, 3, 0.33f);
            else if (wy <= kHearthY)
                land(kHearthY, kHearthXMin, kHearthXMax, kHearthZMin, kHearthZMax, 1, 0.30f);

            ClampToVisibleScreen(wx, wy, wz, r * 1.25f);
            anyMoved = true;
        }
        else if (std::abs(vx) > 0.005f || std::abs(vz) > 0.005f)
        {
            allResting = false;
            wx += vx * subDt; wz += vz * subDt;
            float fric = std::exp(-9.0f * subDt);
            vx *= fric; vz *= fric;
            clampShelfObj(wx, wy, wz, shelfRow, r);
            if (std::abs(vx) < 0.008f && std::abs(vz) < 0.008f) vx = vz = 0.0f;
            anyMoved = true;
        }
    };

    // 2. Step loose globes & tree ornaments
    for (size_t i = 0; i < m_items.size(); ++i)
    {
        auto& it = m_items[i];
        if (it.boxIndex >= 0) continue;
        if (m_isDragging && m_dragKind == DragKind::Globe && static_cast<int>(i) == m_dragIndex) continue;

        if (it.shelfRow == 4 && it.resting)
        {
            float ambientTarget = std::sin(sTreeClock * 1.15f + static_cast<float>(it.seed & 0xFFu) * 0.13f) * 0.045f;
            float accel = -14.0f * (it.swayAngle - ambientTarget) - 2.6f * it.swayVel;
            it.swayVel += accel * subDt;
            it.swayAngle = ClampF(it.swayAngle + it.swayVel * subDt, -0.55f, 0.55f);
            m_gpuStatesDirty = true;
            continue;
        }
        stepBodyGravity(it.wx, it.wy, it.wz, it.vx, it.vy, it.vz, it.resting, it.shelfRow, it.worldRadius, &it.shakeEnergy);
    }

    // 3. Step 3D Gift Boxes
    for (size_t i = 0; i < m_boxes.size(); ++i)
    {
        if (m_isDragging && m_dragKind == DragKind::Box && static_cast<int>(i) == m_dragIndex) continue;
        auto& b = m_boxes[i];
        stepBodyGravity(b.wx, b.wy, b.wz, b.vx, b.vy, b.vz, b.resting, b.shelfRow, b.worldRadius, nullptr);
    }

    // 3.5 Step Movable 3D Scene Props (Star, Bunny, Clock, 6 Candles)
    for (size_t i = 0; i < m_props.size(); ++i)
    {
        if (m_isDragging && m_dragKind == DragKind::Prop && static_cast<int>(i) == m_dragIndex) continue;
        auto& pr = m_props[i];
        if (!pr.resting)
        {
            allResting = false;
            float prevY = pr.wy;
            pr.vy += kGravity * subDt;
            float drag = std::exp(-1.4f * subDt);
            pr.vx *= drag; pr.vz *= drag;

            if (pr.wy < kSideShelfY - 0.06f)
            {
                float targetZ = ClampF(pr.wz, 0.44f, 1.12f);
                pr.vz += (targetZ - pr.wz) * 9.0f * subDt;
                float targetX = ClampF(pr.wx, kHearthXMin + pr.worldRadius, kHearthXMax - pr.worldRadius);
                pr.vx += (targetX - pr.wx) * 5.0f * subDt;
            }

            pr.wx += pr.vx * subDt; pr.wy += pr.vy * subDt; pr.wz += pr.vz * subDt;

            auto landProp = [&](float shelfY, float xMin, float xMax, float zMin, float zMax, int rowId, float bounceCoef) {
                pr.wy = shelfY;
                pr.wx = ClampF(pr.wx, xMin + pr.worldRadius, xMax - pr.worldRadius);
                pr.wz = ClampF(pr.wz, zMin, zMax);
                pr.shelfRow = rowId;
                ClampToVisibleScreen(pr.wx, pr.wy, pr.wz, pr.worldRadius * 1.2f);

                float impact = std::abs(pr.vy);
                if (impact > 0.24f)
                {
                    pr.vy = impact * bounceCoef;
                    pr.vx *= 0.60f; pr.vz *= 0.60f;
                }
                else
                {
                    pr.vy = 0.0f; pr.vx *= 0.55f; pr.vz *= 0.55f;
                    if (std::abs(pr.vx) < 0.03f && std::abs(pr.vz) < 0.03f) { pr.vx = pr.vz = 0.0f; pr.resting = true; }
                }
            };

            const float extraY      = (pr.id >= 3) ? 0.002f : ((pr.id == 2) ? 0.001f : 0.0f);
            const float propMantelY = 1.444f + extraY;
            const float propSideY   = kSideShelfY + extraY;
            const float propHearthY = 0.025f + extraY;
            bool overMantel = (pr.wx >= kMantelXMin + pr.worldRadius * 0.4f && pr.wx <= kMantelXMax - pr.worldRadius * 0.4f && pr.wz >= kMantelZMin - 0.14f && pr.wz <= kMantelZMax + 0.14f);
            bool overLeft   = (pr.wx >= kLeftXMin + pr.worldRadius * 0.4f   && pr.wx <= kLeftXMax - pr.worldRadius * 0.4f   && pr.wz >= kSideZMin - 0.16f   && pr.wz <= kSideZMax + 0.16f);
            bool overRight  = (pr.wx >= kRightXMin + pr.worldRadius * 0.4f  && pr.wx <= kRightXMax - pr.worldRadius * 0.4f  && pr.wz >= kSideZMin - 0.16f   && pr.wz <= kSideZMax + 0.16f);

            if (overMantel && prevY >= propMantelY - 0.02f && pr.wy <= propMantelY && pr.vy <= 0.0f)
                landProp(propMantelY, kMantelXMin, kMantelXMax, kMantelZMin, kMantelZMax, 0, 0.25f);
            else if (overLeft && prevY >= propSideY - 0.02f && pr.wy <= propSideY && pr.vy <= 0.0f)
                landProp(propSideY, kLeftXMin, kLeftXMax, kSideZMin, kSideZMax, 2, 0.25f);
            else if (overRight && prevY >= propSideY - 0.02f && pr.wy <= propSideY && pr.vy <= 0.0f)
                landProp(propSideY, kRightXMin, kRightXMax, kSideZMin, kSideZMax, 3, 0.25f);
            else if (pr.wy <= propHearthY)
                landProp(propHearthY, kHearthXMin, kHearthXMax, 0.42f, kHearthZMax, 1, 0.22f);

            ClampToVisibleScreen(pr.wx, pr.wy, pr.wz, pr.worldRadius * 1.2f);
            anyMoved = true;
        }
        else if (std::abs(pr.vx) > 0.005f || std::abs(pr.vz) > 0.005f)
        {
            allResting = false;
            pr.wx += pr.vx * subDt; pr.wz += pr.vz * subDt;
            float fric = std::exp(-9.0f * subDt);
            pr.vx *= fric; pr.vz *= fric;
            clampShelfObj(pr.wx, pr.wy, pr.wz, pr.shelfRow, pr.worldRadius);
            if (std::abs(pr.vx) < 0.008f && std::abs(pr.vz) < 0.008f) pr.vx = pr.vz = 0.0f;
            anyMoved = true;
        }
    }

    // 4. Collisions between loose globes (clamped strictly inside visible screen!)
    for (size_t i = 0; i < m_items.size(); ++i)
    {
        if (m_items[i].boxIndex >= 0) continue;
        for (size_t j = i + 1; j < m_items.size(); ++j)
        {
            if (m_items[j].boxIndex >= 0) continue;
            auto& a = m_items[i]; auto& b = m_items[j];
            bool aDrag = (m_isDragging && m_dragKind == DragKind::Globe && static_cast<int>(i) == m_dragIndex);
            bool bDrag = (m_isDragging && m_dragKind == DragKind::Globe && static_cast<int>(j) == m_dragIndex);

            if (a.shelfRow == 4 && b.shelfRow == 4)
            {
                float dx = b.wx - a.wx, dy = b.wy - a.wy;
                float minDist = (a.worldRadius + b.worldRadius) * 2.05f;
                float d2 = dx*dx + dy*dy;
                if (d2 < minDist * minDist)
                {
                    float d = std::sqrt(std::max(d2, 1e-6f));
                    float nx = (d > 1e-4f) ? (dx / d) : 1.0f;
                    float ny = (d > 1e-4f) ? (dy / d) : 0.0f;
                    float overlap = minDist - d;
                    float wA = aDrag ? 0.0f : (bDrag ? 1.0f : 0.5f);
                    float wB = bDrag ? 0.0f : (aDrag ? 1.0f : 0.5f);
                    a.wx -= nx * overlap * wA; a.wy -= ny * overlap * wA;
                    b.wx += nx * overlap * wB; b.wy += ny * overlap * wB;
                    a.swayVel -= nx * overlap * 6.0f * wA;
                    b.swayVel += nx * overlap * 6.0f * wB;
                    if (a.resting) clampShelfObj(a.wx, a.wy, a.wz, a.shelfRow, a.worldRadius);
                    if (b.resting) clampShelfObj(b.wx, b.wy, b.wz, b.shelfRow, b.worldRadius);
                    anyMoved = true;
                }
                continue;
            }

            if (std::abs(a.wy - b.wy) > (a.worldRadius + b.worldRadius) * 1.4f) continue;
            float dx = b.wx - a.wx, dz = b.wz - a.wz;
            float minDist = (a.worldRadius + b.worldRadius) * 1.92f;
            float d2 = dx*dx + dz*dz;
            if (d2 < minDist * minDist)
            {
                float d = std::sqrt(std::max(d2, 1e-6f));
                float nx = (d > 1e-4f) ? (dx / d) : 1.0f;
                float nz = (d > 1e-4f) ? (dz / d) : 0.0f;
                float overlap = minDist - d;
                float wA = aDrag ? 0.0f : (bDrag ? 1.0f : 0.5f);
                float wB = bDrag ? 0.0f : (aDrag ? 1.0f : 0.5f);
                a.wx -= nx * overlap * wA; a.wz -= nz * overlap * wA;
                b.wx += nx * overlap * wB; b.wz += nz * overlap * wB;
                if (a.resting) clampShelfObj(a.wx, a.wy, a.wz, a.shelfRow, a.worldRadius);
                if (b.resting) clampShelfObj(b.wx, b.wy, b.wz, b.shelfRow, b.worldRadius);
                anyMoved = true;
            }
        }
    }

    // 5. Collisions between Gift Boxes
    for (size_t i = 0; i < m_boxes.size(); ++i)
    {
        for (size_t j = i + 1; j < m_boxes.size(); ++j)
        {
            auto& a = m_boxes[i]; auto& b = m_boxes[j];
            if (std::abs(a.wy - b.wy) > (a.worldRadius + b.worldRadius) * 1.4f) continue;
            float dx = b.wx - a.wx, dz = b.wz - a.wz;
            float minDist = (a.worldRadius + b.worldRadius) * 2.25f;
            float d2 = dx*dx + dz*dz;
            if (d2 < minDist * minDist)
            {
                float d = std::sqrt(std::max(d2, 1e-6f));
                float nx = (d > 1e-4f) ? (dx / d) : 1.0f;
                float nz = (d > 1e-4f) ? (dz / d) : 0.0f;
                float overlap = minDist - d;
                bool aDrag = (m_isDragging && m_dragKind == DragKind::Box && static_cast<int>(i) == m_dragIndex);
                bool bDrag = (m_isDragging && m_dragKind == DragKind::Box && static_cast<int>(j) == m_dragIndex);
                float wA = aDrag ? 0.0f : (bDrag ? 1.0f : 0.5f);
                float wB = bDrag ? 0.0f : (aDrag ? 1.0f : 0.5f);
                a.wx -= nx * overlap * wA; a.wz -= nz * overlap * wA;
                b.wx += nx * overlap * wB; b.wz += nz * overlap * wB;
                if (a.resting) clampShelfObj(a.wx, a.wy, a.wz, a.shelfRow, a.worldRadius);
                if (b.resting) clampShelfObj(b.wx, b.wy, b.wz, b.shelfRow, b.worldRadius);
                anyMoved = true;
            }
        }
    }

    if (anyMoved)
    {
        UpdateProjections();
        SyncPropsToRenderer();
        m_gpuStatesDirty = true;
        if (allResting) m_overlayDirty = true;
    }

    if (allResting && m_needSaveAfterSettle && !m_isDragging)
    {
        m_needSaveAfterSettle = false;
        m_overlayDirty = true;
        SaveLayout();
    }
}

void SnowGlobeIcons::Tick(float dt)
{
    if (!m_enabled || !m_hwnd || (m_items.empty() && m_boxes.empty()))
        return;

    m_zOrderAccum += dt;
    if (m_zOrderAccum >= 0.75f)
    {
        m_zOrderAccum = 0.0f;
        KeepAboveDesktop();
    }

    StepPhysics(dt);

    bool anyChanged = false;
    float lerpStep = std::min(1.0f, dt * 11.0f);

    for (size_t i = 0; i < m_items.size(); ++i)
    {
        if (m_items[i].boxIndex >= 0) continue;
        float tHover = (static_cast<int>(i) == m_hoverGlobe || (m_isDragging && m_dragKind == DragKind::Globe && static_cast<int>(i) == m_dragIndex)) ? 1.0f : 0.0f;
        float tSel   = (static_cast<int>(i) == m_selectedGlobe) ? 1.0f : 0.0f;
        if (std::abs(m_items[i].hoverAmt - tHover) > 0.004f) { m_items[i].hoverAmt += (tHover - m_items[i].hoverAmt) * lerpStep; anyChanged = true; }
        if (std::abs(m_items[i].selectAmt - tSel) > 0.004f)  { m_items[i].selectAmt += (tSel - m_items[i].selectAmt) * lerpStep; anyChanged = true; }
        if (m_items[i].shakeEnergy > 0.005f) { m_items[i].shakeEnergy *= std::exp(-2.2f * dt); anyChanged = true; }
        else m_items[i].shakeEnergy = 0.0f;
    }

    for (size_t i = 0; i < m_boxes.size(); ++i)
    {
        float tHover = (static_cast<int>(i) == m_hoverBox || (m_isDragging && m_dragKind == DragKind::Box && static_cast<int>(i) == m_dragIndex)) ? 1.0f : 0.0f;
        float tOpen  = (static_cast<int>(i) == m_openBoxIndex) ? 1.0f : 0.0f;
        if (std::abs(m_boxes[i].hoverAmt - tHover) > 0.004f) { m_boxes[i].hoverAmt += (tHover - m_boxes[i].hoverAmt) * lerpStep; anyChanged = true; }
        if (std::abs(m_boxes[i].openAmt - tOpen) > 0.004f)   { m_boxes[i].openAmt  += (tOpen  - m_boxes[i].openAmt)  * lerpStep; anyChanged = true; }
    }

    if ((anyChanged || m_gpuStatesDirty) && m_renderer)
    {
        m_gpuStatesDirty = false;
        RefreshGPUOrderAndUpload();
    }

    if (m_overlayDirty)
    {
        m_overlayDirty = false;
        RenderHitAndTooltipOverlay();
    }
}

void SnowGlobeIcons::ComputeOpenPanelGeometry()
{
    m_panelTiles.clear();
    m_panelRect = {};
    m_panelCloseRect = {};

    if (m_openBoxIndex < 0 || m_openBoxIndex >= static_cast<int>(m_boxes.size()))
        return;

    std::vector<int> members;
    for (int i = 0; i < static_cast<int>(m_items.size()); ++i)
        if (m_items[i].boxIndex == m_openBoxIndex)
            members.push_back(i);

    float sc = static_cast<float>(m_height) / 1080.0f;
    int tileW = static_cast<int>(108.0f * sc);
    int tileH = static_cast<int>(96.0f * sc);
    int pad   = static_cast<int>(16.0f * sc);
    int hdrH  = static_cast<int>(38.0f * sc);
    int gap   = static_cast<int>(8.0f * sc);

    int count = static_cast<int>(members.size());
    int cols = std::max(1, std::min(4, count == 0 ? 1 : count));
    int rows = std::max(1, (count + cols - 1) / cols);

    int pw = pad * 2 + cols * tileW + (cols - 1) * gap;
    int ph = hdrH + pad + rows * tileH + (rows - 1) * gap + pad;

    const auto& box = m_boxes[m_openBoxIndex];
    int px = static_cast<int>(box.screenCx) - pw / 2;
    int py = (box.shelfRow == 0)
        ? (static_cast<int>(box.screenBaseY) + static_cast<int>(16 * sc))
        : (static_cast<int>(box.screenCy - box.screenRadius) - ph - static_cast<int>(18 * sc));

    px = std::max(16, std::min(m_width - pw - 16, px));
    py = std::max(16, std::min(m_height - ph - 16, py));

    m_panelRect = { px, py, px + pw, py + ph };
    int cSz = static_cast<int>(24.0f * sc);
    m_panelCloseRect = { px + pw - pad - cSz, py + (hdrH - cSz) / 2, px + pw - pad, py + (hdrH + cSz) / 2 };

    for (int i = 0; i < count; ++i)
    {
        int r = i / cols;
        int c = i % cols;
        int tx = px + pad + c * (tileW + gap);
        int ty = py + hdrH + pad / 2 + r * (tileH + gap);
        m_panelTiles.push_back({ members[i], { tx, ty, tx + tileW, ty + tileH } });
    }
}

void SnowGlobeIcons::RenderHitAndTooltipOverlay()
{
    if (!m_hwnd || !m_gdipToken) return;
    ComputeOpenPanelGeometry();

    HDC screenDC = GetDC(nullptr);
    HDC memDC = CreateCompatibleDC(screenDC);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = m_width;
    bmi.bmiHeader.biHeight = -m_height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib)
    {
        DeleteDC(memDC);
        ReleaseDC(nullptr, screenDC);
        return;
    }

    HGDIOBJ oldBmp = SelectObject(memDC, dib);

    {
        Gdiplus::Bitmap surface(m_width, m_height, m_width * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bits));
        Gdiplus::Graphics g(&surface);
        g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));

        // 1. Nearly invisible alpha=1 hit-test masks over each loose 3D globe & 3D Gift Box
        //    (when a box is open, cover the whole screen with alpha=1 so clicking outside closes the box!)
        if (m_openBoxIndex >= 0)
        {
            Gdiplus::SolidBrush dismissBrush(Gdiplus::Color(1, 0, 0, 0));
            g.FillRectangle(&dismissBrush, 0, 0, m_width, m_height);
        }
        else
        {
            Gdiplus::SolidBrush hitBrush(Gdiplus::Color(1, 0, 0, 0));
            for (const auto& it : m_items)
            {
                if (it.boxIndex >= 0) continue;
                float r = it.screenRadius * 1.18f;
                g.FillEllipse(&hitBrush, it.screenCx - r, it.screenCy - r, r * 2.0f, r * 2.35f);
            }
            for (const auto& b : m_boxes)
            {
                float r = b.screenRadius * 1.25f;
                g.FillEllipse(&hitBrush, b.screenCx - r, b.screenCy - r, r * 2.0f, r * 2.15f);
            }
            for (const auto& pr : m_props)
            {
                float r = pr.screenRadius * 1.15f;
                g.FillEllipse(&hitBrush, pr.screenCx - r, pr.screenCy - r, r * 2.0f, r * 2.10f);
            }
        }

        Gdiplus::FontFamily fontFam(L"Segoe UI");
        float sc = static_cast<float>(m_height) / 1080.0f;

        // 2. Open Gift Box frosted-glass showcase popover panel!
        if (m_openBoxIndex >= 0 && m_openBoxIndex < static_cast<int>(m_boxes.size()))
        {
            const auto& box = m_boxes[m_openBoxIndex];
            float px = static_cast<float>(m_panelRect.left);
            float py = static_cast<float>(m_panelRect.top);
            float pw = static_cast<float>(m_panelRect.right - m_panelRect.left);
            float ph = static_cast<float>(m_panelRect.bottom - m_panelRect.top);
            float rad = 16.0f * sc;

            Gdiplus::GraphicsPath pPath;
            pPath.AddArc(px, py, rad * 2, rad * 2, 180, 90);
            pPath.AddArc(px + pw - rad * 2, py, rad * 2, rad * 2, 270, 90);
            pPath.AddArc(px + pw - rad * 2, py + ph - rad * 2, rad * 2, rad * 2, 0, 90);
            pPath.AddArc(px, py + ph - rad * 2, rad * 2, rad * 2, 90, 90);
            pPath.CloseFigure();

            Gdiplus::LinearGradientBrush bgBrush(
                Gdiplus::RectF(px, py, pw, ph),
                Gdiplus::Color(232, 24, 16, 18),
                Gdiplus::Color(238, 14, 10, 14),
                Gdiplus::LinearGradientModeVertical);
            g.FillPath(&bgBrush, &pPath);

            Gdiplus::Pen borderPen(Gdiplus::Color(215, 238, 178, 86), 1.6f);
            g.DrawPath(&borderPen, &pPath);

            // Header title + count
            std::wstring title = box.name + L" (" + std::to_wstring(m_panelTiles.size()) + L")";
            Gdiplus::Font hdrFont(&fontFam, 14.0f * sc, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::SolidBrush hdrBrush(Gdiplus::Color(250, 255, 236, 198));
            Gdiplus::StringFormat sfLeft;
            sfLeft.SetAlignment(Gdiplus::StringAlignmentNear);
            sfLeft.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            g.DrawString(title.c_str(), -1, &hdrFont,
                Gdiplus::RectF(px + 16.0f * sc, py + 2.0f, pw - 56.0f * sc, 36.0f * sc), &sfLeft, &hdrBrush);

            // Close 'X' button
            {
                float cx = static_cast<float>(m_panelCloseRect.left);
                float cy = static_cast<float>(m_panelCloseRect.top);
                float cw = static_cast<float>(m_panelCloseRect.right - m_panelCloseRect.left);
                float ch = static_cast<float>(m_panelCloseRect.bottom - m_panelCloseRect.top);
                Gdiplus::SolidBrush xBg(Gdiplus::Color(90, 255, 255, 255));
                g.FillEllipse(&xBg, cx, cy, cw, ch);
                Gdiplus::Pen xPen(Gdiplus::Color(235, 255, 235, 210), 1.8f);
                float m = cw * 0.28f;
                g.DrawLine(&xPen, cx + m, cy + m, cx + cw - m, cy + ch - m);
                g.DrawLine(&xPen, cx + cw - m, cy + m, cx + m, cy + ch - m);
            }

            // Subtle gold divider line
            Gdiplus::Pen divPen(Gdiplus::Color(95, 238, 178, 86), 1.0f);
            g.DrawLine(&divPen, px + 14.0f * sc, py + 38.0f * sc, px + pw - 14.0f * sc, py + 38.0f * sc);

            // Icon tiles inside the open box
            Gdiplus::Font tileFont(&fontFam, 11.5f * sc, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::StringFormat sfCenter;
            sfCenter.SetAlignment(Gdiplus::StringAlignmentCenter);
            sfCenter.SetLineAlignment(Gdiplus::StringAlignmentNear);
            sfCenter.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

            for (const auto& pt : m_panelTiles)
            {
                const auto& it = m_items[pt.itemIndex];
                bool isH = (pt.itemIndex == m_hoverPanelItem);
                bool isS = (pt.itemIndex == m_selectedPanelItem);

                float tx = static_cast<float>(pt.rect.left);
                float ty = static_cast<float>(pt.rect.top);
                float tw = static_cast<float>(pt.rect.right - pt.rect.left);
                float th = static_cast<float>(pt.rect.bottom - pt.rect.top);

                if (isH || isS)
                {
                    Gdiplus::SolidBrush selBg(Gdiplus::Color(isH ? 95 : 65, 255, 194, 96));
                    g.FillRectangle(&selBg, tx, ty, tw, th);
                    Gdiplus::Pen selPen(Gdiplus::Color(200, 255, 206, 115), 1.2f);
                    g.DrawRectangle(&selPen, tx, ty, tw, th);
                }

                // Mini glass snow globe badge around each icon
                float gr = 24.0f * sc;
                float gcx = tx + tw * 0.5f;
                float gcy = ty + gr + 6.0f * sc;
                Gdiplus::SolidBrush gBg(Gdiplus::Color(150, 30, 36, 52));
                g.FillEllipse(&gBg, gcx - gr, gcy - gr, gr * 2, gr * 2);

                if (it.icon)
                {
                    float isz = gr * 1.32f;
                    Gdiplus::Bitmap* bmp = Gdiplus::Bitmap::FromHICON(it.icon);
                    if (bmp)
                    {
                        g.DrawImage(bmp, gcx - isz * 0.5f, gcy - isz * 0.5f, isz, isz);
                        delete bmp;
                    }
                }

                Gdiplus::Pen gRim(Gdiplus::Color(isH ? 240 : 165, 245, 210, 145), isH ? 1.8f : 1.2f);
                g.DrawEllipse(&gRim, gcx - gr, gcy - gr, gr * 2, gr * 2);

                Gdiplus::SolidBrush txtBr(Gdiplus::Color(248, 255, 246, 232));
                g.DrawString(it.name.c_str(), -1, &tileFont,
                    Gdiplus::RectF(tx + 4.0f, gcy + gr + 4.0f * sc, tw - 8.0f, th - (gr * 2 + 12.0f * sc)),
                    &sfCenter, &txtBr);
            }
        }
        else if (!m_isDragging)
        {
            // 3. Floating dark-glass nameplate tooltip for hovered Gift Box OR hovered/selected loose globe
            std::wstring labelText;
            float cx = 0.0f, baseY = 0.0f, topY = 0.0f;
            int shelfRow = 1;

            if (m_hoverBox >= 0 && m_hoverBox < static_cast<int>(m_boxes.size()))
            {
                const auto& b = m_boxes[m_hoverBox];
                int cnt = 0;
                for (const auto& it : m_items) if (it.boxIndex == m_hoverBox) ++cnt;
                labelText = b.name + L" (" + std::to_wstring(cnt) + L")";
                cx = b.screenCx; baseY = b.screenBaseY; topY = b.screenCy - b.screenRadius; shelfRow = b.shelfRow;
            }
            else
            {
                int lIdx = (m_hoverGlobe >= 0) ? m_hoverGlobe : m_selectedGlobe;
                if (lIdx >= 0 && lIdx < static_cast<int>(m_items.size()) && m_items[lIdx].boxIndex < 0)
                {
                    const auto& it = m_items[lIdx];
                    labelText = it.name;
                    cx = it.screenCx; baseY = it.screenBaseY; topY = it.screenCy - it.screenRadius; shelfRow = it.shelfRow;
                }
            }

            if (!labelText.empty())
            {
                Gdiplus::Font labelFont(&fontFam, std::max(11.0f, 13.0f * sc), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
                Gdiplus::StringFormat sf;
                sf.SetAlignment(Gdiplus::StringAlignmentCenter);
                sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                Gdiplus::RectF measure;
                g.MeasureString(labelText.c_str(), -1, &labelFont, Gdiplus::PointF(0, 0), &measure);
                float padX = 12.0f, padY = 5.0f;
                float lw = std::min(static_cast<float>(m_width) - 24.0f, measure.Width + padX * 2.0f);
                float lh = measure.Height + padY * 2.0f;
                float lx = ClampF(cx - lw * 0.5f, 10.0f, static_cast<float>(m_width) - lw - 10.0f);
                float ly = (shelfRow == 0) ? (baseY + 10.0f) : (topY - lh - 12.0f);
                ly = ClampF(ly, 10.0f, static_cast<float>(m_height) - lh - 10.0f);

                Gdiplus::GraphicsPath pill;
                float pr = lh * 0.45f;
                pill.AddArc(lx, ly, pr * 2, pr * 2, 180, 90);
                pill.AddArc(lx + lw - pr * 2, ly, pr * 2, pr * 2, 270, 90);
                pill.AddArc(lx + lw - pr * 2, ly + lh - pr * 2, pr * 2, pr * 2, 0, 90);
                pill.AddArc(lx, ly + lh - pr * 2, pr * 2, pr * 2, 90, 90);
                pill.CloseFigure();

                Gdiplus::SolidBrush pillBg(Gdiplus::Color(225, 18, 12, 14));
                g.FillPath(&pillBg, &pill);
                Gdiplus::Pen pillBorder(Gdiplus::Color(200, 245, 182, 90), 1.2f);
                g.DrawPath(&pillBorder, &pill);

                Gdiplus::SolidBrush txtBrush(Gdiplus::Color(252, 255, 246, 232));
                g.DrawString(labelText.c_str(), -1, &labelFont,
                    Gdiplus::RectF(lx + padX * 0.5f, ly, lw - padX, lh), &sf, &txtBrush);
            }
        }
    }

    POINT dstPos{ m_monitorRect.left, m_monitorRect.top };
    SIZE wndSize{ m_width, m_height };
    POINT srcPos{ 0, 0 };
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;

    UpdateLayeredWindow(m_hwnd, screenDC, &dstPos, &wndSize, memDC, &srcPos, 0, &bf, ULW_ALPHA);

    SelectObject(memDC, oldBmp);
    DeleteObject(dib);
    DeleteDC(memDC);
    ReleaseDC(nullptr, screenDC);
}

int SnowGlobeIcons::HitTestGlobe(int x, int y) const
{
    int best = -1;
    float bestScore = -1e9f;
    for (int i = 0; i < static_cast<int>(m_items.size()); ++i)
    {
        const auto& it = m_items[i];
        if (it.boxIndex >= 0) continue;
        float dx = static_cast<float>(x) - it.screenCx;
        float dy = static_cast<float>(y) - it.screenCy;
        float r = it.screenRadius * 1.15f;
        float dist2 = dx * dx + dy * dy;
        bool hitSphere = (dist2 <= r * r);
        bool hitPed    = (it.shelfRow != 4 && std::abs(dx) <= r * 0.80f && y >= it.screenCy && y <= it.screenBaseY + 6.0f);
        if (hitSphere || hitPed)
        {
            float normDist = std::sqrt(dist2) / std::max(1.0f, r);
            float score = it.wz * 0.45f - normDist * 1.15f;
            if (score > bestScore) { bestScore = score; best = i; }
        }
    }
    return best;
}

int SnowGlobeIcons::HitTestBox(int x, int y) const
{
    int best = -1;
    float bestZ = -1e9f;
    for (int i = 0; i < static_cast<int>(m_boxes.size()); ++i)
    {
        const auto& b = m_boxes[i];
        float dx = static_cast<float>(x) - b.screenCx;
        float dy = static_cast<float>(y) - b.screenCy;
        float r = b.screenRadius * 1.22f;
        if (dx * dx + dy * dy <= r * r && b.wz > bestZ)
        {
            bestZ = b.wz;
            best = i;
        }
    }
    return best;
}

int SnowGlobeIcons::HitTestProp(int x, int y) const
{
    int best = -1;
    float bestScore = -1e9f;
    for (int i = 0; i < static_cast<int>(m_props.size()); ++i)
    {
        const auto& pr = m_props[i];
        float dx = static_cast<float>(x) - pr.screenCx;
        float dy = static_cast<float>(y) - pr.screenCy;
        float r = pr.screenRadius * 1.12f;
        float dist2 = dx * dx + dy * dy;
        if (dist2 <= r * r)
        {
            float normDist = std::sqrt(dist2) / std::max(1.0f, r);
            float score = pr.wz * 0.45f - normDist * 1.15f;
            if (score > bestScore) { bestScore = score; best = i; }
        }
    }
    return best;
}

int SnowGlobeIcons::HitTestPanelItem(int x, int y, bool& outHitClose, bool& outInsidePanel) const
{
    outHitClose = false;
    outInsidePanel = false;
    if (m_openBoxIndex < 0) return -1;

    if (x >= m_panelRect.left && x <= m_panelRect.right && y >= m_panelRect.top && y <= m_panelRect.bottom)
    {
        outInsidePanel = true;
        if (x >= m_panelCloseRect.left && x <= m_panelCloseRect.right &&
            y >= m_panelCloseRect.top  && y <= m_panelCloseRect.bottom)
        {
            outHitClose = true;
            return -1;
        }
        for (const auto& pt : m_panelTiles)
        {
            if (x >= pt.rect.left && x <= pt.rect.right && y >= pt.rect.top && y <= pt.rect.bottom)
                return pt.itemIndex;
        }
    }
    return -1;
}

void SnowGlobeIcons::LaunchItem(int index)
{
    if (index < 0 || index >= static_cast<int>(m_items.size()))
        return;
    const auto& it = m_items[index];
    if (!it.pidl) return;

    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_IDLIST;
    sei.lpIDList = it.pidl;
    sei.lpVerb = L"open";
    sei.nShow = SW_SHOWNORMAL;
    ShellExecuteExW(&sei);
}

void SnowGlobeIcons::RefreshIcons()
{
    if (!m_enabled) return;
    HideOriginalIcons();
    EnumerateDesktopItems();
    InitSceneProps();
    if (m_groupedInBoxes) BuildGiftBoxes();
    else ApplyDefaultShelfLayout();
    LoadSavedLayout();
    UpdateProjections();
    BuildGPUData();
    SyncToRenderer();
    m_overlayDirty = true;
    RenderHitAndTooltipOverlay();
}

void SnowGlobeIcons::ResetLayout()
{
    if (!m_enabled || m_items.empty()) return;
    std::wstring path = GetLayoutFilePath();
    if (!path.empty())
        DeleteFileW(path.c_str());

    m_openBoxIndex = -1;
    InitSceneProps();
    if (m_groupedInBoxes)
        BuildGiftBoxes();
    else
    {
        m_boxes.clear();
        for (auto& it : m_items) it.boxIndex = -1;
        ApplyDefaultShelfLayout();
    }
    UpdateProjections();
    SyncPropsToRenderer();
    RefreshGPUOrderAndUpload();
    m_overlayDirty = true;
    RenderHitAndTooltipOverlay();
}

LRESULT CALLBACK SnowGlobeIcons::OverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (g_instance)
    {
        if (!g_instance->m_hwnd)
            g_instance->m_hwnd = hwnd;
        return g_instance->HandleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT SnowGlobeIcons::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_MOUSEMOVE:
    {
        int x = static_cast<short>(LOWORD(lParam));
        int y = static_cast<short>(HIWORD(lParam));

        if (m_dragKind != DragKind::None && (wParam & MK_LBUTTON))
        {
            m_dragCurPt.x = x;
            m_dragCurPt.y = y;
            if (!m_isDragging)
            {
                int dx = x - m_dragStartPt.x;
                int dy = y - m_dragStartPt.y;
                if (dx * dx + dy * dy >= 36) // 6px threshold
                {
                    if (m_dragKind == DragKind::PanelIcon && m_dragIndex >= 0 && m_dragIndex < static_cast<int>(m_items.size()))
                    {
                        // Pop this icon OUT of the open Gift Box as a live 3D snow globe!
                        auto& it = m_items[m_dragIndex];
                        it.boxIndex = -1;
                        it.shelfRow = 1;
                        it.resting = false;
                        float ro[3], rd[3];
                        ScreenToWorldRay(x, y, ro, rd);
                        m_dragPlaneZ = 0.72f;
                        if (std::abs(rd[2]) > 0.001f)
                        {
                            float t = (m_dragPlaneZ - ro[2]) / rd[2];
                            it.wx = ro[0] + rd[0] * t;
                            it.wy = ro[1] + rd[1] * t - it.worldRadius;
                            it.wz = m_dragPlaneZ;
                        }
                        m_openBoxIndex = -1;
                        m_dragKind = DragKind::Globe;
                    }
                    m_isDragging = true;
                    m_overlayDirty = true;
                    m_gpuStatesDirty = true;
                }
            }
            return 0;
        }

        if (m_openBoxIndex >= 0)
        {
            bool hitClose = false, inside = false;
            int pIdx = HitTestPanelItem(x, y, hitClose, inside);
            if (pIdx != m_hoverPanelItem)
            {
                m_hoverPanelItem = pIdx;
                m_overlayDirty = true;
            }
        }
        else
        {
            int bIdx = HitTestBox(x, y);
            int gIdx = (bIdx >= 0) ? -1 : HitTestGlobe(x, y);
            int prIdx = (bIdx >= 0 || gIdx >= 0) ? -1 : HitTestProp(x, y);
            if (bIdx != m_hoverBox || gIdx != m_hoverGlobe || prIdx != m_hoverProp)
            {
                m_hoverBox = bIdx;
                m_hoverGlobe = gIdx;
                m_hoverProp = prIdx;
                m_overlayDirty = true;
                m_gpuStatesDirty = true;
            }
        }

        if (!m_trackingMouse)
        {
            TRACKMOUSEEVENT tme{};
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
            m_trackingMouse = true;
        }
        return 0;
    }

    case WM_MOUSELEAVE:
        m_trackingMouse = false;
        if (!m_isDragging)
        {
            if (m_hoverBox != -1 || m_hoverGlobe != -1 || m_hoverProp != -1 || m_hoverPanelItem != -1)
            {
                m_hoverBox = -1;
                m_hoverGlobe = -1;
                m_hoverProp = -1;
                m_hoverPanelItem = -1;
                m_overlayDirty = true;
                m_gpuStatesDirty = true;
            }
        }
        return 0;

    case WM_LBUTTONDOWN:
    {
        int x = static_cast<short>(LOWORD(lParam));
        int y = static_cast<short>(HIWORD(lParam));

        // If a Gift Box panel is currently open, handle clicks on it (or click outside to close!)
        if (m_openBoxIndex >= 0)
        {
            bool hitClose = false, inside = false;
            int pIdx = HitTestPanelItem(x, y, hitClose, inside);
            if (hitClose)
            {
                m_openBoxIndex = -1;
                m_hoverPanelItem = -1;
                m_overlayDirty = true;
                m_gpuStatesDirty = true;
                return 0;
            }
            if (inside)
            {
                m_selectedPanelItem = pIdx;
                if (pIdx >= 0)
                {
                    m_dragKind = DragKind::PanelIcon;
                    m_dragIndex = pIdx;
                    m_isDragging = false;
                    m_dragStartPt.x = m_dragCurPt.x = x;
                    m_dragStartPt.y = m_dragCurPt.y = y;
                    SetCapture(hwnd);
                }
                m_overlayDirty = true;
                return 0;
            }
            // Clicked outside open panel -> close the Gift Box!
            int clickedBox = HitTestBox(x, y);
            int prevOpen = m_openBoxIndex;
            m_openBoxIndex = -1;
            m_hoverPanelItem = -1;
            m_overlayDirty = true;
            m_gpuStatesDirty = true;
            if (clickedBox == prevOpen)
                return 0; // Toggle closed
        }

        // Check Gift Boxes first, then loose 3D Globes
        int bIdx = HitTestBox(x, y);
        if (bIdx >= 0)
        {
            m_dragKind = DragKind::Box;
            m_dragIndex = bIdx;
            m_isDragging = false;
            m_dragStartPt.x = m_dragCurPt.x = x;
            m_dragStartPt.y = m_dragCurPt.y = y;
            m_dragPlaneZ = m_boxes[bIdx].wz;
            SetCapture(hwnd);
            return 0;
        }

        int gIdx = HitTestGlobe(x, y);
        if (gIdx != m_selectedGlobe)
        {
            m_selectedGlobe = gIdx;
            m_overlayDirty = true;
            m_gpuStatesDirty = true;
        }
        if (gIdx >= 0)
        {
            m_dragKind = DragKind::Globe;
            m_dragIndex = gIdx;
            m_isDragging = false;
            m_dragStartPt.x = m_dragCurPt.x = x;
            m_dragStartPt.y = m_dragCurPt.y = y;
            m_dragPlaneZ = m_items[gIdx].wz;
            SetCapture(hwnd);
            return 0;
        }

        int prIdx = HitTestProp(x, y);
        if (prIdx >= 0)
        {
            m_dragKind = DragKind::Prop;
            m_dragIndex = prIdx;
            m_isDragging = false;
            m_dragStartPt.x = m_dragCurPt.x = x;
            m_dragStartPt.y = m_dragCurPt.y = y;
            m_dragPlaneZ = m_props[prIdx].wz;
            SetCapture(hwnd);
        }
        return 0;
    }

    case WM_LBUTTONUP:
    {
        m_dragCurPt.x = static_cast<short>(LOWORD(lParam));
        m_dragCurPt.y = static_cast<short>(HIWORD(lParam));

        DragKind kind = m_dragKind;
        int idx = m_dragIndex;
        bool wasDragging = m_isDragging;
        m_dragKind = DragKind::None;
        m_dragIndex = -1;
        m_isDragging = false;

        if (GetCapture() == hwnd)
            ReleaseCapture();

        if (!wasDragging)
        {
            // Clean click (not a drag) on a Gift Box -> open / toggle it!
            if (kind == DragKind::Box && idx >= 0 && idx < static_cast<int>(m_boxes.size()))
            {
                m_openBoxIndex = (m_openBoxIndex == idx) ? -1 : idx;
                m_hoverPanelItem = -1;
                m_selectedPanelItem = -1;
                m_overlayDirty = true;
                m_gpuStatesDirty = true;
            }
            return 0;
        }

        if (kind == DragKind::Globe && idx >= 0 && idx < static_cast<int>(m_items.size()))
        {
            auto& d = m_items[idx];

            // Check if dropped onto a Gift Box -> pack icon neatly back into that box!
            int dropBox = HitTestBox(m_dragCurPt.x, m_dragCurPt.y);
            if (dropBox >= 0 && dropBox < static_cast<int>(m_boxes.size()))
            {
                d.boxIndex = dropBox;
                d.vx = d.vy = d.vz = 0.0f;
                d.resting = true;
                m_needSaveAfterSettle = true;
                m_gpuStatesDirty = true;
                m_overlayDirty = true;
                return 0;
            }

            // Check if dropped on the Christmas tree -> hang as swaying ornament!
            bool hangOnTree = (d.shelfRow == 4) || IsInTreeZone(d.wx, d.wy);
            float treeX = d.wx, treeY = d.wy;
            float ro[3], rd[3];
            ScreenToWorldRay(m_dragCurPt.x, m_dragCurPt.y, ro, rd);
            if (std::abs(rd[2]) > 0.001f)
            {
                float tTree = (kTreeZ - ro[2]) / rd[2];
                if (tTree > 0.2f && tTree < 10.0f)
                {
                    float tx = ro[0] + rd[0] * tTree;
                    float ty = ro[1] + rd[1] * tTree;
                    if (IsInTreeZone(tx, ty))
                    {
                        hangOnTree = true;
                        treeX = tx;
                        treeY = ty;
                    }
                }
            }

            if (hangOnTree)
            {
                d.wx = ClampF(treeX, kTreeXMin, kTreeXMax);
                d.wy = ClampF(treeY, kTreeYMin, kTreeYMax);
                d.wz = kTreeZ;
                ClampToVisibleScreen(d.wx, d.wy, d.wz, d.worldRadius * 1.35f);
                d.shelfRow = 4;
                d.swayVel = ClampF(-d.vx * 1.4f, -3.5f, 3.5f);
                d.vx = d.vy = d.vz = 0.0f;
                d.resting = true;
                UpdateProjections();
            }
            else
            {
                if (d.shelfRow == 4) d.shelfRow = 1;
                d.vx = ClampF(d.vx, -2.8f, 2.8f);
                d.vy = ClampF(d.vy, -2.5f, 2.2f);
                d.vz = ClampF(d.vz, -1.2f, 1.2f);
                d.resting = false;
            }
            m_needSaveAfterSettle = true;
            m_gpuStatesDirty = true;
            m_overlayDirty = true;
        }
        else if (kind == DragKind::Box && idx >= 0 && idx < static_cast<int>(m_boxes.size()))
        {
            auto& b = m_boxes[idx];
            b.vx = ClampF(b.vx, -2.4f, 2.4f);
            b.vy = ClampF(b.vy, -2.2f, 1.8f);
            b.vz = ClampF(b.vz, -1.0f, 1.0f);
            b.resting = false;
            m_needSaveAfterSettle = true;
            m_gpuStatesDirty = true;
            m_overlayDirty = true;
        }
        else if (kind == DragKind::Prop && idx >= 0 && idx < static_cast<int>(m_props.size()))
        {
            auto& pr = m_props[idx];
            pr.vx = ClampF(pr.vx, -2.4f, 2.4f);
            pr.vy = ClampF(pr.vy, -2.2f, 1.8f);
            pr.vz = ClampF(pr.vz, -1.0f, 1.0f);
            pr.resting = false;
            m_needSaveAfterSettle = true;
            m_overlayDirty = true;
        }
        return 0;
    }

    case WM_CAPTURECHANGED:
        if (m_isDragging && m_dragIndex >= 0)
        {
            if (m_dragKind == DragKind::Globe && m_dragIndex < static_cast<int>(m_items.size()))
            {
                auto& d = m_items[m_dragIndex];
                if (d.shelfRow == 4) { d.vx = d.vy = d.vz = 0.0f; d.resting = true; }
                else d.resting = false;
                m_needSaveAfterSettle = true;
            }
            else if (m_dragKind == DragKind::Box && m_dragIndex < static_cast<int>(m_boxes.size()))
            {
                m_boxes[m_dragIndex].resting = false;
                m_needSaveAfterSettle = true;
            }
            else if (m_dragKind == DragKind::Prop && m_dragIndex < static_cast<int>(m_props.size()))
            {
                m_props[m_dragIndex].resting = false;
                m_needSaveAfterSettle = true;
            }
        }
        m_dragKind = DragKind::None;
        m_dragIndex = -1;
        m_isDragging = false;
        return 0;

    case WM_LBUTTONDBLCLK:
    {
        int x = static_cast<short>(LOWORD(lParam));
        int y = static_cast<short>(HIWORD(lParam));

        if (m_openBoxIndex >= 0)
        {
            bool hitClose = false, inside = false;
            int pIdx = HitTestPanelItem(x, y, hitClose, inside);
            if (pIdx >= 0)
            {
                LaunchItem(pIdx);
                m_openBoxIndex = -1;
                m_hoverPanelItem = -1;
                m_overlayDirty = true;
                m_gpuStatesDirty = true;
                return 0;
            }
        }

        int gIdx = HitTestGlobe(x, y);
        if (gIdx >= 0)
            LaunchItem(gIdx);
        return 0;
    }

    case WM_WINDOWPOSCHANGING:
    {
        auto* wp = reinterpret_cast<WINDOWPOS*>(lParam);
        if (wp && m_desktopTopHwnd && IsWindow(m_desktopTopHwnd))
        {
            HWND above = GetWindow(m_desktopTopHwnd, GW_HWNDPREV);
            if (above && above != hwnd)
                wp->hwndInsertAfter = above;
            else if (!above)
                wp->hwndInsertAfter = HWND_TOP;
        }
        return 0;
    }

    case WM_SETCURSOR:
        if (m_isDragging)
        {
            SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
            return TRUE;
        }
        if (m_hoverBox >= 0 || m_hoverGlobe >= 0 || m_hoverProp >= 0 || m_hoverPanelItem >= 0)
        {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
