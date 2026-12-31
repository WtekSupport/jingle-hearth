#ifndef COMMON_HLSLI
#define COMMON_HLSLI

cbuffer SimParams : register(b0)
{
    uint3  gGridSize;
    float  gDt;
    float  gSimTime;
    float  gFireIntensity;     // 0.65 (smoldering), 1.0 (calm), 1.35 (bright)
    float  gBurstStrength;     // >0 on crackle/log settle
    float  gLogSettle;         // 0..1 gentle shift during settling cycle
    float3 gBurstPos;          // world-space burst origin
    uint   gSparkCount;
    float3 gVolMin;
    float  gVorticityEps;
    float3 gVolMax;
    float  gDissipation;
};

cbuffer FrameParams : register(b1)
{
    float2 gResolution;
    float2 gInvResolution;
    float  gTime;
    float  gAspect;
    float  gDecorEnabled;
    float  gClockEnabled;
    float3 gCameraPos;
    float  gClockHourAngle;
    float3 gCameraRight;
    float  gClockMinAngle;
    float3 gCameraUp;
    float  gClockSecAngle;
    float3 gCameraFwd;
    float  gFovScale;
    float3 gLightPos;
    float  gLightIntensity;
    float3 gLightColor;
    float  gLogSettleF;
    float3 gVolMinF;
    float  gFireIntensityF;
    float3 gVolMaxF;
    uint   gRaySteps;
    float  gBloomStrength;
    float  gHeatHazeStrength;
    float  gRenderScale;
    float  gPad0;
    float4 gStarPos;
    float4 gBunnyPos;
    float4 gClockPos;
    float4 gCandlePos[6];
};

struct Spark
{
    float3 pos;
    float  life;
    float3 vel;
    float  maxLife;
    float  heat;
    float  seed;
    float  size;
    float  pad;
};

// --- Hashing & Noise ---
float Hash11(float p)
{
    p = frac(p * 0.1031);
    p *= p + 33.33;
    p *= p + p;
    return frac(p);
}

float Hash21(float2 p)
{
    float3 p3 = frac(float3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return frac((p3.x + p3.y) * p3.z);
}

float Hash31(float3 p3)
{
    p3 = frac(p3 * 0.1031);
    p3 += dot(p3, p3.zyx + 31.32);
    return frac((p3.x + p3.y) * p3.z);
}

float3 Hash33(float3 p3)
{
    p3 = frac(p3 * float3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yxz + 33.33);
    return frac((p3.xxy + p3.yxx) * p3.zyx);
}

float ValueNoise3D(float3 p)
{
    float3 i = floor(p);
    float3 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);

    float n000 = Hash31(i + float3(0,0,0));
    float n100 = Hash31(i + float3(1,0,0));
    float n010 = Hash31(i + float3(0,1,0));
    float n110 = Hash31(i + float3(1,1,0));
    float n001 = Hash31(i + float3(0,0,1));
    float n101 = Hash31(i + float3(1,0,1));
    float n011 = Hash31(i + float3(0,1,1));
    float n111 = Hash31(i + float3(1,1,1));

    float nx00 = lerp(n000, n100, f.x);
    float nx10 = lerp(n010, n110, f.x);
    float nx01 = lerp(n001, n101, f.x);
    float nx11 = lerp(n011, n111, f.x);

    float nxy0 = lerp(nx00, nx10, f.y);
    float nxy1 = lerp(nx01, nx11, f.y);

    return lerp(nxy0, nxy1, f.z);
}

float Fbm3D(float3 p)
{
    float sum = 0.0;
    float amp = 0.5;
    float freq = 1.0;
    [loop]
    for (int i = 0; i < 4; ++i)
    {
        sum += amp * ValueNoise3D(p * freq);
        freq *= 2.03;
        amp *= 0.5;
    }
    return sum;
}

float3 CurlNoise3D(float3 p)
{
    const float e = 0.08;
    float3 dx = float3(e, 0, 0);
    float3 dy = float3(0, e, 0);
    float3 dz = float3(0, 0, e);

    float px = ValueNoise3D(p + dx) - ValueNoise3D(p - dx);
    float py = ValueNoise3D(p + dy) - ValueNoise3D(p - dy);
    float pz = ValueNoise3D(p + dz) - ValueNoise3D(p - dz);

    float3 q = p + float3(17.3, 9.2, 23.7);
    float qx = ValueNoise3D(q + dx) - ValueNoise3D(q - dx);
    float qy = ValueNoise3D(q + dy) - ValueNoise3D(q - dy);
    float qz = ValueNoise3D(q + dz) - ValueNoise3D(q - dz);

    return float3(
        (pz - qy),
        (qx - pz),
        (py - qx)
    ) / (2.0 * e);
}

// --- SDF primitives ---
float sdCapsule(float3 p, float3 a, float3 b, float r)
{
    float3 pa = p - a, ba = b - a;
    float h = clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0);
    return length(pa - ba * h) - r;
}

float sdBox(float3 p, float3 b)
{
    float3 q = abs(p) - b;
    return length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0);
}

float sdRoundBox(float3 p, float3 b, float r)
{
    return sdBox(p, b) - r;
}

float sdCylinderY(float3 p, float h, float r)
{
    float2 d = abs(float2(length(p.xz), p.y)) - float2(r, h);
    return min(max(d.x, d.y), 0.0) + length(max(d, 0.0));
}

float smin(float a, float b, float k)
{
    float h = clamp(0.5 + 0.5 * (b - a) / k, 0.0, 1.0);
    return lerp(b, a, h) - k * h * (1.0 - h);
}

// --- Shared log layout (5 logs on wrought-iron grate) ---
// Used identically in both fire_sim.hlsl (injection) and scene.hlsl (rendering).
void GetLogParams(int i, float settle, out float3 a, out float3 b, out float r)
{
    float s = settle * 0.06;
    if (i == 0) // Bottom back horizontal
    {
        a = float3(-0.62, 0.16, -0.14);
        b = float3( 0.58, 0.18, -0.10);
        r = 0.095;
    }
    else if (i == 1) // Bottom front horizontal
    {
        a = float3(-0.56, 0.15,  0.14);
        b = float3( 0.54, 0.17,  0.10);
        r = 0.088;
    }
    else if (i == 2) // Middle left leaning diagonally
    {
        a = float3(-0.42, 0.24 - s * 0.5,  0.12);
        b = float3( 0.12, 0.54 - s,       -0.08);
        r = 0.082;
    }
    else if (i == 3) // Middle right leaning diagonally
    {
        a = float3( 0.44, 0.24,  0.08);
        b = float3(-0.10, 0.56, -0.06);
        r = 0.085;
    }
    else // Top center log (settles slightly during cycle)
    {
        a = float3(-0.34, 0.34 - s,  0.02);
        b = float3( 0.32, 0.42 - s * 0.8, -0.16);
        r = 0.072;
    }
}

// --- ACES Filmic Tone Mapping ---
float3 ACESFilm(float3 x)
{
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

// --- Temperature to realistic fireplace flame color ---
float3 FireBlackbody(float temp, float fuel)
{
    // temp normalized ~ 0..2.2
    float t = saturate(temp * 0.65);
    float3 c0 = float3(0.18, 0.015, 0.002); // dark crimson edge
    float3 c1 = float3(0.95, 0.22, 0.015);  // deep ember orange-red
    float3 c2 = float3(1.85, 0.72, 0.09);   // warm golden orange
    float3 c3 = float3(2.8,  1.85, 0.75);   // bright yellow-white core
    float3 c4 = float3(3.4,  2.9,  2.2);    // incandescent heart

    float3 col;
    if (t < 0.25)
        col = lerp(c0, c1, t / 0.25);
    else if (t < 0.55)
        col = lerp(c1, c2, (t - 0.25) / 0.30);
    else if (t < 0.82)
        col = lerp(c2, c3, (t - 0.55) / 0.27);
    else
        col = lerp(c3, c4, (t - 0.82) / 0.18);

    // Subtle faint blue tongue at very hot fuel-rich base
    float blueMask = smoothstep(0.55, 0.95, fuel) * smoothstep(0.65, 1.35, temp) * 0.16;
    col = lerp(col, float3(0.28, 0.52, 1.95), blueMask);

    return col;
}

#endif
