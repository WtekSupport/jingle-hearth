#include "common.hlsli"

struct GlobeData
{
    float3 basePos;     // World-space contact point on shelf, or sphere center when hanging on tree
    float  radius;      // 3D sphere radius in world units
    uint   iconIndex;   // Slice index in tGlobeIcons
    float  seed;        // Per-globe hash seed
    float  hoverAmt;    // 0..1.5 hover/shake state
    float  selectAmt;   // 0..1 selected state
    float  ornamentAmt; // 0 = standing snow globe, 1 = hanging tree bauble, 2 = 3D gift box
    float  swayAngle;   // Pendulum sway angle (tree ornament)
    float  pad0;        // Gift box color variant (0..3)
    float  pad1;        // Gift box open amount (0..1)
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

    // Bounding billboard centered around the globe, ornament, or 3D gift box
    float r = g.radius;
    bool isBox = (g.ornamentAmt > 1.5);
    bool isOrn = (!isBox && g.ornamentAmt > 0.5);
    float lift = g.hoverAmt * (r * 0.22) * (isOrn ? 0.0 : 1.0);
    float3 center = isOrn
        ? (g.basePos + float3(sin(g.swayAngle) * r * 0.35, r * 0.22, 0.0))
        : (isBox
            ? (g.basePos + float3(0.0, r * 1.15 + lift, 0.0))
            : (g.basePos + float3(0.0, r * 1.15 + lift, 0.0)));
    float halfW = isBox ? (r * 2.15) : (r * 1.75);
    float halfH = isBox ? (r * 2.25) : (r * 1.95);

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
    float e = r * 0.014;
    static const float3 kD[4] = { float3(1,-1,-1), float3(-1,-1,1), float3(-1,1,-1), float3(1,1,1) };
    float3 n = 0;
    [unroll] for (int i = 0; i < 4; ++i) n += kD[i] * sdPedestal(lp + kD[i] * e, r, m);
    return normalize(n);
}

// Sculpted golden Christmas bauble crown cap + eyelet ring + hanging thread (local to sphereC)
float sdOrnamentCap(float3 lp, float r, out int matId)
{
    // Fluted gold crown cap sitting on top of the glass sphere
    float dCap = sdCylinderY(lp - float3(0, r * 1.02, 0), r * 0.14, r * 0.28) - r * 0.03;
    // Small brass collar lip
    float dLip = sdCylinderY(lp - float3(0, r * 0.94, 0), r * 0.05, r * 0.34) - r * 0.02;
    float dCrown = smin(dCap, dLip, r * 0.03);
    // Eyelet ring
    float2 q = float2(length(lp.xy - float2(0, r * 1.24)) - r * 0.12, lp.z);
    float dRing = length(q) - r * 0.032;
    // Thin golden hanging thread rising to the tree branch
    float dThread = sdCapsule(lp, float3(0, r * 1.32, 0), float3(0, r * 2.15, 0), r * 0.018);

    float dMetal = min(dCrown, dRing);
    if (dThread < dMetal)
    {
        matId = 2; // golden thread
        return dThread;
    }
    matId = 1; // polished gold brass
    return dMetal;
}

float3 CalcOrnamentCapNormal(float3 lp, float r)
{
    int m;
    float e = r * 0.012;
    static const float3 kD[4] = { float3(1,-1,-1), float3(-1,-1,1), float3(-1,1,-1), float3(1,1,1) };
    float3 n = 0;
    [unroll] for (int i = 0; i < 4; ++i) n += kD[i] * sdOrnamentCap(lp + kD[i] * e, r, m);
    return normalize(n);
}

// 3D Wrapped Christmas Gift Box SDF with animated lifting/tilting lid (local to basePos)
float sdGiftBox3D(float3 lp, float r, float openAmt, out int matId)
{
    // Slight festive yaw rotation so we see two 3D faces of the box!
    float yaw = 0.24;
    float cy = cos(yaw), sy = sin(yaw);
    float3 p = float3(cy * lp.x - sy * lp.z, lp.y, sy * lp.x + cy * lp.z);

    float3 sz = float3(r * 1.08, r * 0.86, r * 0.96);
    float3 bp = p - float3(0.0, sz.y, 0.0);

    // Box body + hollow warm interior when lid opens
    float dBody = sdRoundBox(bp, sz, r * 0.06);
    if (openAmt > 0.02)
    {
        float dHollow = sdBox(bp - float3(0.0, sz.y * 0.25, 0.0), float3(sz.x * 0.82, sz.y * 0.95, sz.z * 0.82));
        dBody = max(dBody, -dHollow);
    }

    // Crossed vertical satin ribbons on box body
    float rw = sz.x * 0.19;
    float dRibBody = min(
        sdRoundBox(bp, float3(rw, sz.y * 0.98, sz.z + r * 0.03), r * 0.02),
        sdRoundBox(bp, float3(sz.x + r * 0.03, sz.y * 0.98, rw), r * 0.02)
    );

    // Lid + top ribbon bow (lifts & tilts backward smoothly as openAmt goes 0 -> 1!)
    float3 lidPivot = float3(0.0, sz.y * 1.78, -sz.z * 0.95);
    float3 q = p - lidPivot;
    float tilt = openAmt * 0.95; // ~55 deg open tilt
    float ct = cos(tilt), st = sin(tilt);
    q.yz = float2(ct * q.y - st * q.z, st * q.y + ct * q.z);
    q += lidPivot;
    q.y -= openAmt * r * 0.12;

    float3 lidCenter = float3(0.0, sz.y * 1.76, 0.0);
    float3 lq = q - lidCenter;
    float dLid = sdRoundBox(lq, float3(sz.x + r * 0.07, sz.y * 0.25, sz.z + r * 0.07), r * 0.05);

    float dLidRib = min(
        sdRoundBox(lq, float3(rw * 1.05, sz.y * 0.28, sz.z + r * 0.09), r * 0.02),
        sdRoundBox(lq, float3(sz.x + r * 0.09, sz.y * 0.28, rw * 1.05), r * 0.02)
    );

    // Sculpted ribbon bow on top of the lid
    float3 bowP = lq - float3(0.0, sz.y * 0.34, 0.0);
    float2 tq = float2(length(float2(abs(bowP.x) - rw * 1.15, bowP.y * 1.25)) - rw * 0.88, bowP.z);
    float dBow = min(length(tq) - r * 0.065, length(bowP) - rw * 0.55);

    float dPaper = min(dBody, dLid);
    float dRibbon = min(min(dRibBody, dLidRib), dBow);

    if (dRibbon < dPaper)
    {
        matId = 1; // satin ribbon
        return dRibbon;
    }
    matId = 0; // wrapping paper
    return dPaper;
}

float3 CalcGiftBoxNormal(float3 lp, float r, float openAmt)
{
    int m;
    float e = r * 0.014;
    static const float3 kD[4] = { float3(1,-1,-1), float3(-1,-1,1), float3(-1,1,-1), float3(1,1,1) };
    float3 n = 0;
    [unroll] for (int i = 0; i < 4; ++i) n += kD[i] * sdGiftBox3D(lp + kD[i] * e, r, openAmt, m);
    return normalize(n);
}

float4 PSGlobes(GlobeVSOut input) : SV_Target0
{
    GlobeData g = tGlobes[input.idx];
    float r = g.radius;
    if (r <= 0.0001) discard;

    bool isBox      = (g.ornamentAmt > 1.5);
    bool isOrnament = (!isBox && g.ornamentAmt > 0.5);

    float2 uv = input.pos.xy * gInvResolution;
    float2 ndc = uv * 2.0 - 1.0;
    ndc.y = -ndc.y;

    float3 ro = gCameraPos;
    float3 rd = normalize(gCameraFwd + ndc.x * gAspect * gFovScale * gCameraRight + ndc.y * gFovScale * gCameraUp);
    float sceneDepth = tSceneDepth.SampleLevel(sLinearClamp, uv, 0) * 12.0;

    // ------------------------------------------------------------
    // MODE 2: 3D Wrapped Christmas Gift Box (for grouped icon folders!)
    // ------------------------------------------------------------
    if (isBox)
    {
        float openAmt = saturate(g.pad1);
        float lift = g.hoverAmt * (r * 0.14);
        float3 boxBase = g.basePos + float3(0.0, lift, 0.0);
        float4 boxOut = float4(0, 0, 0, 0);

        // Grounded contact shadow on the shelf under the gift box
        if (abs(rd.y) > 0.001)
        {
            float tPlane = (g.basePos.y - ro.y) / rd.y;
            if (tPlane > 0.05 && tPlane < sceneDepth + 0.08)
            {
                float3 hp = ro + rd * tPlane;
                float dist = length(hp.xz - g.basePos.xz);
                if (dist < r * 1.95)
                {
                    float dn = max(dist / (r * 1.25), 0.0);
                    float sh = exp(-dn * dn * 1.1) * 0.78;
                    boxOut = float4(0.0, 0.0, 0.0, sh);
                }
            }
        }

        // Raymarch 3D gift box (24 steps, 4-tap tetrahedron normal)
        float tb0, tb1;
        if (IntersectSphere(ro, rd, boxBase + float3(0, r * 1.15, 0), r * 2.05, tb0, tb1))
        {
            float t = max(tb0, 0.05);
            int bMat = 0;
            [loop]
            for (int s = 0; s < 24; ++s)
            {
                float3 p = ro + rd * t;
                float d = sdGiftBox3D(p - boxBase, r, openAmt, bMat);
                if (d < r * 0.008)
                {
                    if (t < sceneDepth + 0.06)
                    {
                        float3 n = CalcGiftBoxNormal(p - boxBase, r, openAmt);
                        float3 v = -rd;

                        uint variant = uint(max(0.0, g.pad0 + 0.5)) & 3u;
                        float3 paperCol = float3(0.46, 0.032, 0.042); // Crimson
                        float3 ribCol   = float3(0.90, 0.68, 0.22);   // Gold
                        if (variant == 1u)      { paperCol = float3(0.035, 0.19, 0.075); ribCol = float3(0.90, 0.68, 0.22); }
                        else if (variant == 2u) { paperCol = float3(0.052, 0.12, 0.34);  ribCol = float3(0.84, 0.86, 0.92); }
                        else if (variant == 3u) { paperCol = float3(0.42, 0.26, 0.07);   ribCol = float3(0.62, 0.04, 0.05); }

                        float grain = ValueNoise3D(p * 44.0);
                        float3 albedo = (bMat == 1) ? ribCol : (paperCol * (0.86 + 0.28 * grain));
                        float rough   = (bMat == 1) ? 0.22 : 0.62;
                        float metal   = (bMat == 1) ? 0.85 : 0.06;

                        float3 lVec = gLightPos - p;
                        float lDist = length(lVec);
                        float3 lDir = lVec / max(lDist, 0.001);
                        float atten = gLightIntensity / (0.28 + lDist * lDist * 0.85);
                        float3 lit = GlobePBR(n, v, lDir, albedo, rough, metal, gLightColor * atten * 3.2);

                        // Silky grazing sheen on satin ribbons matching the scene's velvet bow
                        if (bMat == 1)
                        {
                            float sheen = pow(max(1e-4, 1.0 - max(dot(n, v), 0.0)), 2.2);
                            lit += ribCol * sheen * gLightIntensity * 0.22;
                        }

                        float3 fillDir = normalize(float3(-0.35, 0.85, 0.48));
                        lit += GlobePBR(n, v, fillDir, albedo, rough, metal, float3(0.28, 0.32, 0.44));
                        lit += albedo * float3(0.07, 0.07, 0.09);

                        if (openAmt > 0.02)
                        {
                            float innerMask = smoothstep(r * 0.6, r * 1.6, p.y - boxBase.y);
                            lit += float3(1.0, 0.72, 0.26) * openAmt * (0.35 + 0.65 * innerMask);
                        }

                        if (g.hoverAmt > 0.01 || g.selectAmt > 0.01)
                        {
                            float rim = pow(max(1e-4, 1.0 - max(dot(n, v), 0.0)), 2.2);
                            lit += float3(1.0, 0.78, 0.32) * rim * max(g.hoverAmt, g.selectAmt * 0.8) * 1.45;
                        }

                        boxOut = float4(lit, 1.0);
                    }
                    break;
                }
                t += max(d, r * 0.016);
                if (t > tb1) break;
            }
        }

        if (boxOut.a < 0.01) discard;
        return boxOut;
    }

    float lift = isOrnament ? 0.0 : (g.hoverAmt * (r * 0.20));
    float3 basePos = g.basePos;
    float pedH = r * 0.42;
    float3 sphereC = isOrnament
        ? (basePos + float3(sin(g.swayAngle) * r * 0.35, -abs(sin(g.swayAngle)) * r * 0.08, 0.0))
        : (basePos + float3(0.0, pedH + r * 0.84 + lift, 0.0));

    float4 outCol = float4(0, 0, 0, 0);

    // ------------------------------------------------------------
    // 1. Contact shadow & warm refracted caustic on the shelf surface (standing globes only)
    // ------------------------------------------------------------
    if (!isOrnament && abs(rd.y) > 0.001)
    {
        float tPlane = (basePos.y - ro.y) / rd.y;
        if (tPlane > 0.05 && tPlane < sceneDepth + 0.08)
        {
            float3 hp = ro + rd * tPlane;
            float2 dXZ = hp.xz - basePos.xz;
            float dist = length(dXZ);
            if (dist < r * 1.65)
            {
                float dn = max(dist / (r * 0.92), 0.0);
                float sh = exp(-dn * dn * 1.05) * 0.72;

                float2 fromFire = normalize(basePos.xz - gLightPos.xz + float2(1e-4, 1e-4));
                float2 caustCenter = fromFire * (r * 0.55);
                float cn = max(length(dXZ - caustCenter) / (r * 0.52), 0.0);
                float caustic = exp(-cn * cn) * 0.34 * gLightIntensity;
                float3 caustCol = gLightColor * caustic;

                outCol = float4(caustCol, sh);
            }
        }
    }

    // ------------------------------------------------------------
    // 2. 3D Turned Wood & Brass Pedestal (standing) OR Gold Ornament Cap & Thread (tree)
    // ------------------------------------------------------------
    float tp0, tp1;
    bool hitPed = false;
    float tPedHit = 1e6;
    if (!isOrnament)
    {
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
                        if (pedMat == 1)
                        {
                            albedo = float3(0.86, 0.65, 0.24);
                            rough = 0.20;
                            metal = 0.94;
                        }
                        else
                        {
                            float grain = ValueNoise3D(p * 48.0);
                            albedo = lerp(float3(0.065, 0.026, 0.014), float3(0.145, 0.058, 0.028), grain);
                            rough = lerp(0.24, 0.38, grain);
                            metal = 0.05;
                        }

                        float3 lVec = gLightPos - p;
                        float lDist = length(lVec);
                        float3 lDir = lVec / max(lDist, 0.001);
                        float atten = gLightIntensity / (0.28 + lDist * lDist * 0.90);
                        float3 lit = GlobePBR(n, v, lDir, albedo, rough, metal, gLightColor * atten * 3.0);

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
    }
    else
    {
        // Hanging Christmas ornament crown cap + eyelet + golden thread on top of the sphere
        if (IntersectSphere(ro, rd, sphereC + float3(0, r * 1.45, 0), r * 0.85, tp0, tp1))
        {
            float t = max(tp0, 0.05);
            int capMat = 1;
            [loop]
            for (int s = 0; s < 20; ++s)
            {
                float3 p = ro + rd * t;
                float d = sdOrnamentCap(p - sphereC, r, capMat);
                if (d < r * 0.006)
                {
                    if (t < sceneDepth + 0.30)
                    {
                        hitPed = true;
                        tPedHit = t;
                        float3 n = CalcOrnamentCapNormal(p - sphereC, r);
                        float3 v = -rd;

                        float3 albedo = (capMat == 2) ? float3(0.95, 0.78, 0.32) : float3(0.92, 0.70, 0.24);
                        float rough = (capMat == 2) ? 0.35 : 0.16;
                        float metal = 0.96;

                        float3 lVec = gLightPos - p;
                        float lDist = length(lVec);
                        float3 lDir = lVec / max(lDist, 0.001);
                        float atten = gLightIntensity / (0.28 + lDist * lDist * 0.85);
                        float3 lit = GlobePBR(n, v, lDir, albedo, rough, metal, gLightColor * atten * 3.4);

                        float3 fillDir = normalize(float3(-0.35, 0.85, 0.45));
                        lit += GlobePBR(n, v, fillDir, albedo, rough, metal, float3(0.28, 0.30, 0.38));
                        lit += albedo * float3(0.10, 0.09, 0.06);

                        outCol = float4(lit, 1.0);
                    }
                    break;
                }
                t += max(d, r * 0.012);
                if (t > tp1) break;
            }
        }
    }

    // ------------------------------------------------------------
    // 3. 3D Ultra-Realistic Water-Filled Glass Snow Globe / Christmas Bauble
    // ------------------------------------------------------------
    float ts0, ts1;
    float depthBias = isOrnament ? 0.30 : 0.04;
    if (IntersectSphere(ro, rd, sphereC, r, ts0, ts1) && ts0 > 0.05 && ts0 < sceneDepth + depthBias)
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

            // C) 3D Swirling Snowflakes orbiting inside the sphere (10 crisp flakes, faster on hover!)
            float swirlSpeed = 0.35 + g.hoverAmt * 1.65;
            float snowAccum = 0.0;
            [loop]
            for (int f = 0; f < 10; ++f)
            {
                float fi = float(f) + g.seed * 31.7;
                float ang = Hash11(fi * 1.37) * 6.2831853 + gTime * swirlSpeed * (0.45 + 0.55 * Hash11(fi * 2.13));
                float radF = r * (0.18 + 0.68 * sqrt(Hash11(fi * 3.71)));
                float fallSpd = 0.22 + 0.30 * Hash11(fi * 4.19);
                float fy = 0.72 - frac(Hash11(fi * 5.03) + gTime * fallSpd) * 1.28;
                float3 flakePos = sphereC + float3(cos(ang) * radF, fy * r, sin(ang) * radF);
                float proj = dot(flakePos - pIn, rdRefr);
                if (proj > 0.0 && proj < r * 2.0)
                {
                    float3 closest = pIn + rdRefr * proj;
                    float d2 = dot(flakePos - closest, flakePos - closest);
                    float fRad = r * (0.024 + 0.020 * Hash11(fi * 6.11));
                    snowAccum += exp(-d2 / (fRad * fRad));
                }
            }
            float3 flakeCol = float3(0.95, 0.92, 0.88) + gLightColor * fireAtten * 0.65;
            interior += flakeCol * saturate(snowAccum) * 0.86;
            interiorAlpha = saturate(interiorAlpha + saturate(snowAccum) * 0.38);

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
