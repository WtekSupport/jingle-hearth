#pragma once
#include <windows.h>
#include <shlobj.h>
#include <vector>
#include <string>
#include <cstdint>
#include "renderer.h"

struct GlobeItem
{
    std::wstring name;
    LPITEMIDLIST pidl = nullptr;   // Absolute PIDL relative to Desktop (owned)
    HICON icon = nullptr;          // Shell icon handle (owned)

    // True 3D world-space placement on physical shelf surfaces
    float wx = 0.0f;
    float wy = 0.0f;               // Exact shelf top Y (1.562 mantel, 0.022 hearth)
    float wz = 0.0f;               // Depth on shelf
    float vx = 0.0f;               // 3D velocity (m/s)
    float vy = 0.0f;
    float vz = 0.0f;
    bool  resting = true;
    float worldRadius = 0.060f;
    int   shelfRow = 0;            // 0 = mantel (top), 1 = hearth (bottom)
    unsigned int seed = 0;
    UINT  iconIndex = 0;

    // Projected 2D screen hit-test circle
    float screenCx = 0.0f;
    float screenCy = 0.0f;
    float screenRadius = 28.0f;
    float screenBaseY = 0.0f;

    // Smooth animation states
    float hoverAmt = 0.0f;
    float selectAmt = 0.0f;
    float shakeEnergy = 0.0f;      // Swirls snow faster when dragged/bounced
    float swayAngle = 0.0f;        // Pendulum sway when hanging on tree
    float swayVel = 0.0f;
};

class SnowGlobeIcons
{
public:
    SnowGlobeIcons();
    ~SnowGlobeIcons();

    bool Initialize(HINSTANCE hInst, const RECT& primaryMonitorRect, FireplaceRenderer* renderer);
    void Shutdown();

    void SetEnabled(bool enabled);
    bool IsEnabled() const { return m_enabled; }

    void RefreshIcons();
    void ResetLayout();
    void UpdateLayout(const RECT& primaryMonitorRect);
    void SyncToRenderer();
    void Tick(float dt);

private:
    static LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HWND FindDesktopListView();
    HWND FindDesktopTopWindow() const;
    void HideOriginalIcons();
    void RestoreOriginalIcons();

    void ClearItems();
    void EnumerateDesktopItems();
    void ApplyDefaultShelfLayout();
    void LoadSavedLayout();
    void SaveLayout() const;
    void BuildGPUData();
    void RefreshGPUOrderAndUpload();
    void UpdateProjections();
    void StepPhysics(float dt);
    void RenderHitAndTooltipOverlay();
    int  HitTest(int x, int y) const;
    void LaunchItem(int index);
    void KeepAboveDesktop();

    void GetCameraBasis(float camPos[3], float camRight[3], float camUp[3], float camFwd[3], float& aspect) const;
    bool ProjectWorldToScreen(float wx, float wy, float wz, float& outX, float& outY, float* outZ = nullptr) const;
    void ScreenToWorldRay(int sx, int sy, float ro[3], float rd[3]) const;

    HINSTANCE m_hInst = nullptr;
    FireplaceRenderer* m_renderer = nullptr;
    HWND m_hwnd = nullptr;
    HWND m_desktopListView = nullptr;
    HWND m_desktopTopHwnd = nullptr;
    bool m_hidOriginal = false;
    bool m_wasListViewVisible = true;
    bool m_enabled = true;
    bool m_comInit = false;
    ULONG_PTR m_gdipToken = 0;

    RECT m_monitorRect{};
    int m_width = 1920;
    int m_height = 1080;

    std::vector<GlobeItem> m_items;
    std::vector<SnowGlobeRenderItem> m_gpuItems;
    std::vector<uint8_t> m_iconAtlasRGBA;
    UINT m_iconSize = 64;
    UINT m_iconCount = 0;

    int   m_hoverIndex = -1;
    int   m_selectedIndex = -1;
    int   m_dragIndex = -1;
    bool  m_isDragging = false;
    POINT m_dragStartPt{};
    POINT m_dragCurPt{};
    float m_dragPlaneZ = 0.45f;
    bool  m_needSaveAfterSettle = false;

    float m_zOrderAccum = 0.0f;
    bool  m_overlayDirty = true;
    bool  m_gpuStatesDirty = false;
    bool  m_trackingMouse = false;
};
