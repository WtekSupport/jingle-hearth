#include "snow_globes.h"
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <objbase.h>
#include <gdiplus.h>
#include <cmath>
#include <algorithm>
#include <cwchar>
#include <fstream>
#include <unordered_map>

#pragma comment(lib, "gdiplus.lib")

namespace
{
    SnowGlobeIcons* g_instance = nullptr;

    // Exact physical 3D shelf surface bounds (matching lowered mantelpiece in shaders/scene.hlsl)
    constexpr float kMantelY     = 1.442f;
    constexpr float kMantelXMin  = -1.50f;
    constexpr float kMantelXMax  =  1.50f;
    constexpr float kMantelZMin  =  0.27f;
    constexpr float kMantelZMax  =  0.50f;

    // Widened & deepened stone hearth tabletop (comfortably holds 80-90+ icons in staggered rows!)
    constexpr float kHearthY     = 0.022f;
    constexpr float kHearthXMin  = -2.02f;
    constexpr float kHearthXMax  =  2.02f;
    constexpr float kHearthZMin  =  0.56f; // clear of firebox grate & clock back
    constexpr float kHearthZMax  =  1.22f;

    // Two side wall shelves (left above antique clock, right beside Christmas tree)
    constexpr float kSideShelfY  = 0.822f;
    constexpr float kSideZMin    = 0.22f;
    constexpr float kSideZMax    = 0.47f;
    constexpr float kLeftXMin    = -2.04f;
    constexpr float kLeftXMax    = -1.04f;
    constexpr float kRightXMin   =  1.04f;
    constexpr float kRightXMax   =  1.74f;

    // Christmas tree hanging ornament canopy on the right (z = 0.68 sits cleanly in front of pine boughs!)
    // At z = 0.68 on 16:9, the visible pine boughs span x in [1.18, 1.92], y in [0.16, 1.96]
    constexpr float kTreeXMin    = 1.18f;
    constexpr float kTreeXMax    = 2.15f;
    constexpr float kTreeYMin    = 0.16f;
    constexpr float kTreeYMax    = 1.98f;
    constexpr float kTreeZ       = 0.68f;

    constexpr float kGravity     = -7.2f;

    bool IsInTreeZone(float x, float y)
    {
        if (x < 1.16f || x > 2.40f || y < 0.14f || y > 2.08f)
            return false;
        // Leave the left part of the right wall shelf free for standing globes
        if (x < 1.36f && y >= 0.78f && y <= 0.98f)
            return false;
        return true;
    }

    float ClampF(float v, float lo, float hi)
    {
        return (v < lo) ? lo : (v > hi ? hi : v);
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

    std::wstring GetLayoutFilePath()
    {
        wchar_t appData[MAX_PATH]{};
        if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, appData)))
        {
            std::wstring dir = std::wstring(appData) + L"\\FireplaceWallpaper";
            CreateDirectoryW(dir.c_str(), nullptr);
            return dir + L"\\globes_layout.txt";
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

void SnowGlobeIcons::HideOriginalIcons()
{
    m_desktopListView = FindDesktopListView();
    m_desktopTopHwnd = FindDesktopTopWindow();
    if (m_desktopListView && !m_hidOriginal)
    {
        m_wasListViewVisible = IsWindowVisible(m_desktopListView) != FALSE;
        ShowWindow(m_desktopListView, SW_HIDE);
        m_hidOriginal = true;
    }
}

void SnowGlobeIcons::RestoreOriginalIcons()
{
    if (m_hidOriginal)
    {
        if (!m_desktopListView || !IsWindow(m_desktopListView))
            m_desktopListView = FindDesktopListView();
        if (m_desktopListView && m_wasListViewVisible)
            ShowWindow(m_desktopListView, SW_SHOW);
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
        if (m_renderer)
            m_renderer->ClearSnowGlobes();
        if (m_hwnd)
            ShowWindow(m_hwnd, SW_HIDE);
        RestoreOriginalIcons();
    }
}

void SnowGlobeIcons::ClearItems()
{
    for (auto& it : m_items)
    {
        if (it.pidl) { CoTaskMemFree(it.pidl); it.pidl = nullptr; }
        if (it.icon) { DestroyIcon(it.icon); it.icon = nullptr; }
    }
    m_items.clear();
    m_gpuItems.clear();
    m_iconAtlasRGBA.clear();
    m_iconCount = 0;
    m_hoverIndex = -1;
    m_selectedIndex = -1;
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

void SnowGlobeIcons::ApplyDefaultShelfLayout()
{
    const size_t n = m_items.size();
    if (n == 0) return;

    // Priority: clean SINGLE row on the upper mantelpiece (up to 14 icons);
    // excess icons are automatically hung on the Christmas tree as baubles, plus side shelves & wide hearth tabletop!
    size_t topCount   = std::min<size_t>(14, (n <= 14) ? n : std::max<size_t>(6, std::min<size_t>(14, n / 3)));
    size_t rem        = n - topCount;
    size_t leftCount  = (rem >= 6)  ? std::min<size_t>(18, std::max<size_t>(2, rem / 6)) : 0;
    size_t rightCount = (rem >= 10) ? std::min<size_t>(12, std::max<size_t>(2, rem / 8)) : 0;
    rem -= (leftCount + rightCount);

    // Hang excess icons directly onto the Christmas tree as swaying glass baubles!
    size_t treeCount  = (rem >= 6)  ? std::min<size_t>(28, std::max<size_t>(4, (rem * 35) / 100)) : 0;
    size_t botCount   = rem - treeCount;

    auto layoutSurface = [&](size_t startIdx, size_t count, float shelfY, float xMin, float xMax, float zBack, float zFront, int shelfRow, size_t maxSingleRow, size_t maxDepthRows)
    {
        if (count == 0) return;

        float spanX = xMax - xMin;
        size_t depthRows = (count + maxSingleRow - 1) / maxSingleRow;
        depthRows = std::max<size_t>(1, std::min<size_t>(maxDepthRows, depthRows));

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

            // Stagger alternating rows so every back-row globe peeks cleanly between front-row globes!
            float pad = r * 1.15f;
            float stagger = (depthRows > 1) ? (slotW * 0.24f) : 0.0f;
            float rowMin = xMin + pad + ((row % 2 == 1) ? stagger : 0.0f);
            float rowMax = xMax - pad - ((row % 2 == 0) ? stagger : 0.0f);
            if (rowMax < rowMin) { rowMin = xMin + pad; rowMax = xMax - pad; }

            float t = (colsInRow <= 1) ? 0.5f : static_cast<float>(col) / static_cast<float>(colsInRow - 1);
            float wx = (colsInRow <= 1) ? (0.5f * (rowMin + rowMax)) : (rowMin + t * (rowMax - rowMin));

            auto& item = m_items[startIdx + i];
            item.wx = wx;
            item.wy = shelfY;
            item.wz = wz;
            item.vx = item.vy = item.vz = 0.0f;
            item.swayAngle = item.swayVel = 0.0f;
            item.resting = true;
            item.worldRadius = r;
            item.shelfRow = shelfRow;
        }
    };

    auto layoutTreeOrnaments = [&](size_t startIdx, size_t count)
    {
        if (count == 0) return;
        // Arrange neatly across the visible Christmas tree pine boughs (4-5 tiers)
        size_t cols = (count <= 8) ? 2 : ((count <= 18) ? 3 : 4);
        size_t rows = (count + cols - 1) / cols;
        float r = (count <= 12) ? 0.056f : ((count <= 20) ? 0.048f : 0.042f);

        for (size_t i = 0; i < count; ++i)
        {
            size_t row = i / cols;
            size_t col = i % cols;
            size_t colsInRow = (row + 1 == rows) ? (count - row * cols) : cols;

            float ty = (rows <= 1) ? 1.15f : (1.76f - static_cast<float>(row) / static_cast<float>(rows - 1) * 1.42f);
            // Taper slightly wider toward lower tree branches
            float leftEdge  = 1.38f - (1.76f - ty) * 0.08f;
            float rightEdge = 1.84f;
            float stagger   = (row % 2 == 1) ? 0.06f : 0.0f;
            float tx = (colsInRow <= 1)
                ? (0.5f * (leftEdge + rightEdge))
                : (leftEdge + stagger + static_cast<float>(col) / static_cast<float>(colsInRow - 1) * (rightEdge - leftEdge - stagger));

            auto& item = m_items[startIdx + i];
            item.wx = ClampF(tx, kTreeXMin + 0.06f, 1.86f);
            item.wy = ClampF(ty, kTreeYMin + 0.08f, kTreeYMax - 0.08f);
            item.wz = kTreeZ;
            item.vx = item.vy = item.vz = 0.0f;
            item.swayAngle = item.swayVel = 0.0f;
            item.resting = true;
            item.worldRadius = r;
            item.shelfRow = 4;
        }
    };

    size_t idx = 0;
    layoutSurface(idx, topCount,   kMantelY,    kMantelXMin, kMantelXMax, 0.34f, 0.46f, 0, 14, 1); idx += topCount;
    layoutSurface(idx, botCount,   kHearthY,    kHearthXMin, kHearthXMax, 0.58f, 1.18f, 1, 22, 4); idx += botCount;
    layoutSurface(idx, leftCount,  kSideShelfY, kLeftXMin,   kLeftXMax,   0.25f, 0.44f, 2, 7,  3); idx += leftCount;
    layoutSurface(idx, rightCount, kSideShelfY, kRightXMin,  kRightXMax,  0.25f, 0.44f, 3, 5,  3); idx += rightCount;
    layoutTreeOrnaments(idx, treeCount);
}

void SnowGlobeIcons::LoadSavedLayout()
{
    std::wstring path = GetLayoutFilePath();
    if (path.empty()) return;

    std::wifstream in(path);
    if (!in.is_open()) return;

    struct SavedPos { float x, y, z; int row; };
    std::unordered_map<std::wstring, SavedPos> saved;
    std::wstring line;
    while (std::getline(in, line))
    {
        if (line.empty()) continue;
        size_t tab = line.find(L'\t');
        if (tab == std::wstring::npos) continue;
        std::wstring name = line.substr(0, tab);
        SavedPos sp{};
        if (swscanf_s(line.c_str() + tab + 1, L"%f %f %f %d", &sp.x, &sp.y, &sp.z, &sp.row) == 4)
        {
            saved[name] = sp;
        }
    }

    for (auto& it : m_items)
    {
        auto f = saved.find(it.name);
        if (f != saved.end())
        {
            const auto& sp = f->second;
            if (sp.row == 0)
            {
                it.wx = ClampF(sp.x, kMantelXMin + it.worldRadius, kMantelXMax - it.worldRadius);
                it.wy = kMantelY;
                it.wz = ClampF(sp.z, kMantelZMin, kMantelZMax);
                it.shelfRow = 0;
            }
            else if (sp.row == 2)
            {
                it.wx = ClampF(sp.x, kLeftXMin + it.worldRadius, kLeftXMax - it.worldRadius);
                it.wy = kSideShelfY;
                it.wz = ClampF(sp.z, kSideZMin, kSideZMax);
                it.shelfRow = 2;
            }
            else if (sp.row == 3)
            {
                it.wx = ClampF(sp.x, kRightXMin + it.worldRadius, kRightXMax - it.worldRadius);
                it.wy = kSideShelfY;
                it.wz = ClampF(sp.z, kSideZMin, kSideZMax);
                it.shelfRow = 3;
            }
            else if (sp.row == 4)
            {
                it.wx = ClampF(sp.x, kTreeXMin, kTreeXMax);
                it.wy = ClampF(sp.y, kTreeYMin, kTreeYMax);
                it.wz = kTreeZ;
                it.shelfRow = 4;
            }
            else
            {
                it.wx = ClampF(sp.x, kHearthXMin + it.worldRadius, kHearthXMax - it.worldRadius);
                it.wy = kHearthY;
                it.wz = ClampF(sp.z, kHearthZMin, kHearthZMax);
                it.shelfRow = 1;
            }
            it.vx = it.vy = it.vz = 0.0f;
            it.resting = true;
        }
    }
}

void SnowGlobeIcons::SaveLayout() const
{
    std::wstring path = GetLayoutFilePath();
    if (path.empty()) return;

    std::wofstream out(path, std::ios::trunc);
    if (!out.is_open()) return;

    for (const auto& it : m_items)
    {
        if (!it.resting) continue;
        out << it.name << L'\t' << it.wx << L' ' << it.wy << L' ' << it.wz << L' ' << it.shelfRow << L'\n';
    }
}

void SnowGlobeIcons::UpdateProjections()
{
    for (auto& it : m_items)
    {
        bool isOrn = (it.shelfRow == 4);
        float sphereX = it.wx + (isOrn ? std::sin(it.swayAngle) * it.worldRadius * 0.35f : 0.0f);
        float sphereY = isOrn ? it.wy : (it.wy + it.worldRadius * 1.26f);
        float camZ = 3.0f;
        ProjectWorldToScreen(sphereX, sphereY, it.wz, it.screenCx, it.screenCy, &camZ);
        float baseX = 0.0f;
        ProjectWorldToScreen(it.wx, it.wy, it.wz, baseX, it.screenBaseY);
        it.screenRadius = std::max(14.0f, (it.worldRadius / (std::max(0.2f, camZ) * 0.42f)) * (0.5f * static_cast<float>(m_height)));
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
    m_gpuItems.resize(m_iconCount);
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
    m_gpuItems.resize(m_items.size());
    for (size_t i = 0; i < m_items.size(); ++i)
    {
        const auto& it = m_items[i];
        auto& g = m_gpuItems[i];
        g.basePos[0] = it.wx;
        g.basePos[1] = it.wy;
        g.basePos[2] = it.wz;
        g.radius = it.worldRadius;
        g.iconIndex = it.iconIndex;
        g.seed = static_cast<float>(it.seed & 0xFFFFu) / 65535.0f;
        g.hoverAmt = ClampF(std::max(it.hoverAmt, it.shakeEnergy), 0.0f, 1.5f);
        g.selectAmt = it.selectAmt;
        g.ornamentAmt = (it.shelfRow == 4) ? 1.0f : 0.0f;
        g.swayAngle = it.swayAngle;
        g.pad0 = 0.0f;
        g.pad1 = 0.0f;
    }

    // Sort GPU draw list back-to-front by Z without touching m_items indices!
    std::stable_sort(m_gpuItems.begin(), m_gpuItems.end(), [](const SnowGlobeRenderItem& a, const SnowGlobeRenderItem& b) {
        return a.basePos[2] < b.basePos[2];
    });

    if (m_renderer && m_enabled && !m_gpuItems.empty())
        m_renderer->UpdateSnowGlobeStates(m_gpuItems);
}

void SnowGlobeIcons::SyncToRenderer()
{
    if (!m_renderer) return;
    if (!m_enabled || m_items.empty())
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

    // 1. Active dragged globe follows mouse via spring-damper physics
    if (m_isDragging && m_dragIndex >= 0 && m_dragIndex < static_cast<int>(m_items.size()))
    {
        auto& d = m_items[m_dragIndex];
        d.resting = false;
        allResting = false;

        float ro[3], rd[3];
        ScreenToWorldRay(m_dragCurPt.x, m_dragCurPt.y, ro, rd);

        // Intersect mouse ray with vertical plane z = m_dragPlaneZ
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

        // Also check ray intersection at the Christmas tree canopy plane (z = kTreeZ)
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

        targetX = ClampF(targetX, -2.12f, 2.18f);
        targetY = ClampF(targetY, kHearthY + 0.02f, 2.05f);

        if (overTree)
            d.shelfRow = 4;
        else if (d.shelfRow == 4)
            d.shelfRow = 1; // morph back into standing snow globe when pulled off the tree

        // Responsive spring-damper velocity so tossing & shaking feel physically weighted
        float kSpring = 26.0f;
        float kDamp   = 0.72f;
        d.vx = d.vx * kDamp + (targetX - d.wx) * kSpring * (1.0f - kDamp);
        d.vy = d.vy * kDamp + (targetY - d.wy) * kSpring * (1.0f - kDamp);
        d.vz = d.vz * kDamp + (m_dragPlaneZ - d.wz) * kSpring * (1.0f - kDamp);

        d.wx += d.vx * subDt;
        d.wy += d.vy * subDt;
        d.wz += d.vz * subDt;

        if (overTree)
            d.swayAngle = ClampF(-d.vx * 0.22f, -0.45f, 0.45f);
        else
            d.swayAngle *= 0.85f;

        float speed = std::sqrt(d.vx*d.vx + d.vy*d.vy + d.vz*d.vz);
        d.shakeEnergy = std::min(1.4f, std::max(d.shakeEnergy, speed * 0.45f));
        anyMoved = true;
    }

    // 2. Gravity, trajectory & landing ONLY on physical surfaces (4 shelves + Christmas tree!)
    auto clampOnShelf = [](GlobeItem& g) {
        if (g.shelfRow == 0)
        {
            g.wx = ClampF(g.wx, kMantelXMin + g.worldRadius, kMantelXMax - g.worldRadius);
            g.wz = ClampF(g.wz, kMantelZMin, kMantelZMax);
        }
        else if (g.shelfRow == 2)
        {
            g.wx = ClampF(g.wx, kLeftXMin + g.worldRadius, kLeftXMax - g.worldRadius);
            g.wz = ClampF(g.wz, kSideZMin, kSideZMax);
        }
        else if (g.shelfRow == 3)
        {
            g.wx = ClampF(g.wx, kRightXMin + g.worldRadius, kRightXMax - g.worldRadius);
            g.wz = ClampF(g.wz, kSideZMin, kSideZMax);
        }
        else if (g.shelfRow == 4)
        {
            g.wx = ClampF(g.wx, kTreeXMin, kTreeXMax);
            g.wy = ClampF(g.wy, kTreeYMin, kTreeYMax);
            g.wz = kTreeZ;
        }
        else
        {
            g.wx = ClampF(g.wx, kHearthXMin + g.worldRadius, kHearthXMax - g.worldRadius);
            g.wz = ClampF(g.wz, kHearthZMin, kHearthZMax);
        }
    };

    for (size_t i = 0; i < m_items.size(); ++i)
    {
        if (m_isDragging && static_cast<int>(i) == m_dragIndex)
            continue;

        auto& it = m_items[i];

        // Hanging Christmas tree ornament: damped harmonic pendulum sway!
        if (it.shelfRow == 4 && it.resting)
        {
            float ambientTarget = std::sin(sTreeClock * 1.15f + static_cast<float>(it.seed & 0xFFu) * 0.13f) * 0.045f;
            float accel = -14.0f * (it.swayAngle - ambientTarget) - 2.6f * it.swayVel;
            it.swayVel += accel * subDt;
            it.swayAngle = ClampF(it.swayAngle + it.swayVel * subDt, -0.55f, 0.55f);
            m_gpuStatesDirty = true;
            continue;
        }

        if (!it.resting)
        {
            allResting = false;
            float prevY = it.wy;

            // Gravity + air drag
            it.vy += kGravity * subDt;
            float drag = std::exp(-1.4f * subDt);
            it.vx *= drag;
            it.vz *= drag;

            // If falling below side-shelf height, gently guide into hearth zone so it never falls into the fire
            if (it.wy < kSideShelfY - 0.06f)
            {
                float targetZ = ClampF(it.wz, kHearthZMin + 0.04f, kHearthZMax - 0.04f);
                it.vz += (targetZ - it.wz) * 9.0f * subDt;
                float targetX = ClampF(it.wx, kHearthXMin + it.worldRadius, kHearthXMax - it.worldRadius);
                it.vx += (targetX - it.wx) * 5.0f * subDt;
            }

            it.wx += it.vx * subDt;
            it.wy += it.vy * subDt;
            it.wz += it.vz * subDt;

            auto landOnShelf = [&](float shelfY, float xMin, float xMax, float zMin, float zMax, int rowId, float bounceCoef) {
                it.wy = shelfY;
                it.wx = ClampF(it.wx, xMin + it.worldRadius, xMax - it.worldRadius);
                it.wz = ClampF(it.wz, zMin, zMax);
                it.shelfRow = rowId;

                float impact = std::abs(it.vy);
                if (impact > 0.24f)
                {
                    it.vy = impact * bounceCoef;
                    it.vx *= 0.62f;
                    it.vz *= 0.62f;
                    it.shakeEnergy = std::min(1.4f, it.shakeEnergy + impact * 0.38f);
                }
                else
                {
                    it.vy = 0.0f;
                    it.vx *= 0.55f;
                    it.vz *= 0.55f;
                    if (std::abs(it.vx) < 0.03f && std::abs(it.vz) < 0.03f)
                    {
                        it.vx = it.vz = 0.0f;
                        it.resting = true;
                    }
                }
            };

            bool overMantel = (it.wx >= kMantelXMin + it.worldRadius * 0.5f && it.wx <= kMantelXMax - it.worldRadius * 0.5f &&
                               it.wz >= kMantelZMin - 0.14f && it.wz <= kMantelZMax + 0.14f);
            bool overLeft   = (it.wx >= kLeftXMin + it.worldRadius * 0.4f && it.wx <= kLeftXMax - it.worldRadius * 0.4f &&
                               it.wz >= kSideZMin - 0.16f && it.wz <= kSideZMax + 0.16f);
            bool overRight  = (it.wx >= kRightXMin + it.worldRadius * 0.4f && it.wx <= kRightXMax - it.worldRadius * 0.4f &&
                               it.wz >= kSideZMin - 0.16f && it.wz <= kSideZMax + 0.16f);

            if (overMantel && prevY >= kMantelY - 0.02f && it.wy <= kMantelY && it.vy <= 0.0f)
            {
                landOnShelf(kMantelY, kMantelXMin, kMantelXMax, kMantelZMin, kMantelZMax, 0, 0.34f);
            }
            else if (overLeft && prevY >= kSideShelfY - 0.02f && it.wy <= kSideShelfY && it.vy <= 0.0f)
            {
                landOnShelf(kSideShelfY, kLeftXMin, kLeftXMax, kSideZMin, kSideZMax, 2, 0.33f);
            }
            else if (overRight && prevY >= kSideShelfY - 0.02f && it.wy <= kSideShelfY && it.vy <= 0.0f)
            {
                landOnShelf(kSideShelfY, kRightXMin, kRightXMax, kSideZMin, kSideZMax, 3, 0.33f);
            }
            else if (it.wy <= kHearthY)
            {
                landOnShelf(kHearthY, kHearthXMin, kHearthXMax, kHearthZMin, kHearthZMax, 1, 0.30f);
            }

            anyMoved = true;
        }
        else if (std::abs(it.vx) > 0.005f || std::abs(it.vz) > 0.005f)
        {
            allResting = false;
            it.wx += it.vx * subDt;
            it.wz += it.vz * subDt;
            float fric = std::exp(-9.0f * subDt);
            it.vx *= fric;
            it.vz *= fric;
            clampOnShelf(it);
            if (std::abs(it.vx) < 0.008f && std::abs(it.vz) < 0.008f)
                it.vx = it.vz = 0.0f;
            anyMoved = true;
        }
    }

    // 3. Elastic Globe-to-Globe collisions (on shelves in XZ, and on Christmas tree in XY!)
    for (size_t i = 0; i < m_items.size(); ++i)
    {
        for (size_t j = i + 1; j < m_items.size(); ++j)
        {
            auto& a = m_items[i];
            auto& b = m_items[j];
            bool aDrag = (m_isDragging && static_cast<int>(i) == m_dragIndex);
            bool bDrag = (m_isDragging && static_cast<int>(j) == m_dragIndex);

            if (a.shelfRow == 4 && b.shelfRow == 4)
            {
                // Hanging tree ornaments separate neatly in XY so they never overlap on the tree
                float dx = b.wx - a.wx;
                float dy = b.wy - a.wy;
                float minDist = (a.worldRadius + b.worldRadius) * 2.05f;
                float d2 = dx * dx + dy * dy;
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
                    if (a.resting) clampOnShelf(a);
                    if (b.resting) clampOnShelf(b);
                    anyMoved = true;
                }
                continue;
            }

            if (std::abs(a.wy - b.wy) > (a.worldRadius + b.worldRadius) * 1.4f)
                continue;

            float dx = b.wx - a.wx;
            float dz = b.wz - a.wz;
            float minDist = (a.worldRadius + b.worldRadius) * 1.92f;
            float d2 = dx * dx + dz * dz;
            if (d2 < minDist * minDist)
            {
                float d = std::sqrt(std::max(d2, 1e-6f));
                float nx = (d > 1e-4f) ? (dx / d) : 1.0f;
                float nz = (d > 1e-4f) ? (dz / d) : 0.0f;
                float overlap = minDist - d;

                float wA = aDrag ? 0.0f : (bDrag ? 1.0f : 0.5f);
                float wB = bDrag ? 0.0f : (aDrag ? 1.0f : 0.5f);

                a.wx -= nx * overlap * wA;
                a.wz -= nz * overlap * wA;
                b.wx += nx * overlap * wB;
                b.wz += nz * overlap * wB;

                float impulse = std::min(0.6f, overlap * 5.0f);
                a.vx -= nx * impulse * wA;
                a.vz -= nz * impulse * wA;
                b.vx += nx * impulse * wB;
                b.vz += nz * impulse * wB;

                if (a.resting) clampOnShelf(a);
                if (b.resting) clampOnShelf(b);
                anyMoved = true;
            }
        }
    }

    if (anyMoved)
    {
        UpdateProjections();
        m_gpuStatesDirty = true;
        if (allResting)
            m_overlayDirty = true;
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
    if (!m_enabled || !m_hwnd || m_items.empty())
        return;

    m_zOrderAccum += dt;
    if (m_zOrderAccum >= 0.75f)
    {
        m_zOrderAccum = 0.0f;
        KeepAboveDesktop();
    }

    StepPhysics(dt);

    // Smoothly animate hover, selection & shake swirl in 3D GPU shader
    bool anyChanged = false;
    float lerpStep = std::min(1.0f, dt * 12.0f);
    for (size_t i = 0; i < m_items.size(); ++i)
    {
        float targetHover = (static_cast<int>(i) == m_hoverIndex || (m_isDragging && static_cast<int>(i) == m_dragIndex)) ? 1.0f : 0.0f;
        float targetSel   = (static_cast<int>(i) == m_selectedIndex) ? 1.0f : 0.0f;
        if (std::abs(m_items[i].hoverAmt - targetHover) > 0.004f)
        {
            m_items[i].hoverAmt += (targetHover - m_items[i].hoverAmt) * lerpStep;
            anyChanged = true;
        }
        if (std::abs(m_items[i].selectAmt - targetSel) > 0.004f)
        {
            m_items[i].selectAmt += (targetSel - m_items[i].selectAmt) * lerpStep;
            anyChanged = true;
        }
        if (m_items[i].shakeEnergy > 0.005f)
        {
            m_items[i].shakeEnergy *= std::exp(-2.2f * dt);
            anyChanged = true;
        }
        else
        {
            m_items[i].shakeEnergy = 0.0f;
        }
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

void SnowGlobeIcons::RenderHitAndTooltipOverlay()
{
    if (!m_hwnd || !m_gdipToken) return;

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
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));

        // 1. Nearly invisible alpha=1 hit-test masks over each 3D globe
        Gdiplus::SolidBrush hitBrush(Gdiplus::Color(1, 0, 0, 0));
        for (const auto& it : m_items)
        {
            float r = it.screenRadius * 1.18f;
            g.FillEllipse(&hitBrush, it.screenCx - r, it.screenCy - r, r * 2.0f, r * 2.35f);
        }

        // 2. Floating dark-glass nameplate tooltip ONLY for hovered/selected 3D globe (hidden while dragging)
        int labelIdx = m_isDragging ? -1 : ((m_hoverIndex >= 0) ? m_hoverIndex : m_selectedIndex);
        if (labelIdx >= 0 && labelIdx < static_cast<int>(m_items.size()))
        {
            const auto& it = m_items[labelIdx];
            Gdiplus::FontFamily fontFam(L"Segoe UI");
            float labelFontSize = std::max(11.0f, 13.0f * (static_cast<float>(m_height) / 1080.0f));
            Gdiplus::Font labelFont(&fontFam, labelFontSize, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::StringFormat sf;
            sf.SetAlignment(Gdiplus::StringAlignmentCenter);
            sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

            Gdiplus::RectF measure;
            g.MeasureString(it.name.c_str(), -1, &labelFont, Gdiplus::PointF(0, 0), &measure);
            float padX = 12.0f;
            float padY = 5.0f;
            float lw = std::min(static_cast<float>(m_width) - 24.0f, measure.Width + padX * 2.0f);
            float lh = measure.Height + padY * 2.0f;
            float lx = ClampF(it.screenCx - lw * 0.5f, 10.0f, static_cast<float>(m_width) - lw - 10.0f);
            float ly = (it.shelfRow == 0) ? (it.screenBaseY + 10.0f) : (it.screenCy - it.screenRadius - lh - 12.0f);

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
            Gdiplus::RectF txtRect(lx + padX * 0.5f, ly, lw - padX, lh);
            g.DrawString(it.name.c_str(), -1, &labelFont, txtRect, &sf, &txtBrush);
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

int SnowGlobeIcons::HitTest(int x, int y) const
{
    int best = -1;
    float bestScore = -1e9f;
    for (int i = 0; i < static_cast<int>(m_items.size()); ++i)
    {
        const auto& it = m_items[i];
        float dx = static_cast<float>(x) - it.screenCx;
        float dy = static_cast<float>(y) - it.screenCy;
        float r = it.screenRadius * 1.15f;
        float dist2 = dx * dx + dy * dy;
        bool hitSphere = (dist2 <= r * r);
        bool hitPed    = (it.shelfRow != 4 && std::abs(dx) <= r * 0.80f && y >= it.screenCy && y <= it.screenBaseY + 6.0f);
        if (hitSphere || hitPed)
        {
            // Prefer closer cursor center hit, with Z-depth tie-breaker so even 150 densely packed back-row globes are easily reachable!
            float normDist = std::sqrt(dist2) / std::max(1.0f, r);
            float score = it.wz * 0.45f - normDist * 1.15f;
            if (score > bestScore)
            {
                bestScore = score;
                best = i;
            }
        }
    }
    return best;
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
    ApplyDefaultShelfLayout();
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

    ApplyDefaultShelfLayout();
    UpdateProjections();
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

        if (m_dragIndex >= 0 && (wParam & MK_LBUTTON))
        {
            m_dragCurPt.x = x;
            m_dragCurPt.y = y;
            if (!m_isDragging)
            {
                int dx = x - m_dragStartPt.x;
                int dy = y - m_dragStartPt.y;
                if (dx * dx + dy * dy >= 25) // 5px threshold before drag starts
                {
                    m_isDragging = true;
                    m_overlayDirty = true;
                    m_gpuStatesDirty = true;
                }
            }
            return 0;
        }

        int idx = HitTest(x, y);
        if (idx != m_hoverIndex)
        {
            m_hoverIndex = idx;
            m_overlayDirty = true;
            m_gpuStatesDirty = true;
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
        if (!m_isDragging && m_hoverIndex != -1)
        {
            m_hoverIndex = -1;
            m_overlayDirty = true;
            m_gpuStatesDirty = true;
        }
        return 0;

    case WM_LBUTTONDOWN:
    {
        int x = static_cast<short>(LOWORD(lParam));
        int y = static_cast<short>(HIWORD(lParam));
        int idx = HitTest(x, y);
        if (idx != m_selectedIndex)
        {
            m_selectedIndex = idx;
            m_overlayDirty = true;
            m_gpuStatesDirty = true;
        }
        if (idx >= 0)
        {
            m_dragIndex = idx;
            m_isDragging = false;
            m_dragStartPt.x = m_dragCurPt.x = x;
            m_dragStartPt.y = m_dragCurPt.y = y;
            m_dragPlaneZ = m_items[idx].wz;
            SetCapture(hwnd);
        }
        return 0;
    }

    case WM_LBUTTONUP:
    {
        m_dragCurPt.x = static_cast<short>(LOWORD(lParam));
        m_dragCurPt.y = static_cast<short>(HIWORD(lParam));

        int idx = m_dragIndex;
        bool wasDragging = m_isDragging;
        m_isDragging = false;
        m_dragIndex = -1;

        if (GetCapture() == hwnd)
            ReleaseCapture();

        if (wasDragging && idx >= 0 && idx < static_cast<int>(m_items.size()))
        {
            auto& d = m_items[idx];

            // If it already morphed into a tree ornament OR cursor is over the tree, hang it on the tree!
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
        return 0;
    }

    case WM_CAPTURECHANGED:
        if (m_isDragging && m_dragIndex >= 0 && m_dragIndex < static_cast<int>(m_items.size()))
        {
            auto& d = m_items[m_dragIndex];
            if (d.shelfRow == 4)
            {
                d.vx = d.vy = d.vz = 0.0f;
                d.resting = true;
            }
            else
            {
                d.resting = false;
            }
            m_needSaveAfterSettle = true;
        }
        m_isDragging = false;
        m_dragIndex = -1;
        return 0;

    case WM_LBUTTONDBLCLK:
    {
        int x = static_cast<short>(LOWORD(lParam));
        int y = static_cast<short>(HIWORD(lParam));
        int idx = HitTest(x, y);
        if (idx >= 0)
            LaunchItem(idx);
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
        if (m_hoverIndex >= 0)
        {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
