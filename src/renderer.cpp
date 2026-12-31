#include "renderer.h"
#include <compressapi.h>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <random>
#include <vector>

// Single LZMS-compressed shader pack (all 18 compiled DXBC shaders)
#include "shaders_pack.h"

namespace
{
    struct alignas(16) SimParamsCB
    {
        UINT  gridSize[3];
        float dt;
        float simTime;
        float fireIntensity;
        float burstStrength;
        float logSettle;
        float burstPos[3];
        UINT  sparkCount;
        float volMin[3];
        float vorticityEps;
        float volMax[3];
        float dissipation;
    };

    struct alignas(16) FrameParamsCB
    {
        float resolution[2];
        float invResolution[2];
        float time;
        float aspect;
        float decorEnabled;
        float clockEnabled;
        float cameraPos[3];
        float clockHourAngle;
        float cameraRight[3];
        float clockMinAngle;
        float cameraUp[3];
        float clockSecAngle;
        float cameraFwd[3];
        float fovScale;
        float lightPos[3];
        float lightIntensity;
        float lightColor[3];
        float logSettleF;
        float volMinF[3];
        float fireIntensityF;
        float volMaxF[3];
        UINT  raySteps;
        float bloomStrength;
        float heatHazeStrength;
        float renderScale;
        float pad0;
        float starPos[4];
        float bunnyPos[4];
        float clockPos[4];
        float candlePos[6][4];
    };

    struct SparkCPU
    {
        float pos[3];
        float life;
        float vel[3];
        float maxLife;
        float heat;
        float seed;
        float size;
        float pad;
    };

    constexpr float kVolMin[3] = { -0.82f, 0.00f, -0.40f };
    constexpr float kVolMax[3] = {  0.82f, 1.38f,  0.38f };

    void VecNormalize(float v[3])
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

    struct FireModeParams
    {
        float intensity;
        float dissipation;
        float vorticityEps;
        float lightIntensity;
        float lightColor[3];
        float bloomStrength;
        float heatHazeStrength;
    };

    FireModeParams GetFireModeParams(FireIntensity fi)
    {
        switch (fi)
        {
        case FireIntensity::Smoldering: // Smoldering embers: glowing coals, tiny low licks
            return { 0.22f, 3.20f, 0.55f, 1.35f, { 1.0f, 0.26f, 0.04f }, 0.36f, 0.20f };
        case FireIntensity::Bright:     // Large: tall roaring blaze filling the firebox
            return { 1.65f, 0.62f, 2.35f, 3.65f, { 1.0f, 0.58f, 0.20f }, 0.68f, 1.20f };
        default:                        // Medium: cozy mid-height fire
            return { 0.55f, 1.95f, 1.25f, 2.15f, { 1.0f, 0.43f, 0.11f }, 0.44f, 0.55f };
        }
    }
}

FireplaceRenderer::FireplaceRenderer() = default;

FireplaceRenderer::~FireplaceRenderer()
{
    Shutdown();
}

bool FireplaceRenderer::Initialize(HWND primaryHwnd, UINT width, UINT height, const Settings& s, bool isPreview, bool isWallpaper)
{
    m_primaryHwnd = primaryHwnd;
    m_width = std::max(64u, width);
    m_height = std::max(64u, height);
    m_settings = s;
    m_isPreview = isPreview;
    m_isWallpaper = isWallpaper;

    auto capScale = [&](UINT maxLongEdge) -> float {
        UINT longEdge = std::max(m_width, m_height);
        if (longEdge <= maxLongEdge) return 1.0f;
        return static_cast<float>(maxLongEdge) / static_cast<float>(longEdge);
    };

    // Pick initial simulation grid & scene scale per quality setting
    if (isPreview)
    {
        m_gx = 48; m_gy = 64; m_gz = 24;
        m_sparkCount = 140;
        m_raySteps = 28;
        m_jacobiIters = 8;
        m_sceneScale = 1.0f;
        m_renderScale = 1.0f;
    }
    else if (isWallpaper)
    {
        // Live wallpaper runs at crisp resolution with 30 FPS pacing + GPU queue sync
        switch (s.quality)
        {
        case QualityMode::Low:
            m_gx = 64; m_gy = 80; m_gz = 32;
            m_sparkCount = 240;
            m_raySteps = 28;
            m_jacobiIters = 10;
            m_sceneScale = capScale(1280);
            m_renderScale = 0.72f;
            break;
        case QualityMode::Medium:
            m_gx = 80; m_gy = 100; m_gz = 40;
            m_sparkCount = 400;
            m_raySteps = 40;
            m_jacobiIters = 12;
            m_sceneScale = (m_width > 2560) ? 0.75f : 0.90f;
            m_renderScale = 0.80f;
            break;
        case QualityMode::High:
            m_gx = 112; m_gy = 140; m_gz = 56;
            m_sparkCount = 580;
            m_raySteps = 54;
            m_jacobiIters = 16;
            m_sceneScale = 1.0f;
            m_renderScale = (m_width > 2560) ? 0.75f : 1.0f;
            break;
        case QualityMode::Auto:
        default:
            m_gx = 96; m_gy = 120; m_gz = 48;
            m_sparkCount = 500;
            m_raySteps = 48;
            m_jacobiIters = 14;
            m_sceneScale = (m_width > 2560) ? 0.80f : 1.0f;
            m_renderScale = (m_width > 2560) ? 0.70f : 0.90f;
            break;
        }
    }
    else
    {
        switch (s.quality)
        {
        case QualityMode::Low:
            m_gx = 64; m_gy = 80; m_gz = 32;
            m_sparkCount = 280;
            m_raySteps = 32;
            m_jacobiIters = 10;
            m_sceneScale = (m_width > 1920) ? 0.65f : 1.0f;
            m_renderScale = (m_width > 1920) ? 0.5f : 0.75f;
            break;
        case QualityMode::Medium:
            m_gx = 96; m_gy = 120; m_gz = 48;
            m_sparkCount = 450;
            m_raySteps = 44;
            m_jacobiIters = 14;
            m_sceneScale = (m_width > 1920) ? 0.75f : 1.0f;
            m_renderScale = (m_width > 1920) ? 0.62f : 0.85f;
            break;
        case QualityMode::High:
            m_gx = 128; m_gy = 160; m_gz = 64;
            m_sparkCount = 650;
            m_raySteps = 60;
            m_jacobiIters = 18;
            m_sceneScale = 1.0f;
            m_renderScale = (m_width > 1920) ? 0.66f : 1.0f;
            break;
        case QualityMode::Auto:
        default:
            m_gx = 96; m_gy = 120; m_gz = 48;
            m_sparkCount = 520;
            m_raySteps = 50;
            m_jacobiIters = 14;
            m_sceneScale = (m_width > 1920) ? 0.75f : 1.0f;
            m_renderScale = (m_width > 1920) ? 0.62f : 0.90f;
            break;
        }
    }

    if (!isPreview)
    {
        switch (s.resolution)
        {
        case ResolutionMode::Scale50:  m_sceneScale = 0.50f; break;
        case ResolutionMode::Scale75:  m_sceneScale = 0.75f; break;
        case ResolutionMode::Scale100: m_sceneScale = 1.00f; break;
        case ResolutionMode::Auto:
        default: break;
        }
    }

    m_deviceOk = CreateDeviceAndResources();
    return m_deviceOk;
}

bool FireplaceRenderer::CreateDeviceAndResources()
{
    DXGI_SWAP_CHAIN_DESC scd{};
    scd.BufferCount = 2;
    scd.BufferDesc.Width = m_width;
    scd.BufferDesc.Height = m_height;
    scd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    scd.BufferDesc.RefreshRate.Numerator = 60;
    scd.BufferDesc.RefreshRate.Denominator = 1;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.OutputWindow = m_primaryHwnd;
    scd.SampleDesc.Count = 1;
    scd.Windowed = TRUE;
    scd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0 };
    D3D_FEATURE_LEVEL achieved = D3D_FEATURE_LEVEL_11_0;
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
        levels, 1, D3D11_SDK_VERSION, &scd,
        m_swapChain.ReleaseAndGetAddressOf(),
        m_device.ReleaseAndGetAddressOf(),
        &achieved,
        m_ctx.ReleaseAndGetAddressOf());

    if (FAILED(hr))
    {
        m_deviceOk = false;
        return false;
    }

    // Prevent D3D11 from queuing multiple heavy frames ahead (avoids DWM starvation!)
    ComPtr<IDXGIDevice1> dxgiDev1;
    if (SUCCEEDED(m_device.As(&dxgiDev1)))
    {
        dxgiDev1->SetMaximumFrameLatency(1);
        if (m_isWallpaper)
            dxgiDev1->SetGPUThreadPriority(-4);
    }

    D3D11_QUERY_DESC qd{};
    qd.Query = D3D11_QUERY_EVENT;
    m_device->CreateQuery(&qd, m_frameQuery.ReleaseAndGetAddressOf());
    m_frameQueryPending = false;

    ComPtr<ID3D11Texture2D> backBuf;
    hr = m_swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(backBuf.GetAddressOf()));
    if (FAILED(hr)) return false;
    hr = m_device->CreateRenderTargetView(backBuf.Get(), nullptr, m_backBufferRTV.ReleaseAndGetAddressOf());
    if (FAILED(hr)) return false;

    if (!CreateShaders()) return false;

    // Constant buffers
    D3D11_BUFFER_DESC cbd{};
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    cbd.ByteWidth = sizeof(SimParamsCB);
    if (FAILED(m_device->CreateBuffer(&cbd, nullptr, m_cbSim.ReleaseAndGetAddressOf()))) return false;
    cbd.ByteWidth = sizeof(FrameParamsCB);
    if (FAILED(m_device->CreateBuffer(&cbd, nullptr, m_cbFrame.ReleaseAndGetAddressOf()))) return false;

    // Linear clamp sampler
    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(m_device->CreateSamplerState(&sd, m_samplerLinear.ReleaseAndGetAddressOf()))) return false;

    // Additive blend for sparks
    D3D11_BLEND_DESC bd{};
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    m_device->CreateBlendState(&bd, m_blendAdditive.ReleaseAndGetAddressOf());

    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    m_device->CreateBlendState(&bd, m_blendAlpha.ReleaseAndGetAddressOf());

    bd.RenderTarget[0].BlendEnable = FALSE;
    m_device->CreateBlendState(&bd, m_blendOpaque.ReleaseAndGetAddressOf());

    // Depth stencil states
    D3D11_DEPTH_STENCIL_DESC dsd{};
    dsd.DepthEnable = TRUE;
    dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dsd.DepthFunc = D3D11_COMPARISON_ALWAYS;
    m_device->CreateDepthStencilState(&dsd, m_dsWrite.ReleaseAndGetAddressOf());

    dsd.DepthEnable = FALSE;
    dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    m_device->CreateDepthStencilState(&dsd, m_dsDisabled.ReleaseAndGetAddressOf());

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    m_device->CreateRasterizerState(&rd, m_rsNoCull.ReleaseAndGetAddressOf());

    if (!CreateSimTextures(m_gx, m_gy, m_gz)) return false;
    if (!CreateSparkBuffer(m_sparkCount)) return false;
    if (!CreateRenderTargets(m_width, m_height)) return false;

    return true;
}

bool FireplaceRenderer::CreateShaders()
{
    DECOMPRESSOR_HANDLE decomp = nullptr;
    if (!CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &decomp))
        return false;

    std::vector<uint8_t> raw(kShaderPackRawSize);
    SIZE_T outSize = 0;
    BOOL ok = Decompress(decomp, kShaderPackData, sizeof(kShaderPackData), raw.data(), raw.size(), &outSize);
    CloseDecompressor(decomp);
    if (!ok || outSize != kShaderPackRawSize)
        return false;

    auto ptr = [&](ShaderId id) { return raw.data() + kShaderSpans[id].offset; };
    auto len = [&](ShaderId id) { return kShaderSpans[id].size; };

    if (FAILED(m_device->CreateComputeShader(ptr(SHADER_cs_inject), len(SHADER_cs_inject), nullptr, m_csInject.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreateComputeShader(ptr(SHADER_cs_vorticity), len(SHADER_cs_vorticity), nullptr, m_csVorticity.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreateComputeShader(ptr(SHADER_cs_advect_vel), len(SHADER_cs_advect_vel), nullptr, m_csAdvectVel.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreateComputeShader(ptr(SHADER_cs_advect_scalars), len(SHADER_cs_advect_scalars), nullptr, m_csAdvectScalars.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreateComputeShader(ptr(SHADER_cs_divergence), len(SHADER_cs_divergence), nullptr, m_csDivergence.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreateComputeShader(ptr(SHADER_cs_jacobi), len(SHADER_cs_jacobi), nullptr, m_csJacobi.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreateComputeShader(ptr(SHADER_cs_project), len(SHADER_cs_project), nullptr, m_csProject.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreateComputeShader(ptr(SHADER_cs_sparks), len(SHADER_cs_sparks), nullptr, m_csSparks.ReleaseAndGetAddressOf()))) return false;

    if (FAILED(m_device->CreateVertexShader(ptr(SHADER_vs_fullscreen), len(SHADER_vs_fullscreen), nullptr, m_vsFullscreen.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreatePixelShader(ptr(SHADER_ps_scene), len(SHADER_ps_scene), nullptr, m_psScene.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreatePixelShader(ptr(SHADER_ps_brick_glow), len(SHADER_ps_brick_glow), nullptr, m_psBrickGlow.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreatePixelShader(ptr(SHADER_ps_fire_raymarch), len(SHADER_ps_fire_raymarch), nullptr, m_psFireRaymarch.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreateVertexShader(ptr(SHADER_vs_sparks), len(SHADER_vs_sparks), nullptr, m_vsSparks.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreatePixelShader(ptr(SHADER_ps_sparks), len(SHADER_ps_sparks), nullptr, m_psSparks.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreateVertexShader(ptr(SHADER_vs_globes), len(SHADER_vs_globes), nullptr, m_vsGlobes.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreatePixelShader(ptr(SHADER_ps_globes), len(SHADER_ps_globes), nullptr, m_psGlobes.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreatePixelShader(ptr(SHADER_ps_bloom_threshold), len(SHADER_ps_bloom_threshold), nullptr, m_psBloomThreshold.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreatePixelShader(ptr(SHADER_ps_bloom_blur_h), len(SHADER_ps_bloom_blur_h), nullptr, m_psBloomBlurH.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreatePixelShader(ptr(SHADER_ps_bloom_blur_v), len(SHADER_ps_bloom_blur_v), nullptr, m_psBloomBlurV.ReleaseAndGetAddressOf()))) return false;
    if (FAILED(m_device->CreatePixelShader(ptr(SHADER_ps_composite), len(SHADER_ps_composite), nullptr, m_psComposite.ReleaseAndGetAddressOf()))) return false;

    return true;
}

bool FireplaceRenderer::CreateSimTextures(UINT gx, UINT gy, UINT gz)
{
    auto make3D = [&](Tex3D& out, DXGI_FORMAT fmt) -> bool {
        D3D11_TEXTURE3D_DESC td{};
        td.Width = gx; td.Height = gy; td.Depth = gz;
        td.MipLevels = 1;
        td.Format = fmt;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        if (FAILED(m_device->CreateTexture3D(&td, nullptr, out.tex.ReleaseAndGetAddressOf()))) return false;
        if (FAILED(m_device->CreateShaderResourceView(out.tex.Get(), nullptr, out.srv.ReleaseAndGetAddressOf()))) return false;
        if (FAILED(m_device->CreateUnorderedAccessView(out.tex.Get(), nullptr, out.uav.ReleaseAndGetAddressOf()))) return false;
        float zero[4] = { 0, 0, 0, 0 };
        m_ctx->ClearUnorderedAccessViewFloat(out.uav.Get(), zero);
        return true;
    };

    for (int i = 0; i < 2; ++i)
    {
        if (!make3D(m_vel[i],   DXGI_FORMAT_R16G16B16A16_FLOAT)) return false;
        if (!make3D(m_temp[i],  DXGI_FORMAT_R16_FLOAT)) return false;
        if (!make3D(m_fuel[i],  DXGI_FORMAT_R16_FLOAT)) return false;
        if (!make3D(m_smoke[i], DXGI_FORMAT_R16_FLOAT)) return false;
        if (!make3D(m_press[i], DXGI_FORMAT_R16_FLOAT)) return false;
    }
    if (!make3D(m_div,  DXGI_FORMAT_R16_FLOAT)) return false;
    if (!make3D(m_curl, DXGI_FORMAT_R16G16B16A16_FLOAT)) return false;
    return true;
}

bool FireplaceRenderer::CreateSparkBuffer(UINT count)
{
    std::vector<SparkCPU> initData(count);
    std::mt19937 rng(42);
    std::uniform_real_distribution<float> d01(0.0f, 1.0f);
    for (UINT i = 0; i < count; ++i)
    {
        initData[i].pos[0] = (d01(rng) - 0.5f) * 0.9f;
        initData[i].pos[1] = 0.1f + d01(rng) * 0.9f;
        initData[i].pos[2] = (d01(rng) - 0.5f) * 0.3f;
        initData[i].life = d01(rng) * 2.5f;
        initData[i].maxLife = 2.5f;
        initData[i].vel[0] = (d01(rng) - 0.5f) * 0.2f;
        initData[i].vel[1] = 0.4f + d01(rng) * 0.6f;
        initData[i].vel[2] = (d01(rng) - 0.5f) * 0.2f;
        initData[i].heat = 0.8f + d01(rng) * 0.8f;
        initData[i].seed = d01(rng);
        initData[i].size = 0.004f + d01(rng) * 0.005f;
        initData[i].pad = 0.0f;
    }

    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = sizeof(SparkCPU) * count;
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    bd.StructureByteStride = sizeof(SparkCPU);

    D3D11_SUBRESOURCE_DATA srd{ initData.data(), 0, 0 };
    if (FAILED(m_device->CreateBuffer(&bd, &srd, m_sparkBuf.ReleaseAndGetAddressOf()))) return false;

    D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
    srvd.Format = DXGI_FORMAT_UNKNOWN;
    srvd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    srvd.Buffer.NumElements = count;
    if (FAILED(m_device->CreateShaderResourceView(m_sparkBuf.Get(), &srvd, m_sparkSRV.ReleaseAndGetAddressOf()))) return false;

    D3D11_UNORDERED_ACCESS_VIEW_DESC uavd{};
    uavd.Format = DXGI_FORMAT_UNKNOWN;
    uavd.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    uavd.Buffer.NumElements = count;
    if (FAILED(m_device->CreateUnorderedAccessView(m_sparkBuf.Get(), &uavd, m_sparkUAV.ReleaseAndGetAddressOf()))) return false;

    return true;
}

bool FireplaceRenderer::CreateRenderTargets(UINT w, UINT h)
{
    auto make2D = [&](RT2D& rt, UINT rw, UINT rh, DXGI_FORMAT fmt) -> bool {
        D3D11_TEXTURE2D_DESC td{};
        td.Width = std::max(16u, rw);
        td.Height = std::max(16u, rh);
        td.MipLevels = 1; td.ArraySize = 1;
        td.Format = fmt;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(m_device->CreateTexture2D(&td, nullptr, rt.tex.ReleaseAndGetAddressOf()))) return false;
        if (FAILED(m_device->CreateRenderTargetView(rt.tex.Get(), nullptr, rt.rtv.ReleaseAndGetAddressOf()))) return false;
        if (FAILED(m_device->CreateShaderResourceView(rt.tex.Get(), nullptr, rt.srv.ReleaseAndGetAddressOf()))) return false;
        return true;
    };

    m_sceneWidth  = std::max(64u, static_cast<UINT>(w * m_sceneScale));
    m_sceneHeight = std::max(64u, static_cast<UINT>(h * m_sceneScale));
    // Ensure even dimensions for half-res bloom targets
    m_sceneWidth  = (m_sceneWidth  + 1u) & ~1u;
    m_sceneHeight = (m_sceneHeight + 1u) & ~1u;

    UINT fw = std::max(32u, static_cast<UINT>(m_sceneWidth * m_renderScale));
    UINT fh = std::max(32u, static_cast<UINT>(m_sceneHeight * m_renderScale));
    if (!make2D(m_sceneHDR, m_sceneWidth, m_sceneHeight, DXGI_FORMAT_R16G16B16A16_FLOAT)) return false;
    if (!make2D(m_fireHDR, fw, fh, DXGI_FORMAT_R16G16B16A16_FLOAT)) return false;
    if (!make2D(m_bloomA, m_sceneWidth / 2, m_sceneHeight / 2, DXGI_FORMAT_R16G16B16A16_FLOAT)) return false;
    if (!make2D(m_bloomB, m_sceneWidth / 2, m_sceneHeight / 2, DXGI_FORMAT_R16G16B16A16_FLOAT)) return false;

    // Scene depth buffer (typeless so we can both write SV_Depth and sample as SRV)
    D3D11_TEXTURE2D_DESC dd{};
    dd.Width = m_sceneWidth; dd.Height = m_sceneHeight;
    dd.MipLevels = 1; dd.ArraySize = 1;
    dd.Format = DXGI_FORMAT_R32_TYPELESS;
    dd.SampleDesc.Count = 1;
    dd.Usage = D3D11_USAGE_DEFAULT;
    dd.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(m_device->CreateTexture2D(&dd, nullptr, m_sceneDepthTex.ReleaseAndGetAddressOf()))) return false;

    D3D11_DEPTH_STENCIL_VIEW_DESC dsvd{};
    dsvd.Format = DXGI_FORMAT_D32_FLOAT;
    dsvd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    if (FAILED(m_device->CreateDepthStencilView(m_sceneDepthTex.Get(), &dsvd, m_sceneDSV.ReleaseAndGetAddressOf()))) return false;

    D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
    srvd.Format = DXGI_FORMAT_R32_FLOAT;
    srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvd.Texture2D.MipLevels = 1;
    if (FAILED(m_device->CreateShaderResourceView(m_sceneDepthTex.Get(), &srvd, m_sceneDepthSRV.ReleaseAndGetAddressOf()))) return false;

    return true;
}

bool FireplaceRenderer::AddSecondaryWindow(HWND hwnd, UINT width, UINT height)
{
    if (!m_deviceOk) return false;
    ComPtr<IDXGIDevice> dxgiDev;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory> factory;
    if (FAILED(m_device.As(&dxgiDev))) return false;
    if (FAILED(dxgiDev->GetAdapter(&adapter))) return false;
    if (FAILED(adapter->GetParent(__uuidof(IDXGIFactory), reinterpret_cast<void**>(factory.GetAddressOf())))) return false;

    SecondaryOutput out;
    out.hwnd = hwnd;
    out.width = std::max(16u, width);
    out.height = std::max(16u, height);

    DXGI_SWAP_CHAIN_DESC scd{};
    scd.BufferCount = 1;
    scd.BufferDesc.Width = out.width;
    scd.BufferDesc.Height = out.height;
    scd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.OutputWindow = hwnd;
    scd.SampleDesc.Count = 1;
    scd.Windowed = TRUE;

    if (FAILED(factory->CreateSwapChain(m_device.Get(), &scd, out.swapChain.GetAddressOf())))
        return false;

    ComPtr<ID3D11Texture2D> bb;
    if (FAILED(out.swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(bb.GetAddressOf()))))
        return false;
    if (FAILED(m_device->CreateRenderTargetView(bb.Get(), nullptr, out.rtv.GetAddressOf())))
        return false;

    m_secondaries.push_back(std::move(out));
    return true;
}

void FireplaceRenderer::Resize(UINT width, UINT height)
{
    if (!m_deviceOk || width == 0 || height == 0) return;
    WaitForPreviousFrame();
    m_width = width;
    m_height = height;
    m_backBufferRTV.Reset();
    m_swapChain->ResizeBuffers(0, m_width, m_height, DXGI_FORMAT_UNKNOWN, 0);
    ComPtr<ID3D11Texture2D> bb;
    if (SUCCEEDED(m_swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(bb.GetAddressOf()))))
        m_device->CreateRenderTargetView(bb.Get(), nullptr, m_backBufferRTV.GetAddressOf());
    CreateRenderTargets(m_width, m_height);
}

void FireplaceRenderer::UnbindComputeResources()
{
    ID3D11ShaderResourceView* nullSRVs[8] = {};
    ID3D11UnorderedAccessView* nullUAVs[8] = {};
    m_ctx->CSSetShaderResources(0, 8, nullSRVs);
    m_ctx->CSSetUnorderedAccessViews(0, 8, nullUAVs, nullptr);
}

void FireplaceRenderer::UpdateCamera(float time, float aspect)
{
    // Subtle anti-burn-in "breathing" camera (up to ~0.5% offset, period 30-60s)
    float breathX = std::sin(time * 0.14f) * 0.014f;
    float breathY = std::cos(time * 0.11f) * 0.010f;

    // Front view, slightly above; firebox occupies ~60% of width on 16:9
    // Gracefully adapt distance for ultrawide (21:9, 32:9) and portrait displays
    float dist = 3.25f;
    if (aspect < 1.3f)
        dist = 3.25f * (1.45f / std::max(aspect, 0.5f));
    else if (aspect > 2.2f)
        dist = 3.05f;

    m_camPos[0] = breathX;
    m_camPos[1] = 0.92f + breathY;
    m_camPos[2] = dist;

    float target[3] = { 0.0f, 0.68f, 0.0f };
    m_camFwd[0] = target[0] - m_camPos[0];
    m_camFwd[1] = target[1] - m_camPos[1];
    m_camFwd[2] = target[2] - m_camPos[2];
    VecNormalize(m_camFwd);

    float worldUp[3] = { 0.0f, 1.0f, 0.0f };
    VecCross(m_camFwd, worldUp, m_camRight);
    VecNormalize(m_camRight);
    VecCross(m_camRight, m_camFwd, m_camUp);
    VecNormalize(m_camUp);
}

void FireplaceRenderer::DispatchFluidSim(float dt, float burstStrength)
{
    float clampedDt = std::min(dt, 0.033f);
    m_simTime += clampedDt;

    const FireModeParams fp = GetFireModeParams(m_settings.intensity);

    SimParamsCB cb{};
    cb.gridSize[0] = m_gx;
    cb.gridSize[1] = m_gy;
    cb.gridSize[2] = m_gz;
    cb.dt = clampedDt;
    cb.simTime = m_simTime;
    cb.fireIntensity = fp.intensity;
    cb.burstStrength = burstStrength;
    cb.logSettle = m_settleProgress;
    cb.burstPos[0] = m_burstPos[0];
    cb.burstPos[1] = m_burstPos[1];
    cb.burstPos[2] = m_burstPos[2];
    cb.sparkCount = m_sparkCount;
    std::memcpy(cb.volMin, kVolMin, sizeof(kVolMin));
    std::memcpy(cb.volMax, kVolMax, sizeof(kVolMax));
    cb.vorticityEps = fp.vorticityEps;
    cb.dissipation = fp.dissipation;

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(m_ctx->Map(m_cbSim.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
    {
        std::memcpy(mapped.pData, &cb, sizeof(cb));
        m_ctx->Unmap(m_cbSim.Get(), 0);
    }

    UINT gx = (m_gx + 7) / 8;
    UINT gy = (m_gy + 7) / 8;
    UINT gz = (m_gz + 3) / 4;

    m_ctx->CSSetConstantBuffers(0, 1, m_cbSim.GetAddressOf());
    m_ctx->CSSetSamplers(0, 1, m_samplerLinear.GetAddressOf());

    // 1. Inject (0 -> 1)
    ID3D11ShaderResourceView* srvs1[4] = { m_vel[0].srv.Get(), m_temp[0].srv.Get(), m_fuel[0].srv.Get(), m_smoke[0].srv.Get() };
    ID3D11UnorderedAccessView* uavs1[4] = { m_vel[1].uav.Get(), m_temp[1].uav.Get(), m_fuel[1].uav.Get(), m_smoke[1].uav.Get() };
    m_ctx->CSSetShader(m_csInject.Get(), nullptr, 0);
    m_ctx->CSSetShaderResources(0, 4, srvs1);
    m_ctx->CSSetUnorderedAccessViews(0, 4, uavs1, nullptr);
    m_ctx->Dispatch(gx, gy, gz);
    UnbindComputeResources();

    // 2. Vorticity (vel 1 -> 0, uses temp 1)
    m_ctx->CSSetShader(m_csVorticity.Get(), nullptr, 0);
    m_ctx->CSSetShaderResources(0, 1, m_vel[1].srv.GetAddressOf());
    m_ctx->CSSetShaderResources(1, 1, m_temp[1].srv.GetAddressOf());
    m_ctx->CSSetUnorderedAccessViews(0, 1, m_vel[0].uav.GetAddressOf(), nullptr);
    m_ctx->CSSetUnorderedAccessViews(6, 1, m_curl.uav.GetAddressOf(), nullptr);
    m_ctx->Dispatch(gx, gy, gz);
    UnbindComputeResources();

    // 3. Advect Velocity (vel 0 -> 1)
    m_ctx->CSSetShader(m_csAdvectVel.Get(), nullptr, 0);
    m_ctx->CSSetShaderResources(0, 1, m_vel[0].srv.GetAddressOf());
    m_ctx->CSSetShaderResources(1, 1, m_temp[1].srv.GetAddressOf());
    m_ctx->CSSetShaderResources(3, 1, m_smoke[1].srv.GetAddressOf());
    m_ctx->CSSetUnorderedAccessViews(0, 1, m_vel[1].uav.GetAddressOf(), nullptr);
    m_ctx->Dispatch(gx, gy, gz);
    UnbindComputeResources();

    // 4. Divergence (vel 1 -> div)
    m_ctx->CSSetShader(m_csDivergence.Get(), nullptr, 0);
    m_ctx->CSSetShaderResources(0, 1, m_vel[1].srv.GetAddressOf());
    m_ctx->CSSetUnorderedAccessViews(4, 1, m_div.uav.GetAddressOf(), nullptr);
    m_ctx->Dispatch(gx, gy, gz);
    UnbindComputeResources();

    // 5. Pressure Jacobi iterations
    m_ctx->CSSetShader(m_csJacobi.Get(), nullptr, 0);
    int pSrc = 0;
    for (UINT it = 0; it < m_jacobiIters; ++it)
    {
        int pDst = 1 - pSrc;
        m_ctx->CSSetShaderResources(4, 1, m_div.srv.GetAddressOf());
        m_ctx->CSSetShaderResources(5, 1, m_press[pSrc].srv.GetAddressOf());
        m_ctx->CSSetUnorderedAccessViews(5, 1, m_press[pDst].uav.GetAddressOf(), nullptr);
        m_ctx->Dispatch(gx, gy, gz);
        UnbindComputeResources();
        pSrc = pDst;
    }

    // 6. Project (vel 1 -> 0 using press[pSrc])
    m_ctx->CSSetShader(m_csProject.Get(), nullptr, 0);
    m_ctx->CSSetShaderResources(0, 1, m_vel[1].srv.GetAddressOf());
    m_ctx->CSSetShaderResources(5, 1, m_press[pSrc].srv.GetAddressOf());
    m_ctx->CSSetUnorderedAccessViews(0, 1, m_vel[0].uav.GetAddressOf(), nullptr);
    m_ctx->Dispatch(gx, gy, gz);
    UnbindComputeResources();

    // 7. Advect Scalars (1 -> 0 using projected vel 0)
    ID3D11ShaderResourceView* srvsS[4] = { m_vel[0].srv.Get(), m_temp[1].srv.Get(), m_fuel[1].srv.Get(), m_smoke[1].srv.Get() };
    ID3D11UnorderedAccessView* uavsS[3] = { m_temp[0].uav.Get(), m_fuel[0].uav.Get(), m_smoke[0].uav.Get() };
    m_ctx->CSSetShader(m_csAdvectScalars.Get(), nullptr, 0);
    m_ctx->CSSetShaderResources(0, 4, srvsS);
    m_ctx->CSSetUnorderedAccessViews(1, 3, uavsS, nullptr);
    m_ctx->Dispatch(gx, gy, gz);
    UnbindComputeResources();

    // 8. GPU Sparks simulation
    m_ctx->CSSetShader(m_csSparks.Get(), nullptr, 0);
    m_ctx->CSSetShaderResources(0, 1, m_vel[0].srv.GetAddressOf());
    m_ctx->CSSetUnorderedAccessViews(7, 1, m_sparkUAV.GetAddressOf(), nullptr);
    m_ctx->Dispatch((m_sparkCount + 63) / 64, 1, 1);
    UnbindComputeResources();
    m_ctx->CSSetShader(nullptr, nullptr, 0);
}

void FireplaceRenderer::WaitForPreviousFrame()
{
    if (!m_frameQuery || !m_frameQueryPending || !m_ctx)
        return;

    // Politely wait for previous GPU frame to finish so we NEVER pile up a GPU backlog
    // that could starve DWM or freeze the desktop.
    ULONGLONG startMs = GetTickCount64();
    while (m_ctx->GetData(m_frameQuery.Get(), nullptr, 0, 0) == S_FALSE)
    {
        if (GetTickCount64() - startMs > 250)
            break;
        Sleep(1);
    }
    m_frameQueryPending = false;
}

void FireplaceRenderer::RenderFrame(float dt, float crackleBurstStrength, float& outLiveFireIntensity)
{
    if (!m_deviceOk) return;
    if (m_isWallpaper)
        WaitForPreviousFrame();
    m_totalTime += dt;

    // Auto quality smooth adaptation
    m_smoothedDt = m_smoothedDt * 0.92f + std::min(dt, 0.1f) * 0.08f;
    if (m_settings.quality == QualityMode::Auto && !m_isPreview)
    {
        int targetFps = m_isWallpaper ? GetTargetFps(m_settings.fpsLimit) : 60;
        float baseFrame = (targetFps > 0) ? (1.0f / static_cast<float>(targetFps)) : (1.0f / 60.0f);
        float hiThresh = baseFrame * 1.35f;
        float loThresh = baseFrame * 1.10f;
        if (m_smoothedDt > hiThresh && m_raySteps > 28)
            m_raySteps -= 1;
        else if (m_smoothedDt < loThresh && m_raySteps < 58)
            m_raySteps += 1;
    }

    // Periodic log settling every 8-15 min + slow 2-3 min regeneration
    if (m_settlePhase == 0 && m_totalTime >= m_nextSettleTime)
    {
        m_settlePhase = 1;
        m_burstStrength = 1.0f;
        m_burstTimer = 0.6f;
        m_burstPos[0] = 0.0f; m_burstPos[1] = 0.34f; m_burstPos[2] = 0.0f;
    }
    if (m_settlePhase == 1)
    {
        m_settleProgress += dt / 18.0f;
        if (m_settleProgress >= 1.0f) { m_settleProgress = 1.0f; m_settlePhase = 2; }
    }
    else if (m_settlePhase == 2)
    {
        m_settleProgress -= dt / 150.0f; // ~2.5 min smooth regeneration
        if (m_settleProgress <= 0.0f)
        {
            m_settleProgress = 0.0f;
            m_settlePhase = 0;
            m_nextSettleTime = m_totalTime + 480.0f + std::fmod(m_totalTime * 37.0f, 420.0f);
        }
    }

    if (crackleBurstStrength > 0.01f)
    {
        m_burstStrength = std::max(m_burstStrength, crackleBurstStrength);
        m_burstTimer = 0.25f;
        m_burstPos[0] = std::sin(m_totalTime * 11.3f) * 0.36f;
        m_burstPos[1] = 0.20f + 0.14f * std::abs(std::cos(m_totalTime * 7.1f));
        m_burstPos[2] = std::sin(m_totalTime * 5.7f) * 0.10f;
    }
    if (m_burstTimer > 0.0f) m_burstTimer -= dt;
    else m_burstStrength *= 0.85f;

    // 1. Run GPU fluid fire + spark simulation
    DispatchFluidSim(dt, m_burstStrength);

    // 2. Compute smooth coherent firelight linked to fire mode
    const FireModeParams fp = GetFireModeParams(m_settings.intensity);
    float flicker = 0.88f + 0.07f * std::sin(m_totalTime * 3.1f)
                  + 0.05f * std::sin(m_totalTime * 7.4f + 1.2f)
                  + 0.03f * std::sin(m_totalTime * 13.3f)
                  + m_burstStrength * 0.14f;
    outLiveFireIntensity = fp.intensity * flicker;

    float aspect = static_cast<float>(m_width) / static_cast<float>(m_height);
    UpdateCamera(m_totalTime, aspect);

    SYSTEMTIME st{};
    GetLocalTime(&st);
    constexpr float kTwoPi = 6.2831853f;
    float secAngle  = (st.wSecond + st.wMilliseconds / 1000.0f) / 60.0f * kTwoPi;
    float minAngle  = (st.wMinute + st.wSecond / 60.0f) / 60.0f * kTwoPi;
    float hourAngle = ((st.wHour % 12) + st.wMinute / 60.0f) / 12.0f * kTwoPi;

    FrameParamsCB fcb{};
    fcb.resolution[0] = static_cast<float>(m_sceneWidth);
    fcb.resolution[1] = static_cast<float>(m_sceneHeight);
    fcb.invResolution[0] = 1.0f / fcb.resolution[0];
    fcb.invResolution[1] = 1.0f / fcb.resolution[1];
    fcb.time = m_totalTime;
    fcb.aspect = aspect;
    fcb.decorEnabled = m_settings.decorEnabled ? 1.0f : 0.0f;
    fcb.clockEnabled = m_settings.clockEnabled ? 1.0f : 0.0f;
    std::memcpy(fcb.cameraPos, m_camPos, sizeof(m_camPos));
    std::memcpy(fcb.cameraRight, m_camRight, sizeof(m_camRight));
    std::memcpy(fcb.cameraUp, m_camUp, sizeof(m_camUp));
    std::memcpy(fcb.cameraFwd, m_camFwd, sizeof(m_camFwd));
    fcb.clockHourAngle = hourAngle;
    fcb.clockMinAngle = minAngle;
    fcb.clockSecAngle = secAngle;
    fcb.fovScale = m_fovScale;
    fcb.lightPos[0] = std::sin(m_totalTime * 1.9f) * 0.14f;
    fcb.lightPos[1] = (m_settings.intensity == FireIntensity::Smoldering ? 0.24f : 0.42f) + std::cos(m_totalTime * 2.7f) * 0.05f;
    fcb.lightPos[2] = 0.18f + std::sin(m_totalTime * 1.3f) * 0.04f;
    fcb.lightIntensity = fp.lightIntensity * flicker;
    fcb.lightColor[0] = fp.lightColor[0];
    fcb.lightColor[1] = fp.lightColor[1] + 0.04f * std::sin(m_totalTime * 2.3f);
    fcb.lightColor[2] = fp.lightColor[2];
    fcb.logSettleF = m_settleProgress;
    std::memcpy(fcb.volMinF, kVolMin, sizeof(kVolMin));
    std::memcpy(fcb.volMaxF, kVolMax, sizeof(kVolMax));
    fcb.fireIntensityF = fp.intensity;
    fcb.raySteps = m_raySteps;
    fcb.bloomStrength = fp.bloomStrength;
    fcb.heatHazeStrength = fp.heatHazeStrength;
    fcb.renderScale = m_renderScale;
    fcb.starPos[0] = m_props.star[0];   fcb.starPos[1] = m_props.star[1];   fcb.starPos[2] = m_props.star[2];   fcb.starPos[3] = 0.0f;
    fcb.bunnyPos[0] = m_props.bunny[0]; fcb.bunnyPos[1] = m_props.bunny[1]; fcb.bunnyPos[2] = m_props.bunny[2]; fcb.bunnyPos[3] = 0.0f;
    fcb.clockPos[0] = m_props.clock[0]; fcb.clockPos[1] = m_props.clock[1]; fcb.clockPos[2] = m_props.clock[2]; fcb.clockPos[3] = 0.0f;
    for (int ci = 0; ci < 6; ++ci)
    {
        fcb.candlePos[ci][0] = m_props.candles[ci][0];
        fcb.candlePos[ci][1] = m_props.candles[ci][1];
        fcb.candlePos[ci][2] = m_props.candles[ci][2];
        fcb.candlePos[ci][3] = 0.0f;
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(m_ctx->Map(m_cbFrame.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
    {
        std::memcpy(mapped.pData, &fcb, sizeof(fcb));
        m_ctx->Unmap(m_cbFrame.Get(), 0);
    }

    // Common pipeline setup
    m_ctx->IASetInputLayout(nullptr);
    m_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_ctx->RSSetState(m_rsNoCull.Get());
    m_ctx->PSSetConstantBuffers(1, 1, m_cbFrame.GetAddressOf());
    m_ctx->VSSetConstantBuffers(1, 1, m_cbFrame.GetAddressOf());
    m_ctx->PSSetSamplers(0, 1, m_samplerLinear.GetAddressOf());

    auto setVP = [&](UINT vw, UINT vh) {
        D3D11_VIEWPORT vp{ 0, 0, static_cast<float>(vw), static_cast<float>(vh), 0.0f, 1.0f };
        m_ctx->RSSetViewports(1, &vp);
    };

    // Pass A: Scene SDF + Depth
    setVP(m_sceneWidth, m_sceneHeight);
    m_ctx->OMSetRenderTargets(1, m_sceneHDR.rtv.GetAddressOf(), m_sceneDSV.Get());
    m_ctx->OMSetDepthStencilState(m_dsWrite.Get(), 0);
    m_ctx->OMSetBlendState(m_blendOpaque.Get(), nullptr, 0xFFFFFFFF);
    m_ctx->VSSetShader(m_vsFullscreen.Get(), nullptr, 0);
    m_ctx->PSSetShader(m_psScene.Get(), nullptr, 0);
    m_ctx->Draw(3, 0);

    // Pass B: Volumetric Fire Raymarch (depth-tested against scene depth!)
    ID3D11RenderTargetView* nullRTV = nullptr;
    m_ctx->OMSetRenderTargets(1, &nullRTV, nullptr); // unbind DSV so we can read depth SRV
    UINT fw = std::max(32u, static_cast<UINT>(m_sceneWidth * m_renderScale));
    UINT fh = std::max(32u, static_cast<UINT>(m_sceneHeight * m_renderScale));
    setVP(fw, fh);
    float clearZero[4] = { 0, 0, 0, 0 };
    m_ctx->ClearRenderTargetView(m_fireHDR.rtv.Get(), clearZero);
    m_ctx->OMSetRenderTargets(1, m_fireHDR.rtv.GetAddressOf(), nullptr);
    m_ctx->OMSetDepthStencilState(m_dsDisabled.Get(), 0);
    ID3D11ShaderResourceView* fireSRVs[4] = { m_temp[0].srv.Get(), m_fuel[0].srv.Get(), m_smoke[0].srv.Get(), m_sceneDepthSRV.Get() };
    m_ctx->PSSetShaderResources(0, 4, fireSRVs);
    m_ctx->PSSetShader(m_psFireRaymarch.Get(), nullptr, 0);
    m_ctx->Draw(3, 0);

    // Pass C: Sparks additive onto fire HDR target
    m_ctx->OMSetBlendState(m_blendAdditive.Get(), nullptr, 0xFFFFFFFF);
    m_ctx->VSSetShader(m_vsSparks.Get(), nullptr, 0);
    m_ctx->PSSetShader(m_psSparks.Get(), nullptr, 0);
    m_ctx->VSSetShaderResources(4, 1, m_sparkSRV.GetAddressOf());
    m_ctx->DrawInstanced(6, m_sparkCount, 0, 0);

    ID3D11ShaderResourceView* nullSRVs[7] = {};
    m_ctx->PSSetShaderResources(0, 7, nullSRVs);
    m_ctx->VSSetShaderResources(4, 1, nullSRVs);

    // Pass C2: 3D Ultra-Realistic Glass Snow Globes onto Scene HDR (before Bloom + ACES!)
    if (m_globeCount > 0 && m_globeSRV && m_globeIconSRV)
    {
        setVP(m_sceneWidth, m_sceneHeight);
        m_ctx->OMSetRenderTargets(1, m_sceneHDR.rtv.GetAddressOf(), nullptr);
        m_ctx->OMSetDepthStencilState(m_dsDisabled.Get(), 0);
        m_ctx->OMSetBlendState(m_blendAlpha.Get(), nullptr, 0xFFFFFFFF);
        m_ctx->VSSetShader(m_vsGlobes.Get(), nullptr, 0);
        m_ctx->PSSetShader(m_psGlobes.Get(), nullptr, 0);
        m_ctx->VSSetShaderResources(5, 1, m_globeSRV.GetAddressOf());
        m_ctx->PSSetShaderResources(3, 1, m_sceneDepthSRV.GetAddressOf());
        m_ctx->PSSetShaderResources(5, 1, m_globeSRV.GetAddressOf());
        m_ctx->PSSetShaderResources(6, 1, m_globeIconSRV.GetAddressOf());
        m_ctx->DrawInstanced(6, m_globeCount, 0, 0);
        m_ctx->PSSetShaderResources(0, 7, nullSRVs);
        m_ctx->VSSetShaderResources(5, 1, nullSRVs);
    }

    m_ctx->OMSetBlendState(m_blendOpaque.Get(), nullptr, 0xFFFFFFFF);

    // Pass D: Bloom threshold (half scene res)
    setVP(m_sceneWidth / 2, m_sceneHeight / 2);
    m_ctx->VSSetShader(m_vsFullscreen.Get(), nullptr, 0);
    m_ctx->OMSetRenderTargets(1, m_bloomA.rtv.GetAddressOf(), nullptr);
    ID3D11ShaderResourceView* threshSRVs[2] = { m_sceneHDR.srv.Get(), m_fireHDR.srv.Get() };
    m_ctx->PSSetShaderResources(0, 2, threshSRVs);
    m_ctx->PSSetShader(m_psBloomThreshold.Get(), nullptr, 0);
    m_ctx->Draw(3, 0);

    // Pass E: Bloom Blur H
    m_ctx->PSSetShaderResources(0, 2, nullSRVs);
    m_ctx->OMSetRenderTargets(1, m_bloomB.rtv.GetAddressOf(), nullptr);
    m_ctx->PSSetShaderResources(2, 1, m_bloomA.srv.GetAddressOf());
    m_ctx->PSSetShader(m_psBloomBlurH.Get(), nullptr, 0);
    m_ctx->Draw(3, 0);

    // Pass F: Bloom Blur V
    m_ctx->PSSetShaderResources(2, 1, nullSRVs);
    m_ctx->OMSetRenderTargets(1, m_bloomA.rtv.GetAddressOf(), nullptr);
    m_ctx->PSSetShaderResources(2, 1, m_bloomB.srv.GetAddressOf());
    m_ctx->PSSetShader(m_psBloomBlurV.Get(), nullptr, 0);
    m_ctx->Draw(3, 0);

    // Pass G: Composite + ACES + Heat Haze + Dither -> Backbuffer
    setVP(m_width, m_height);
    m_ctx->OMSetRenderTargets(1, m_backBufferRTV.GetAddressOf(), nullptr);
    ID3D11ShaderResourceView* compSRVs[3] = { m_sceneHDR.srv.Get(), m_fireHDR.srv.Get(), m_bloomA.srv.Get() };
    m_ctx->PSSetShaderResources(0, 3, compSRVs);
    m_ctx->PSSetShader(m_psComposite.Get(), nullptr, 0);
    m_ctx->Draw(3, 0);
    m_ctx->PSSetShaderResources(0, 3, nullSRVs);

    UINT syncInterval = (m_isWallpaper && GetTargetFps(m_settings.fpsLimit) > 0) ? 0u : 1u;
    HRESULT hr = m_swapChain->Present(syncInterval, 0);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
    {
        Shutdown();
        m_deviceOk = CreateDeviceAndResources();
        return;
    }

    // Secondary monitors
    for (auto& sec : m_secondaries)
    {
        if (m_settings.otherMonitors == OtherMonitorsMode::Black)
        {
            float blk[4] = { 0, 0, 0, 1 };
            m_ctx->ClearRenderTargetView(sec.rtv.Get(), blk);
        }
        else
        {
            setVP(sec.width, sec.height);
            m_ctx->OMSetRenderTargets(1, sec.rtv.GetAddressOf(), nullptr);
            m_ctx->PSSetShader(m_psBrickGlow.Get(), nullptr, 0);
            m_ctx->Draw(3, 0);
        }
        sec.swapChain->Present(0, 0);
    }

    if (m_isWallpaper && m_frameQuery)
    {
        m_ctx->End(m_frameQuery.Get());
        m_ctx->Flush();
        m_frameQueryPending = true;
    }
}

void FireplaceRenderer::SetSnowGlobes(const std::vector<SnowGlobeRenderItem>& items, const std::vector<uint8_t>& iconAtlasRGBA, UINT iconSize, UINT iconCount)
{
    if (!m_deviceOk || !m_device || items.empty() || iconCount == 0 || iconSize == 0)
    {
        ClearSnowGlobes();
        return;
    }

    // Create Texture2DArray for all desktop icons
    D3D11_TEXTURE2D_DESC td{};
    td.Width = iconSize;
    td.Height = iconSize;
    td.MipLevels = 1;
    td.ArraySize = iconCount;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    const UINT sliceBytes = iconSize * iconSize * 4;
    if (iconAtlasRGBA.size() < static_cast<size_t>(sliceBytes) * iconCount)
    {
        ClearSnowGlobes();
        return;
    }

    std::vector<D3D11_SUBRESOURCE_DATA> srds(iconCount);
    for (UINT i = 0; i < iconCount; ++i)
    {
        srds[i].pSysMem = iconAtlasRGBA.data() + static_cast<size_t>(i) * sliceBytes;
        srds[i].SysMemPitch = iconSize * 4;
        srds[i].SysMemSlicePitch = sliceBytes;
    }

    m_globeIconSRV.Reset();
    m_globeIconArray.Reset();
    if (FAILED(m_device->CreateTexture2D(&td, srds.data(), m_globeIconArray.ReleaseAndGetAddressOf())))
    {
        ClearSnowGlobes();
        return;
    }

    D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
    srvd.Format = td.Format;
    srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    srvd.Texture2DArray.MipLevels = 1;
    srvd.Texture2DArray.ArraySize = iconCount;
    if (FAILED(m_device->CreateShaderResourceView(m_globeIconArray.Get(), &srvd, m_globeIconSRV.ReleaseAndGetAddressOf())))
    {
        ClearSnowGlobes();
        return;
    }

    UpdateSnowGlobeStates(items);
}

void FireplaceRenderer::UpdateSnowGlobeStates(const std::vector<SnowGlobeRenderItem>& items)
{
    if (!m_deviceOk || !m_device || !m_ctx)
        return;

    m_globeCount = static_cast<UINT>(items.size());
    if (m_globeCount == 0)
        return;

    if (m_globeCount > m_globeCapacity || !m_globeBuf)
    {
        m_globeCapacity = std::max(m_globeCount, 64u);
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = sizeof(SnowGlobeRenderItem) * m_globeCapacity;
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        bd.StructureByteStride = sizeof(SnowGlobeRenderItem);
        if (FAILED(m_device->CreateBuffer(&bd, nullptr, m_globeBuf.ReleaseAndGetAddressOf())))
        {
            m_globeCount = 0;
            return;
        }

        D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
        srvd.Format = DXGI_FORMAT_UNKNOWN;
        srvd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
        srvd.Buffer.NumElements = m_globeCapacity;
        if (FAILED(m_device->CreateShaderResourceView(m_globeBuf.Get(), &srvd, m_globeSRV.ReleaseAndGetAddressOf())))
        {
            m_globeCount = 0;
            return;
        }
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(m_ctx->Map(m_globeBuf.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
    {
        std::memcpy(mapped.pData, items.data(), sizeof(SnowGlobeRenderItem) * m_globeCount);
        m_ctx->Unmap(m_globeBuf.Get(), 0);
    }
}

void FireplaceRenderer::ClearSnowGlobes()
{
    m_globeCount = 0;
    m_globeCapacity = 0;
    m_globeSRV.Reset();
    m_globeBuf.Reset();
    m_globeIconSRV.Reset();
    m_globeIconArray.Reset();
}

void FireplaceRenderer::Shutdown()
{
    ClearSnowGlobes();
    m_secondaries.clear();
    m_sceneHDR = {};
    m_fireHDR = {};
    m_bloomA = {};
    m_bloomB = {};
    m_sceneDepthSRV.Reset();
    m_sceneDSV.Reset();
    m_sceneDepthTex.Reset();
    m_sparkUAV.Reset();
    m_sparkSRV.Reset();
    m_sparkBuf.Reset();
    for (int i = 0; i < 2; ++i)
    {
        m_vel[i] = {}; m_temp[i] = {}; m_fuel[i] = {}; m_smoke[i] = {}; m_press[i] = {};
    }
    m_div = {}; m_curl = {};
    m_frameQuery.Reset();
    m_frameQueryPending = false;
    m_backBufferRTV.Reset();
    m_swapChain.Reset();
    m_ctx.Reset();
    m_device.Reset();
    m_deviceOk = false;
}
