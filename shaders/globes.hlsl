#include "common.hlsli"

struct GlobeData
{
    float3 basePos;     // World-space contact point on shelf (mantel or hearth)
    float  radius;      // 3D sphere radius in world units
    uint   iconIndex;   // Slice index in tGlobeIcons
    float  seed;        // Per-globe hash seed
    float  hoverAmt;    // 0..1 hover state
    float  selectAmt;   // 0..1 selected state
};

StructuredBuffer<GlobeData> tGlobes     : register(t5);
Texture2DArray<float4>      tGlobeIcons : register(t6);
Texture2D<float>            tSceneDepth : register(t3);

SamplerState sLinearClamp : register(s0);

struct GlobeVSOut
{
    float4 pos       : SV_POSITION;
    nointerpolation uint idx : TEXCOORD0;
};

// Project a world-space point into clip space using FrameParams pinhole camera
float4 ProjectWorld(float3 wp)
{
    float3 rel = wp - gCameraPos;
    float z = dot(rel, gCameraFwd);
    float x = dot(rel, gCameraRight) / (max(z, 0.05) * gFovScale * gAspect);
    float y = dot(rel, gCameraUp)    / (max(z, 0.05) * gFovScale);
    return float4(x, y, saturate(z / 12.0), 1.0);
}

GlobeVSOut VSGlobes(uint vid : SV_VertexID, uint iid : SV_InstanceID)
{
    GlobeVSOut o;
    o.idx = iid;
    GlobeData g = tGlobes[iid];

    if (g.radius <= 0.0001)
    {
        o.pos = float4(2, 2, 2, 1);
        return o;
    }

    static const float2 corners[6] = {
        float2(-1, -1), float2( 1, -1), float2(-1,  1),
        float2(-1,  1), float2( 1, -1), float2( 1,  1)
    };
    float2 c = corners[vid];

    // Bounding billboard centered around the globe + pedestal + floor contact shadow
    float r = g.radius;
    float lift = g.hoverAmt * (r * 0.08);
    float3 center = g.basePos + float3(0.0, r * 1.15 + lift, 0.0);
    float halfW = r * 1.75;
    float halfH = r * 1.65;

    float3 wp = center + gCameraRight * (c.x * halfW) + gCameraUp * (c.y * halfH);
    o.pos = ProjectWorld(wp);
    return o;
}

// Cook-Torrance GGX PBR helper for turned wood & brass pedestal
float3 GlobePBR(float3 n, float3 v, float3 l, float3 albedo, float rough, float metal, float3 radiance)
{
    float ndl = max(dot(n, l), 0.0);
    if (ndl <= 0.0001) return float3(0, 0, 0);
    float ndv = max(dot(n, v), 0.001);
    float3 h = normalize(l + v);
    float ndh = max(dot(n, h), 0.0);
    float hdv = max(dot(h, v), 0.0);

    float a  = max(rough * rough, 0.002);
    float a2 = a * a;
    float denom = ndh * ndh * (a2 - 1.0) + 1.0;
    float D = a2 / max(3.14159265 * denom * denom, 1e-5);

    float k = (rough + 1.0);
    k = (k * k) * 0.125;
    float G = (ndv / (ndv * (1.0 - k) + k)) * (ndl / (ndl * (1.0 - k) + k));

    float3 F0 = lerp(float3(0.04, 0.04, 0.04), albedo, metal);
    float3 F  = F0 + (1.0 - F0) * pow(max(1e-4, 1.0 - hdv), 5.0);

    float3 spec = (D * G * F) / max(4.0 * ndv * ndl, 1e-4);
    float3 diff = (1.0 - F) * (1.0 - metal) * albedo * (1.0 / 3.14159265);
    return (diff + spec) * radiance * ndl;
}

// Analytic ray-sphere intersection
bool IntersectSphere(float3 ro, float3 rd, float3 sc, float sr, out float t0, out float t1)
{
    float3 oc = ro - sc;
    float b = dot(oc, rd);
    float c = dot(oc, oc) - sr * sr;
    float disc = b * b - c;
    if (disc < 0.0) { t0 = t1 = -1.0; return false; }
    float s = sqrt(disc);
    t0 = -b - s;
    t1 = -b + s;
    return t1 > 0.0;
}

// Turned antique wood + brass collar pedestal SDF (local to basePos)
float sdPedestal(float3 lp, float r, out int matId)
{
    float h = r * 0.42;
    // Stepped lower mahogany plinth
    float dPlinth = sdCylinderY(lp - float3(0, h * 0.22, 0), h * 0.22, r * 0.78) - r * 0.03;
    // Tapered carved waist
    float waistR = lerp(r * 0.72, r * 0.58, saturate(lp.y / max(h, 0.001)));
    float dWaist = sdCylinderY(lp - float3(0, h * 0.55, 0), h * 0.32, waistR) - r * 0.02;
    float dWood = smin(dPlinth, dWaist, r * 0.05);

    // Polished brass collar ring cradling the glass sphere
    float dBrass = sdCylinderY(lp - float3(0, h * 0.90, 0), h * 0.11, r * 0.65) - r * 0.025;

    if (dBrass < dWood)
    {
        matId = 1; // brass
        return dBrass;
    }
    matId = 0; // mahogany wood
    return dWood;
}

float3 CalcPedestalNormal(float3 lp, float r)
{
    int m;
    float e = r * 0.015;
    float3 n = float3(
        sdPedestal(lp + float3(e, 0, 0), r, m) - sdPedestal(lp - float3(e, 0, 0), r, m),
        sdPedestal(lp + float3(0, e, 0), r, m) - sdPedestal(lp - float3(0, e, 0), r, m),
        sdPedestal(lp + float3(0, 0, e), r, m) - sdPedestal(lp - float3(0, 0, e), r, m)
    );
    return normalize(n);
}

float4 PSGlobes(GlobeVSOut input) : SV_Target0
{
    GlobeData g = tGlobes[input.idx];
    float r = g.radius;
    if (r <= 0.0001) discard;

    float2 uv = input.pos.xy * gInvResolution;
    float2 ndc = uv * 2.0 - 1.0;
    ndc.y = -ndc.y;

    float3 ro = gCameraPos;
    float3 rd = normalize(gCameraFwd + ndc.x * gAspect * gFovScale * gCameraRight + ndc.y * gFovScale * gCameraUp);
    float sceneDepth = tSceneDepth.SampleLevel(sLinearClamp, uv, 0) * 12.0;

    float lift = g.hoverAmt * (r * 0.05);
    float3 basePos = g.basePos;
    float pedH = r * 0.42;
    float3 sphereC = basePos + float3(0.0, pedH + r * 0.84 + lift, 0.0);

    float4 outCol = float4(0, 0, 0, 0);

    // ------------------------------------------------------------
    // 1. Contact shadow & warm refracted caustic on the shelf surface
    // ------------------------------------------------------------
    if (abs(rd.y) > 0.001)
    {
        float tPlane = (basePos.y - ro.y) / rd.y;
        if (tPlane > 0.05 && tPlane < sceneDepth + 0.08)
        {
            float3 hp = ro + rd * tPlane;
            float2 dXZ = hp.xz - basePos.xz;
            float dist = length(dXZ);
            if (dist < r * 1.65)
            {
                // Soft grounded contact shadow right under the pedestal
                float sh = exp(-pow(dist / (r * 0.92), 2.1)) * 0.72;

                // Subtle warm firelight caustic focused through the glass sphere onto the shelf
                float2 fromFire = normalize(basePos.xz - gLightPos.xz + float2(1e-4, 1e-4));
                float2 caustCenter = fromFire * (r * 0.55);
                float cDist = length(dXZ - caustCenter);
                float caustic = exp(-pow(cDist / (r * 0.52), 2.0)) * 0.34 * gLightIntensity;
                float3 caustCol = gLightColor * caustic;

                outCol = float4(caustCol, sh);
            }
        }
    }

    // ------------------------------------------------------------
    // 2. 3D Turned Wood & Brass Pedestal (raymarched inside tight sphere bound)
    // ------------------------------------------------------------
    float tp0, tp1;
    bool hitPed = false;
    float tPedHit = 1e6;
    if (IntersectSphere(ro, rd, basePos + float3(0, pedH * 0.5, 0), r * 0.95, tp0, tp1))
    {
        float t = max(tp0, 0.05);
        int pedMat = 0;
        [loop]
        for (int s = 0; s < 22; ++s)
        {
            float3 p = ro + rd * t;
            float d = sdPedestal(p - basePos, r, pedMat);
            if (d < r * 0.006)
            {
                if (t < sceneDepth + 0.04)
                {
                    hitPed = true;
                    tPedHit = t;
                    float3 n = CalcPedestalNormal(p - basePos, r);
                    float3 v = -rd;

                    float3 albedo;
                    float rough, metal;
                    if (pedMat == 1) // Polished brass collar
                    {
                        albedo = float3(0.86, 0.65, 0.24);
                        rough = 0.20;
                        metal = 0.94;
                    }
                    else // Dark varnished mahogany wood
                    {
                        float grain = ValueNoise3D(p * 48.0);
                        albedo = lerp(float3(0.065, 0.026, 0.014), float3(0.145, 0.058, 0.028), grain);
                        rough = lerp(0.24, 0.38, grain);
                        metal = 0.05;
                    }

                    // Live dynamic firelight
                    float3 lVec = gLightPos - p;
                    float lDist = length(lVec);
                    float3 lDir = lVec / max(lDist, 0.001);
                    float atten = gLightIntensity / (0.28 + lDist * lDist * 0.90);
                    float3 lit = GlobePBR(n, v, lDir, albedo, rough, metal, gLightColor * atten * 3.0);

                    // Cool room top-front fill light
                    float3 fillDir = normalize(float3(-0.35, 0.85, 0.45));
                    lit += GlobePBR(n, v, fillDir, albedo, rough, metal, float3(0.20, 0.24, 0.34));
                    lit += albedo * float3(0.06, 0.06, 0.08);

                    if (g.hoverAmt > 0.01 || g.selectAmt > 0.01)
                    {
                        float rim = pow(max(1e-4, 1.0 - max(dot(n, v), 0.0)), 2.5);
                        lit += float3(1.0, 0.72, 0.25) * rim * max(g.hoverAmt, g.selectAmt * 0.75) * 0.85;
                    }

                    outCol = float4(lit, 1.0);
                }
                break;
            }
            t += max(d, r * 0.012);
            if (t > tp1) break;
        }
    }

    // ------------------------------------------------------------
    // 3. 3D Ultra-Realistic Water-Filled Glass Snow Globe
    // ------------------------------------------------------------
    float ts0, ts1;
    if (IntersectSphere(ro, rd, sphereC, r, ts0, ts1) && ts0 > 0.05 && ts0 < sceneDepth + 0.03)
    {
        // Only render glass if it is in front of the pedestal hit
        if (!hitPed || ts0 < tPedHit)
        {
            float3 pIn = ro + rd * ts0;
            float3 N = normalize(pIn - sphereC);
            float3 V = -rd;
            float ndv = max(dot(N, V), 0.0);

            // Real Schlick Fresnel for thick blown glass (F0 = 0.05)
            float fresnel = 0.05 + 0.95 * pow(max(1e-4, 1.0 - ndv), 4.2);

            // Refracted interior ray (water/glass lensing magnifies the icon naturally!)
            float3 rdRefr = refract(rd, N, 1.0 / 1.24);
            if (dot(rdRefr, rdRefr) < 0.01) rdRefr = rd;

            // --- Interior of the glass globe ---
            // Subtle cool-winter liquid tint + warm fire caustic glow inside the globe
            float3 lVec = gLightPos - sphereC;
            float lDist = length(lVec);
            float3 lDir = lVec / max(lDist, 0.001);
            float fireAtten = gLightIntensity / (0.30 + lDist * lDist * 0.85);

            float3 interior = float3(0.018, 0.024, 0.038) + gLightColor * fireAtten * 0.065;
            float interiorAlpha = 0.62; // Semi-translucent water-filled glass!

            // A) 3D Snow Mound inside bottom of sphere
            float snowPlaneY = sphereC.y - r * 0.50;
            if (rdRefr.y < -0.001)
            {
                float tSnow = (snowPlaneY - pIn.y) / rdRefr.y;
                if (tSnow > 0.0 && tSnow < r * 2.2)
                {
                    float3 sp = pIn + rdRefr * tSnow;
                    float sd = length(sp - sphereC);
                    if (sd < r * 0.98)
                    {
                        float bump = (ValueNoise3D(sp * 95.0 + g.seed * 13.0) - 0.5) * 0.14;
                        float3 sn = normalize(float3((sp.x - sphereC.x) * 0.4, 1.0, (sp.z - sphereC.z) * 0.4));
                        float sFire = max(dot(sn, lDir), 0.0) * fireAtten;
                        float3 snowCol = float3(0.55, 0.62, 0.78) * 0.35 + gLightColor * (0.45 + 0.85 * sFire);
                        snowCol *= (0.92 + bump);
                        interior = snowCol;
                        interiorAlpha = 0.94;
                    }
                }
            }

            // B) Real Desktop Icon suspended in 3D inside the glass dome
            // Intersect refracted ray with camera-facing plane passing through sphereC
            float denomI = dot(rdRefr, gCameraFwd);
            if (abs(denomI) > 0.001)
            {
                float tIco = dot(sphereC - pIn, gCameraFwd) / denomI;
                if (tIco > 0.0)
                {
                    float3 ip = pIn + rdRefr * tIco;
                    float3 relI = ip - (sphereC + float3(0, r * 0.04, 0));
                    float ix = dot(relI, gCameraRight) / (r * 0.62);
                    float iy = -dot(relI, gCameraUp)   / (r * 0.62);
                    if (abs(ix) < 1.0 && abs(iy) < 1.0)
                    {
                        float2 iuv = float2(ix, iy) * 0.5 + 0.5;
                        float4 ico = tGlobeIcons.SampleLevel(sLinearClamp, float3(iuv, float(g.iconIndex)), 0);
                        // Convert sRGB icon to linear HDR and tint softly with warm cozy firelight
                        float3 icoLin = pow(max(ico.rgb, 0.001), 2.2);
                        float3 warmTint = lerp(float3(1.0, 0.94, 0.86), gLightColor * 1.15 + float3(0.55, 0.52, 0.50), 0.30);
                        float iconBright = 1.05 + g.hoverAmt * 0.30 + fireAtten * 0.14;
                        interior = lerp(interior, icoLin * warmTint * iconBright, ico.a);
                        interiorAlpha = max(interiorAlpha, ico.a * 0.96);
                    }
                }
            }

            // C) 3D Swirling Snowflakes orbiting inside the sphere (swirl faster on hover!)
            float swirlSpeed = 0.35 + g.hoverAmt * 1.65;
            float snowAccum = 0.0;
            [loop]
            for (int f = 0; f < 14; ++f)
            {
                float fi = float(f) + g.seed * 31.7;
                float ang = Hash11(fi * 1.37) * 6.2831853 + gTime * swirlSpeed * (0.45 + 0.55 * Hash11(fi * 2.13));
                float radF = r * (0.18 + 0.68 * sqrt(Hash11(fi * 3.71)));
                float fallSpd = 0.22 + 0.30 * Hash11(fi * 4.19);
                float fy = 0.72 - frac(Hash11(fi * 5.03) + gTime * fallSpd) * 1.28;
                float3 flakePos = sphereC + float3(cos(ang) * radF, fy * r, sin(ang) * radF);
                // Distance from refracted ray to 3D snowflake point
                float proj = dot(flakePos - pIn, rdRefr);
                if (proj > 0.0 && proj < r * 2.0)
                {
                    float3 closest = pIn + rdRefr * proj;
                    float d2 = dot(flakePos - closest, flakePos - closest);
                    float fRad = r * (0.022 + 0.020 * Hash11(fi * 6.11));
                    snowAccum += exp(-d2 / (fRad * fRad));
                }
            }
            float3 flakeCol = float3(0.95, 0.92, 0.88) + gLightColor * fireAtten * 0.65;
            interior += flakeCol * saturate(snowAccum) * 0.78;
            interiorAlpha = saturate(interiorAlpha + saturate(snowAccum) * 0.35);

            // --- Exterior Glass Reflections & Specular Glints ---
            float3 R = reflect(rd, N);

            // 1. Live animated fire reflection in the curved glass!
            float fireAlign = max(dot(R, lDir), 0.0);
            float flameWave = Fbm3D(R * 5.5 + float3(0.0, -gTime * 1.8, gTime * 0.35));
            float fireRefl = pow(max(1e-4, fireAlign), 6.0) * (0.7 + 0.7 * flameWave) * fireAtten * 2.6;
            float fireSpec = pow(max(1e-4, fireAlign), 42.0) * fireAtten * 5.5;

            // 2. Crisp curved studio/window specular highlight at top-left
            float3 keyDir = normalize(float3(-0.48, 0.72, 0.50));
            float3 Hk = normalize(keyDir + V);
            float keySpec = pow(max(dot(N, Hk), 0.0), 85.0) * 2.4
                          + pow(max(dot(N, Hk), 0.0), 16.0) * 0.22;

            // 3. Soft secondary rim reflection at right-bottom (fire bounce)
            float3 rimBounce = gLightColor * pow(max(1e-4, 1.0 - ndv), 2.8) * fireAtten * 1.15;

            // 4. Cool winter room ambient reflection on glass rim
            float3 envRefl = lerp(float3(0.08, 0.11, 0.18), float3(0.28, 0.34, 0.48), saturate(R.y * 0.5 + 0.5));

            float3 glassRefl = envRefl * fresnel * 1.35
                             + gLightColor * (fireRefl * fresnel + fireSpec)
                             + float3(1.0, 0.98, 0.95) * keySpec
                             + rimBounce;

            // Subtle hover / selection golden halo on the glass rim
            if (g.hoverAmt > 0.01 || g.selectAmt > 0.01)
            {
                float halo = pow(max(1e-4, 1.0 - ndv), 2.4) * max(g.hoverAmt, g.selectAmt * 0.7);
                glassRefl += float3(1.0, 0.76, 0.32) * halo * 1.65;
            }

            // Combine refracted interior + Fresnel glass reflection
            float3 glassFinal = interior * (1.0 - fresnel * 0.55) + glassRefl;
            float glassAlpha = saturate(max(interiorAlpha, fresnel * 0.95 + saturate(keySpec) * 0.6));

            // Composite glass in front of any shadow/pedestal already in outCol
            outCol.rgb = lerp(outCol.rgb, glassFinal, glassAlpha);
            outCol.a   = max(outCol.a, glassAlpha);
        }
    }

    if (outCol.a < 0.01) discard;
    return outCol;
}
