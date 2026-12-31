#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <vector>
#include <cstdint>
#include "settings.h"

using Microsoft::WRL::ComPtr;

struct ScenePropPositions
{
    float star[3]       = { -0.56f, 1.444f, 0.35f };
    float bunny[3]      = { -0.76f, 1.444f, 0.38f };
    float clock[3]      = { -1.30f, 0.026f, 0.45f };
    float candles[6][3] = {
        { -1.32f, 1.446f, 0.28f },
        { -1.14f, 1.446f, 0.34f },
        {  1.14f, 1.446f, 0.34f },
        {  1.32f, 1.446f, 0.28f },
        { -0.96f, 0.027f, 0.48f },
        {  1.12f, 0.027f, 0.50f },
    };
};

struct SnowGlobeRenderItem
{
    float basePos[3];
    float radius;
    UINT  iconIndex;
    float seed;
    float hoverAmt;
    float selectAmt;
    float ornamentAmt;
    float swayAngle;
    float pad0;
    float pad1;
};

class SecondaryOutput
{
public:
    HWND hwnd = nullptr;
    ComPtr<IDXGISwapChain> swapChain;
    ComPtr<ID3D11RenderTargetView> rtv;
    UINT width = 0;
    UINT height = 0;
};

class FireplaceRenderer
{
public:
    FireplaceRenderer();
    ~FireplaceRenderer();

    bool Initialize(HWND primaryHwnd, UINT width, UINT height, const Settings& s, bool isPreview, bool isWallpaper = false);
    bool AddSecondaryWindow(HWND hwnd, UINT width, UINT height);
    void Resize(UINT width, UINT height);
    void RenderFrame(float dt, float crackleBurstStrength, float& outLiveFireIntensity);
    void Shutdown();

    // Optional 3D raytraced glass snow globes (used by live wallpaper)
    void SetSnowGlobes(const std::vector<SnowGlobeRenderItem>& items, const std::vector<uint8_t>& iconAtlasRGBA, UINT iconSize, UINT iconCount);
    void UpdateSnowGlobeStates(const std::vector<SnowGlobeRenderItem>& items);
    void ClearSnowGlobes();

    // Movable 3D scene decor props (star, bunny, antique clock, 6 candles)
    void SetScenePropPositions(const ScenePropPositions& props) { m_props = props; }

    bool IsDeviceOk() const { return m_deviceOk; }

private:
    bool CreateDeviceAndResources();
    bool CreateShaders();
    bool CreateSimTextures(UINT gx, UINT gy, UINT gz);
    bool CreateRenderTargets(UINT w, UINT h);
    bool CreateSparkBuffer(UINT count);
    void UpdateCamera(float time, float aspect);
    void DispatchFluidSim(float dt, float burstStrength);
    void UnbindComputeResources();

    void WaitForPreviousFrame();

    HWND m_primaryHwnd = nullptr;
    UINT m_width = 1280;
    UINT m_height = 720;
    UINT m_sceneWidth = 1280;
    UINT m_sceneHeight = 720;
    Settings m_settings;
    bool m_isPreview = false;
    bool m_isWallpaper = false;
    bool m_deviceOk = false;

    ComPtr<ID3D11Device>        m_device;
    ComPtr<ID3D11DeviceContext> m_ctx;
    ComPtr<IDXGISwapChain>      m_swapChain;
    ComPtr<ID3D11RenderTargetView> m_backBufferRTV;
    ComPtr<ID3D11Query>         m_frameQuery;
    bool                        m_frameQueryPending = false;

    // Shaders
    ComPtr<ID3D11ComputeShader> m_csInject;
    ComPtr<ID3D11ComputeShader> m_csVorticity;
    ComPtr<ID3D11ComputeShader> m_csAdvectVel;
    ComPtr<ID3D11ComputeShader> m_csAdvectScalars;
    ComPtr<ID3D11ComputeShader> m_csDivergence;
    ComPtr<ID3D11ComputeShader> m_csJacobi;
    ComPtr<ID3D11ComputeShader> m_csProject;
    ComPtr<ID3D11ComputeShader> m_csSparks;

    ComPtr<ID3D11VertexShader>  m_vsFullscreen;
    ComPtr<ID3D11PixelShader>   m_psScene;
    ComPtr<ID3D11PixelShader>   m_psBrickGlow;
    ComPtr<ID3D11PixelShader>   m_psFireRaymarch;
    ComPtr<ID3D11VertexShader>  m_vsSparks;
    ComPtr<ID3D11PixelShader>   m_psSparks;
    ComPtr<ID3D11VertexShader>  m_vsGlobes;
    ComPtr<ID3D11PixelShader>   m_psGlobes;
    ComPtr<ID3D11PixelShader>   m_psBloomThreshold;
    ComPtr<ID3D11PixelShader>   m_psBloomBlurH;
    ComPtr<ID3D11PixelShader>   m_psBloomBlurV;
    ComPtr<ID3D11PixelShader>   m_psComposite;

    // Constant buffers & states
    ComPtr<ID3D11Buffer>        m_cbSim;
    ComPtr<ID3D11Buffer>        m_cbFrame;
    ComPtr<ID3D11SamplerState>  m_samplerLinear;
    ComPtr<ID3D11BlendState>    m_blendAdditive;
    ComPtr<ID3D11BlendState>    m_blendAlpha;
    ComPtr<ID3D11BlendState>    m_blendOpaque;
    ComPtr<ID3D11DepthStencilState> m_dsWrite;
    ComPtr<ID3D11DepthStencilState> m_dsDisabled;
    ComPtr<ID3D11RasterizerState>   m_rsNoCull;

    // 3D fluid grid ping-pong
    UINT m_gx = 96, m_gy = 120, m_gz = 48;
    struct Tex3D {
        ComPtr<ID3D11Texture3D> tex;
        ComPtr<ID3D11ShaderResourceView> srv;
        ComPtr<ID3D11UnorderedAccessView> uav;
    };
    Tex3D m_vel[2], m_temp[2], m_fuel[2], m_smoke[2], m_press[2];
    Tex3D m_div, m_curl;

    // Sparks buffer
    UINT m_sparkCount = 1200;
    ComPtr<ID3D11Buffer> m_sparkBuf;
    ComPtr<ID3D11ShaderResourceView> m_sparkSRV;
    ComPtr<ID3D11UnorderedAccessView> m_sparkUAV;

    // 3D Snow Globes GPU resources
    UINT m_globeCount = 0;
    UINT m_globeCapacity = 0;
    ComPtr<ID3D11Buffer> m_globeBuf;
    ComPtr<ID3D11ShaderResourceView> m_globeSRV;
    ComPtr<ID3D11Texture2D> m_globeIconArray;
    ComPtr<ID3D11ShaderResourceView> m_globeIconSRV;

    // 2D Render Targets
    struct RT2D {
        ComPtr<ID3D11Texture2D> tex;
        ComPtr<ID3D11RenderTargetView> rtv;
        ComPtr<ID3D11ShaderResourceView> srv;
    };
    RT2D m_sceneHDR;
    RT2D m_fireHDR;
    RT2D m_bloomA;
    RT2D m_bloomB;
    ComPtr<ID3D11Texture2D> m_sceneDepthTex;
    ComPtr<ID3D11DepthStencilView> m_sceneDSV;
    ComPtr<ID3D11ShaderResourceView> m_sceneDepthSRV;

    // Secondary monitors
    std::vector<SecondaryOutput> m_secondaries;

    // Simulation state
    float m_totalTime = 0.0f;
    float m_simTime = 0.0f;
    float m_smoothedDt = 1.0f / 60.0f;
    float m_sceneScale = 1.0f;
    float m_renderScale = 1.0f;
    UINT  m_raySteps = 56;
    UINT  m_jacobiIters = 14;
    float m_nextSettleTime = 540.0f; // 9 min first settle
    float m_settleProgress = 0.0f;
    int   m_settlePhase = 0; // 0=idle, 1=settling, 2=regenerating
    float m_burstTimer = 0.0f;
    float m_burstStrength = 0.0f;
    float m_burstPos[3] = { 0.0f, 0.30f, 0.0f };
    float m_camPos[3] = {}, m_camRight[3] = {}, m_camUp[3] = {}, m_camFwd[3] = {};
    float m_fovScale = 0.42f;
    ScenePropPositions m_props;
};
