#include "common.hlsli"

// Bindings for ping-pong fluid simulation
Texture3D<float4>   tVelIn      : register(t0);
Texture3D<float>    tTempIn     : register(t1);
Texture3D<float>    tFuelIn     : register(t2);
Texture3D<float>    tSmokeIn    : register(t3);
Texture3D<float>    tDiv        : register(t4);
Texture3D<float>    tPressIn    : register(t5);
Texture3D<float4>   tCurl       : register(t6);

RWTexture3D<float4> uVelOut     : register(u0);
RWTexture3D<float>  uTempOut    : register(u1);
RWTexture3D<float>  uFuelOut    : register(u2);
RWTexture3D<float>  uSmokeOut   : register(u3);
RWTexture3D<float>  uDivOut     : register(u4);
RWTexture3D<float>  uPressOut   : register(u5);
RWTexture3D<float4> uCurlOut    : register(u6);

RWStructuredBuffer<Spark> uSparks : register(u7);

SamplerState sLinearClamp : register(s0);

float3 GridToWorld(int3 idx)
{
    float3 uvw = (float3(idx) + 0.5) / float3(gGridSize);
    return lerp(gVolMin, gVolMax, uvw);
}

int3 ClampGrid(int3 c)
{
    return clamp(c, int3(0, 0, 0), int3(gGridSize) - 1);
}

// ------------------------------------------------------------
// 1. Inject fuel, temperature, smoke & slight swirl near logs
// ------------------------------------------------------------
[numthreads(8, 8, 4)]
void CSInject(uint3 id : SV_DispatchThreadID)
{
    if (any(id >= gGridSize)) return;
    int3 c = int3(id);

    float4 vel   = tVelIn.Load(int4(c, 0));
    float  temp  = tTempIn.Load(int4(c, 0));
    float  fuel  = tFuelIn.Load(int4(c, 0));
    float  smoke = tSmokeIn.Load(int4(c, 0));

    float3 p = GridToWorld(c);

    // Distance to burning log surfaces
    float minD = 10.0;
    [loop]
    for (int i = 0; i < 5; ++i)
    {
        float3 a, b; float r;
        GetLogParams(i, gLogSettle, a, b, r);
        float d = sdCapsule(p, a, b, r);
        minD = min(minD, d);
    }

    // Animated organic burning zones so flames never loop or look uniform
    float n1 = Fbm3D(p * 3.8 + float3(gSimTime * 0.42, -gSimTime * 1.15, gSimTime * 0.27));
    float n2 = ValueNoise3D(p * 8.2 + float3(-gSimTime * 0.65, -gSimTime * 2.1, gSimTime * 0.51));
    float pulse = 0.85 + 0.20 * sin(gSimTime * 0.73 + p.x * 2.4) + 0.14 * sin(gSimTime * 1.91 - p.z * 3.1);

    // Ember bed glow at bottom
    float bedMask = smoothstep(0.18, 0.02, p.y) * smoothstep(0.68, 0.18, abs(p.x)) * smoothstep(0.38, 0.05, abs(p.z));
    float logHeightCut = lerp(0.30, 0.68, saturate(gFireIntensity / 1.4));
    float logMask = smoothstep(0.11, -0.02, minD) * smoothstep(logHeightCut, 0.05, p.y);

    float burnZone = max(logMask * smoothstep(0.28, 0.72, n1 * 0.7 + n2 * 0.3),
                         bedMask * 0.65 * smoothstep(0.32, 0.78, n1));

    // Distinct energy range across Smoldering embers / Medium / Large
    float intensity = gFireIntensity * pulse;
    float maxFuel = lerp(0.42, 2.6, saturate(gFireIntensity / 1.5));
    float maxTemp = lerp(0.68, 2.9, saturate(gFireIntensity / 1.5));

    if (burnZone > 0.01)
    {
        float addFuel = burnZone * intensity * gDt * 4.2;
        float addTemp = burnZone * intensity * gDt * 5.6;
        fuel = min(fuel + addFuel, maxFuel);
        temp = min(temp + addTemp, maxTemp);
        vel.y += burnZone * intensity * gDt * 2.15;
        vel.xz += (CurlNoise3D(p * 2.8 + float3(0, -gSimTime * 0.8, 0)).xz) * burnZone * gDt * (0.4 + 0.8 * saturate(gFireIntensity));
    }

    // Crackle / log settle heat burst
    if (gBurstStrength > 0.001)
    {
        float bd = length(p - gBurstPos);
        float bm = smoothstep(0.35, 0.0, bd) * gBurstStrength;
        temp = min(temp + bm * 1.2, 2.6);
        fuel = min(fuel + bm * 0.8, 2.2);
        vel.y += bm * 2.2;
    }

    // Soft side/back boundary damping
    float3 uvw = (float3(c) + 0.5) / float3(gGridSize);
    float wallMask = smoothstep(0.0, 0.07, uvw.x) * smoothstep(1.0, 0.93, uvw.x)
                   * smoothstep(0.0, 0.08, uvw.z) * smoothstep(1.0, 0.92, uvw.z);
    vel.xz *= wallMask;

    uVelOut[c]   = vel;
    uTempOut[c]  = temp;
    uFuelOut[c]  = fuel;
    uSmokeOut[c] = smoke;
}

// ------------------------------------------------------------
// 2. Compute curl & apply vorticity confinement
// ------------------------------------------------------------
[numthreads(8, 8, 4)]
void CSVorticity(uint3 id : SV_DispatchThreadID)
{
    if (any(id >= gGridSize)) return;
    int3 c = int3(id);

    float3 vL = tVelIn.Load(int4(ClampGrid(c - int3(1,0,0)), 0)).xyz;
    float3 vR = tVelIn.Load(int4(ClampGrid(c + int3(1,0,0)), 0)).xyz;
    float3 vD = tVelIn.Load(int4(ClampGrid(c - int3(0,1,0)), 0)).xyz;
    float3 vU = tVelIn.Load(int4(ClampGrid(c + int3(0,1,0)), 0)).xyz;
    float3 vB = tVelIn.Load(int4(ClampGrid(c - int3(0,0,1)), 0)).xyz;
    float3 vF = tVelIn.Load(int4(ClampGrid(c + int3(0,0,1)), 0)).xyz;

    float3 curl;
    curl.x = 0.5 * ((vU.z - vD.z) - (vF.y - vB.y));
    curl.y = 0.5 * ((vF.x - vB.x) - (vR.z - vL.z));
    curl.z = 0.5 * ((vR.y - vL.y) - (vU.x - vD.x));

    float mag = length(curl);
    uCurlOut[c] = float4(curl, mag);

    // Local gradient estimate for confinement
    float3 grad = float3(
        abs(vR.y) - abs(vL.y),
        abs(vU.x) - abs(vD.x),
        abs(vF.x) - abs(vB.x)
    );
    float gl = length(grad) + 1e-5;
    float3 N = grad / gl;
    float3 force = cross(N, curl) * gVorticityEps;

    float4 vel = tVelIn.Load(int4(c, 0));
    float temp = tTempIn.Load(int4(c, 0));
    // Stronger vorticity where fire is active
    vel.xyz += force * gDt * saturate(temp * 1.15);
    uVelOut[c] = vel;
}

// ------------------------------------------------------------
// 3. Advect velocity + buoyancy force
// ------------------------------------------------------------
[numthreads(8, 8, 4)]
void CSAdvectVel(uint3 id : SV_DispatchThreadID)
{
    if (any(id >= gGridSize)) return;
    int3 c = int3(id);

    float3 invSize = 1.0 / float3(gGridSize);
    float3 uvw = (float3(c) + 0.5) * invSize;
    float3 vel = tVelIn.Load(int4(c, 0)).xyz;
    float3 prevUVW = uvw - vel * gDt * float3(0.58, 0.42, 0.85);

    float3 advVel = tVelIn.SampleLevel(sLinearClamp, prevUVW, 0).xyz;
    float  temp   = tTempIn.Load(int4(c, 0));
    float  smoke  = tSmokeIn.Load(int4(c, 0));

    // Buoyancy pushes hot flame upward; smoke drags slightly
    float buoyScale = lerp(0.55, 1.35, saturate(gFireIntensity / 1.5));
    float buoy = temp * (2.65 * buoyScale) - smoke * 0.22;
    advVel.y += buoy * gDt;

    // Subtle horizontal air draft / swirl so flame tips dance organically
    float3 p = GridToWorld(c);
    float draft = sin(gSimTime * 0.55 + p.y * 2.2) * 0.14 + sin(gSimTime * 1.17 - p.y * 3.5) * 0.08;
    advVel.x += draft * gDt;

    // Damping
    advVel *= (1.0 - saturate(gDt * 0.65));

    // Boundary conditions
    if (c.x <= 0 || c.x >= int(gGridSize.x) - 1) advVel.x = 0;
    if (c.y <= 0) advVel.y = max(0.0, advVel.y);
    if (c.z <= 0 || c.z >= int(gGridSize.z) - 1) advVel.z = 0;

    uVelOut[c] = float4(advVel, 0.0);
}

// ------------------------------------------------------------
// 4. Advect temperature, fuel, smoke + combustion reaction
// ------------------------------------------------------------
[numthreads(8, 8, 4)]
void CSAdvectScalars(uint3 id : SV_DispatchThreadID)
{
    if (any(id >= gGridSize)) return;
    int3 c = int3(id);

    float3 invSize = 1.0 / float3(gGridSize);
    float3 uvw = (float3(c) + 0.5) * invSize;
    float3 vel = tVelIn.Load(int4(c, 0)).xyz;
    float3 prevUVW = uvw - vel * gDt * float3(0.58, 0.42, 0.85);

    float temp  = tTempIn.SampleLevel(sLinearClamp, prevUVW, 0);
    float fuel  = tFuelIn.SampleLevel(sLinearClamp, prevUVW, 0);
    float smoke = tSmokeIn.SampleLevel(sLinearClamp, prevUVW, 0);

    // Combustion: fuel burns into heat + faint smoke
    float reaction = min(fuel, gDt * 1.75 * smoothstep(0.05, 0.45, temp));
    fuel  -= reaction;
    temp  += reaction * 1.55;
    smoke += reaction * 0.36;

    // Radiative cooling (faster for upper flames so tips taper naturally)
    float coolRate = lerp(1.05, 2.35, uvw.y) * gDissipation;
    temp  = max(0.0, temp  * exp(-coolRate * gDt));
    fuel  = max(0.0, fuel  * exp(-0.85 * gDt));
    smoke = max(0.0, smoke * exp(-1.15 * gDt));

    // Fade gently near top/sides and enforce clear flame height ceiling per mode:
    // Smoldering embers (~36%), Medium (~64%), Large (~96%)
    float maxFlameY = (gFireIntensity < 0.35) ? 0.36 : ((gFireIntensity < 1.10) ? 0.64 : 0.96);
    float heightFade = smoothstep(maxFlameY, maxFlameY * 0.58, uvw.y);
    float edgeFade = smoothstep(0.0, 0.06, uvw.x) * smoothstep(1.0, 0.94, uvw.x)
                   * smoothstep(1.0, 0.86, uvw.y)
                   * smoothstep(0.0, 0.08, uvw.z) * smoothstep(1.0, 0.92, uvw.z);
    temp  *= edgeFade * heightFade;
    fuel  *= heightFade;
    smoke *= edgeFade;

    uTempOut[c]  = temp;
    uFuelOut[c]  = fuel;
    uSmokeOut[c] = smoke;
}

// ------------------------------------------------------------
// 5. Velocity divergence
// ------------------------------------------------------------
[numthreads(8, 8, 4)]
void CSDivergence(uint3 id : SV_DispatchThreadID)
{
    if (any(id >= gGridSize)) return;
    int3 c = int3(id);

    float vL = tVelIn.Load(int4(ClampGrid(c - int3(1,0,0)), 0)).x;
    float vR = tVelIn.Load(int4(ClampGrid(c + int3(1,0,0)), 0)).x;
    float vD = tVelIn.Load(int4(ClampGrid(c - int3(0,1,0)), 0)).y;
    float vU = tVelIn.Load(int4(ClampGrid(c + int3(0,1,0)), 0)).y;
    float vB = tVelIn.Load(int4(ClampGrid(c - int3(0,0,1)), 0)).z;
    float vF = tVelIn.Load(int4(ClampGrid(c + int3(0,0,1)), 0)).z;

    float div = 0.5 * ((vR - vL) + (vU - vD) + (vF - vB));
    uDivOut[c] = div;
}

// ------------------------------------------------------------
// 6. Jacobi pressure solver iteration
// ------------------------------------------------------------
[numthreads(8, 8, 4)]
void CSJacobi(uint3 id : SV_DispatchThreadID)
{
    if (any(id >= gGridSize)) return;
    int3 c = int3(id);

    float pL = tPressIn.Load(int4(ClampGrid(c - int3(1,0,0)), 0));
    float pR = tPressIn.Load(int4(ClampGrid(c + int3(1,0,0)), 0));
    float pD = tPressIn.Load(int4(ClampGrid(c - int3(0,1,0)), 0));
    float pU = tPressIn.Load(int4(ClampGrid(c + int3(0,1,0)), 0));
    float pB = tPressIn.Load(int4(ClampGrid(c - int3(0,0,1)), 0));
    float pF = tPressIn.Load(int4(ClampGrid(c + int3(0,0,1)), 0));
    float div = tDiv.Load(int4(c, 0));

    uPressOut[c] = (pL + pR + pD + pU + pB + pF - div) * (1.0 / 6.0);
}

// ------------------------------------------------------------
// 7. Subtract pressure gradient for divergence-free flow
// ------------------------------------------------------------
[numthreads(8, 8, 4)]
void CSProject(uint3 id : SV_DispatchThreadID)
{
    if (any(id >= gGridSize)) return;
    int3 c = int3(id);

    float pL = tPressIn.Load(int4(ClampGrid(c - int3(1,0,0)), 0));
    float pR = tPressIn.Load(int4(ClampGrid(c + int3(1,0,0)), 0));
    float pD = tPressIn.Load(int4(ClampGrid(c - int3(0,1,0)), 0));
    float pU = tPressIn.Load(int4(ClampGrid(c + int3(0,1,0)), 0));
    float pB = tPressIn.Load(int4(ClampGrid(c - int3(0,0,1)), 0));
    float pF = tPressIn.Load(int4(ClampGrid(c + int3(0,0,1)), 0));

    float4 vel = tVelIn.Load(int4(c, 0));
    vel.xyz -= 0.5 * float3(pR - pL, pU - pD, pF - pB);
    uVelOut[c] = vel;
}

// ------------------------------------------------------------
// 8. GPU Sparks particle simulation (advected by fire velocity!)
// ------------------------------------------------------------
[numthreads(64, 1, 1)]
void CSSparks(uint3 id : SV_DispatchThreadID)
{
    uint idx = id.x;
    if (idx >= gSparkCount) return;

    Spark sp = uSparks[idx];
    sp.life -= gDt;

    // Gentle star-burst of a small graceful subset on crackle pop
    bool shouldBurst = (gBurstStrength > 0.35) && ((idx % 28) == uint(gSimTime * 9.0) % 28);

    if (sp.life <= 0.0 || shouldBurst)
    {
        float3 h = Hash33(float3(idx * 0.173, gSimTime * 5.71, sp.seed * 23.1));
        sp.seed = h.z;
        sp.maxLife = lerp(1.8, 4.6, h.x) * (shouldBurst ? 1.25 : 1.0);
        sp.life = sp.maxLife * lerp(0.65, 1.0, h.y);

        if (shouldBurst)
        {
            // Radial pop outward from the crackling knot, then air drag slows it smoothly
            float theta = h.x * 6.2831853;
            float phi   = lerp(0.15, 1.25, h.y);
            float speed = lerp(1.1, 2.25, h.z);
            sp.pos = gBurstPos + float3(cos(theta), 0.25, sin(theta)) * 0.03;
            sp.vel = float3(cos(theta) * sin(phi) * speed,
                            cos(phi) * speed * 1.15 + 0.35,
                            sin(theta) * sin(phi) * speed * 0.65);
            sp.heat = lerp(1.35, 2.15, h.x);
            sp.size = lerp(0.004, 0.0085, h.y);
        }
        else
        {
            float sparkSpeed = lerp(0.28, 1.25, saturate(gFireIntensity / 1.5));
            sp.pos = float3((h.x - 0.5) * 0.85, lerp(0.06, lerp(0.20, 0.40, saturate(gFireIntensity)), h.y), (h.z - 0.5) * 0.30);
            sp.vel = float3((h.x - 0.5) * 0.28, lerp(0.22, 0.82, h.y) * sparkSpeed, (h.z - 0.5) * 0.16);
            sp.heat = lerp(0.55, 1.45, h.y) * lerp(0.65, 1.15, saturate(gFireIntensity / 1.5));
            sp.size = lerp(0.0025, 0.0062, h.x);
        }
    }
    else
    {
        // Advect through live 3D fire velocity field with strong smooth air drag
        // so burst sparks pop out briskly and then float/disperse slowly and gracefully
        float3 uvw = (sp.pos - gVolMin) / max(gVolMax - gVolMin, float3(0.01, 0.01, 0.01));
        float3 fluidVel = float3(0, 0.38, 0);
        if (all(uvw >= 0.0) && all(uvw <= 1.0))
        {
            fluidVel = tVelIn.SampleLevel(sLinearClamp, uvw, 0).xyz * 0.65;
        }
        float3 curl = CurlNoise3D(sp.pos * 3.8 + float3(0, -gSimTime * 0.85, 0));
        float3 targetVel = fluidVel + curl * 0.24 + float3(0, 0.22, 0);
        sp.vel = lerp(sp.vel, targetVel, saturate(gDt * 2.1));
        sp.vel *= exp(-0.55 * gDt); // graceful deceleration after burst
        sp.pos += sp.vel * gDt;
        sp.heat *= exp(-0.38 * gDt);
    }

    uSparks[idx] = sp;
}
