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

    // -1 = loose 3D globe/ornament in the scene; >= 0 = stored inside m_boxes[boxIndex]
    int   boxIndex = -1;

    // True 3D world-space placement on physical shelf surfaces or Christmas tree
    float wx = 0.0f;
    float wy = 0.0f;               // Exact shelf top Y (1.442 mantel, 0.022 hearth, 0.822 side)
    float wz = 0.0f;               // Depth on shelf
    float vx = 0.0f;               // 3D velocity (m/s)
    float vy = 0.0f;
    float vz = 0.0f;
    bool  resting = true;
    float worldRadius = 0.056f;
    int   shelfRow = 0;            // 0=mantel, 1=hearth, 2=left, 3=right, 4=tree ornament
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

struct GiftBox
{
    std::wstring name;
    int   category = 0;            // 0=Folders, 1=Apps, 2=Files
    int   catSubIndex = 0;         // 0-based index within category (if split across multiple boxes)
    int   catTotal = 1;            // total boxes in this category
    int   colorVariant = 0;        // 0=Crimson/Gold, 1=Emerald/Gold, 2=Blue/Silver, 3=Gold/Ruby
    float wx = 0.0f;
    float wy = 0.0f;
    float wz = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float vz = 0.0f;
    bool  resting = true;
    float worldRadius = 0.082f;
    int   shelfRow = 1;            // 0=mantel, 1=hearth, 2=left, 3=right

    float screenCx = 0.0f;
    float screenCy = 0.0f;
    float screenRadius = 38.0f;
    float screenBaseY = 0.0f;

    float hoverAmt = 0.0f;
    float openAmt = 0.0f;          // 0 = closed, 1 = lid open
};

struct SceneProp
{
    int   id = 0;                  // 0=Star, 1=Bunny, 2=Clock, 3..8=Candles 0..5
    std::wstring name;
    float wx = 0.0f;
    float wy = 0.0f;
    float wz = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float vz = 0.0f;
    bool  resting = true;
    float centerOffsetY = 0.16f;   // Visual center height above basePos
    float hitWorldRadius = 0.12f;  // Hit-test sphere radius in world units
    float worldRadius = 0.08f;     // Clamp / footprint radius
    int   shelfRow = 0;            // 0=mantel, 1=hearth, 2=left, 3=right

    float screenCx = 0.0f;
    float screenCy = 0.0f;
    float screenRadius = 28.0f;
    float screenBaseY = 0.0f;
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

    void SetGroupedInBoxes(bool grouped);
    bool IsGroupedInBoxes() const { return m_groupedInBoxes; }
    void SetBoxNames(const wchar_t* folders, const wchar_t* apps, const wchar_t* files);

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
    void StartIconWatchdog(HWND listView);
    void StopIconWatchdog();

    void ClearItems();
    void EnumerateDesktopItems();
    void InitSceneProps();
    void SyncPropsToRenderer();
    void BuildGiftBoxes();
    void ApplyDefaultShelfLayout();
    void LoadSavedLayout();
    void SaveLayout() const;
    void BuildGPUData();
    void RefreshGPUOrderAndUpload();
    void UpdateProjections();
    void ClampToVisibleScreen(float& wx, float& wy, float wz, float marginWorld) const;
    void StepPhysics(float dt);
    void RenderHitAndTooltipOverlay();
    int  HitTestGlobe(int x, int y) const;
    int  HitTestBox(int x, int y) const;
    int  HitTestProp(int x, int y) const;
    int  HitTestPanelItem(int x, int y, bool& outHitClose, bool& outInsidePanel) const;
    void ComputeOpenPanelGeometry();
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
    HANDLE m_watchdogStopEvent = nullptr;
    bool m_hidOriginal = false;
    bool m_wasListViewVisible = true;
    bool m_enabled = true;
    bool m_groupedInBoxes = true;
    bool m_comInit = false;
    ULONG_PTR m_gdipToken = 0;

    RECT m_monitorRect{};
    int m_width = 1920;
    int m_height = 1080;

    std::vector<GlobeItem> m_items;
    std::vector<GiftBox> m_boxes;
    std::wstring m_boxCategoryNames[3] = { L"Folders & System", L"Apps", L"Files & Media" };
    std::vector<SceneProp> m_props;
    std::vector<SnowGlobeRenderItem> m_gpuItems;
    std::vector<uint8_t> m_iconAtlasRGBA;
    UINT m_iconSize = 64;
    UINT m_iconCount = 0;

    // Hover / selection / open box panel state
    int   m_hoverGlobe = -1;
    int   m_selectedGlobe = -1;
    int   m_hoverBox = -1;
    int   m_hoverProp = -1;
    int   m_openBoxIndex = -1;
    int   m_hoverPanelItem = -1;
    int   m_selectedPanelItem = -1;
    RECT  m_panelRect{};
    RECT  m_panelCloseRect{};
    struct PanelTile { int itemIndex; RECT rect; };
    std::vector<PanelTile> m_panelTiles;

    // Drag state (can drag a loose globe, a gift box, a scene prop, or pull an icon out of an open box!)
    enum class DragKind { None, Globe, Box, PanelIcon, Prop };
    DragKind m_dragKind = DragKind::None;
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
