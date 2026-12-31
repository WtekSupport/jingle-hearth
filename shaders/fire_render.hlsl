#include "common.hlsli"

Texture3D<float>    tTemp     : register(t0);
Texture3D<float>    tFuel     : register(t1);
Texture3D<float>    tSmoke    : register(t2);
Texture2D<float>    tDepth    : register(t3);
StructuredBuffer<Spark> tSparks : register(t4);

SamplerState sLinearClamp : register(s0);

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

// Ray-AABB intersection
bool IntersectBox(float3 ro, float3 rd, float3 bMin, float3 bMax, out float t0, out float t1)
{
    float3 invD = 1.0 / rd;
    float3 tMin = (bMin - ro) * invD;
    float3 tMax = (bMax - ro) * invD;
    float3 tSmall = min(tMin, tMax);
    float3 tLarge = max(tMin, tMax);
    t0 = max(max(tSmall.x, tSmall.y), tSmall.z);
    t1 = min(min(tLarge.x, tLarge.y), tLarge.z);
    return t1 > max(t0, 0.0);
}

// ------------------------------------------------------------
// Volumetric Fire Raymarching (depth-tested against logs/grate)
// ------------------------------------------------------------
float4 PSFireRaymarch(VSOut input) : SV_Target0
{
    float2 ndc = input.uv * 2.0 - 1.0;
    ndc.y = -ndc.y;

    float3 ro = gCameraPos;
    float3 rd = normalize(gCameraFwd + ndc.x * gAspect * gFovScale * gCameraRight + ndc.y * gFovScale * gCameraUp);

    float t0, t1;
    if (!IntersectBox(ro, rd, gVolMinF, gVolMaxF, t0, t1))
        return float4(0, 0, 0, 0);

    // Respect scene depth so flames curl behind and in front of logs!
    float sceneDepth = tDepth.SampleLevel(sLinearClamp, input.uv, 0) * 12.0;
    t0 = max(t0, 0.0);
    t1 = min(t1, sceneDepth);
    if (t1 <= t0)
        return float4(0, 0, 0, 0);

    uint steps = max(gRaySteps, 24u);
    float stepLen = (t1 - t0) / float(steps);
    float jitter = Hash21(input.pos.xy + frac(gTime * 13.7));
    float t = t0 + jitter * stepLen;

    float3 volSize = max(gVolMaxF - gVolMinF, float3(0.01, 0.01, 0.01));
    float3 accumCol = float3(0, 0, 0);
    float transmittance = 1.0;

    [loop]
    for (uint i = 0; i < steps; ++i)
    {
        float3 p = ro + rd * t;
        float3 uvw = (p - gVolMinF) / volSize;

        // Add subtle fine curl-noise displacement for crisp organic wisps (no blocky grid!)
        float3 curlOff = CurlNoise3D(p * 6.2 + float3(0.0, -gTime * 1.45, 0.0)) * 0.022;
        float3 sUVW = saturate(uvw + curlOff);

        float temp  = tTemp.SampleLevel(sLinearClamp, sUVW, 0);
        float fuel  = tFuel.SampleLevel(sLinearClamp, sUVW, 0);
        float smoke = tSmoke.SampleLevel(sLinearClamp, sUVW, 0);

        if (temp > 0.04 || smoke > 0.05)
        {
            // Emission from flame temperature (deep ember licks when smoldering, blazing core when large)
            float tempGain = lerp(0.82, 1.32, saturate(gFireIntensityF / 1.5));
            float fireDens = smoothstep(0.08, 0.50, temp) * lerp(1.15, 2.25, saturate(gFireIntensityF / 1.5));
            float3 fireCol = FireBlackbody(temp * tempGain, fuel);
            float emitAmt = fireDens * stepLen * 4.25;

            accumCol += transmittance * fireCol * emitAmt;

            // Gentle smoke scattering / absorption at flame tips
            float smokeExt = smoke * 0.65 * stepLen;
            float3 smokeCol = float3(0.05, 0.032, 0.022) + gLightColor * 0.04 * saturate(temp);
            accumCol += transmittance * smokeCol * smokeExt;

            transmittance *= exp(-(smokeExt + fireDens * stepLen * 0.48));
            if (transmittance < 0.02) break;
        }

        t += stepLen;
    }

    float alpha = saturate(1.0 - transmittance);
    return float4(accumCol, alpha);
}

// ------------------------------------------------------------
// GPU Sparks rendering (instanced camera-facing streaks)
// ------------------------------------------------------------
struct SparkVSOut
{
    float4 pos   : SV_POSITION;
    float2 uv    : TEXCOORD0;
    float3 color : COLOR0;
    float  alpha : TEXCOORD1;
};

SparkVSOut VSSparks(uint vid : SV_VertexID, uint iid : SV_InstanceID)
{
    SparkVSOut o;
    Spark sp = tSparks[iid];

    float lifeNorm = saturate(sp.life / max(sp.maxLife, 0.001));
    if (lifeNorm <= 0.01 || sp.heat <= 0.02)
    {
        o.pos = float4(2, 2, 2, 1);
        o.uv = float2(0, 0);
        o.color = float3(0, 0, 0);
        o.alpha = 0;
        return o;
    }

    // Quad corners (2 triangles = 6 verts)
    static const float2 corners[6] = {
        float2(-1, -1), float2(1, -1), float2(-1, 1),
        float2(-1,  1), float2(1, -1), float2( 1, 1)
    };
    float2 c = corners[vid];

    // Orient streak slightly along velocity vector
    float3 vDir = sp.vel;
    float speed = length(vDir);
    float3 up = (speed > 0.05) ? (vDir / speed) : gCameraUp;
    float3 right = normalize(cross(up, gCameraFwd));
    float stretch = clamp(1.0 + speed * 1.4, 1.0, 4.2);

    float3 worldPos = sp.pos + right * (c.x * sp.size) + up * (c.y * sp.size * stretch);

    // Project with same pinhole camera basis as raymarcher
    float3 rel = worldPos - gCameraPos;
    float z = dot(rel, gCameraFwd);
    if (z <= 0.1)
    {
        o.pos = float4(2, 2, 2, 1);
        o.uv = float2(0, 0);
        o.color = float3(0, 0, 0);
        o.alpha = 0;
        return o;
    }

    float x = dot(rel, gCameraRight) / (z * gFovScale * gAspect);
    float y = dot(rel, gCameraUp)    / (z * gFovScale);
    o.pos = float4(x, y, saturate(z / 12.0), 1.0);
    o.uv = c;

    float fade = smoothstep(0.0, 0.25, lifeNorm) * smoothstep(1.0, 0.85, lifeNorm);
    o.color = FireBlackbody(sp.heat * 1.1, 0.0) * 1.85;
    o.alpha = fade;
    return o;
}

float4 PSSparks(SparkVSOut input) : SV_Target0
{
    float d2 = dot(input.uv, input.uv);
    float glow = exp(-d2 * 4.5) * input.alpha;
    return float4(input.color * glow, glow);
}
