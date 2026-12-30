#include "common.hlsli"

Texture2D<float4> tScene : register(t0);
Texture2D<float4> tFire  : register(t1);
Texture2D<float4> tBloom : register(t2);

SamplerState sLinearClamp : register(s0);

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float4 PSBloomThreshold(VSOut input) : SV_Target0
{
    float3 col = tScene.SampleLevel(sLinearClamp, input.uv, 0).rgb
               + tFire.SampleLevel(sLinearClamp, input.uv, 0).rgb;
    float luma = dot(col, float3(0.2126, 0.7152, 0.0722));
    float soft = smoothstep(0.85, 2.2, luma);
    return float4(col * soft, 1.0);
}

static const float kWeights[5] = { 0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216 };

float4 PSBloomBlurH(VSOut input) : SV_Target0
{
    float2 texel = gInvResolution * 2.0; // bloom RT is half res
    float3 sum = tBloom.SampleLevel(sLinearClamp, input.uv, 0).rgb * kWeights[0];
    [unroll]
    for (int i = 1; i < 5; ++i)
    {
        float2 off = float2(texel.x * i * 1.6, 0.0);
        sum += tBloom.SampleLevel(sLinearClamp, input.uv + off, 0).rgb * kWeights[i];
        sum += tBloom.SampleLevel(sLinearClamp, input.uv - off, 0).rgb * kWeights[i];
    }
    return float4(sum, 1.0);
}

float4 PSBloomBlurV(VSOut input) : SV_Target0
{
    float2 texel = gInvResolution * 2.0;
    float3 sum = tBloom.SampleLevel(sLinearClamp, input.uv, 0).rgb * kWeights[0];
    [unroll]
    for (int i = 1; i < 5; ++i)
    {
        float2 off = float2(0.0, texel.y * i * 1.6);
        sum += tBloom.SampleLevel(sLinearClamp, input.uv + off, 0).rgb * kWeights[i];
        sum += tBloom.SampleLevel(sLinearClamp, input.uv - off, 0).rgb * kWeights[i];
    }
    return float4(sum, 1.0);
}

float4 PSComposite(VSOut input) : SV_Target0
{
    float2 uv = input.uv;

    // Subtle rising heat-haze distortion just above the fire
    float hazeMask = smoothstep(0.72, 0.42, uv.y) * smoothstep(0.16, 0.36, uv.y)
                   * smoothstep(0.38, 0.16, abs(uv.x - 0.5));
    float2 hazeOff = float2(
        sin(uv.y * 55.0 - gTime * 4.8 + uv.x * 18.0) * 0.0014,
        cos(uv.x * 42.0 - gTime * 3.6) * 0.0007
    ) * hazeMask * gHeatHazeStrength * gFireIntensityF;

    float3 sceneCol = tScene.SampleLevel(sLinearClamp, uv + hazeOff, 0).rgb;
    float4 fireSample = tFire.SampleLevel(sLinearClamp, uv, 0);
    float3 bloomCol = tBloom.SampleLevel(sLinearClamp, uv, 0).rgb;

    // Composite volumetric fire over scene (additive emission + smoke absorption)
    float3 hdr = sceneCol * (1.0 - fireSample.a * 0.35) + fireSample.rgb + bloomCol * gBloomStrength;

    // Subtle cozy vignette
    float2 v = uv - 0.5;
    float vig = 1.0 - dot(v, v) * 0.52;
    hdr *= vig;

    // ACES Filmic tone mapping + sRGB gamma
    float3 mapped = ACESFilm(hdr * 0.92);
    float3 srgb = pow(max(mapped, 0.0), 1.0 / 2.2);

    // Anti-banding dithering in dark shadows
    float dither = (Hash21(input.pos.xy + frac(gTime * 7.1)) - 0.5) * (1.0 / 255.0);
    return float4(saturate(srgb + dither), 1.0);
}
