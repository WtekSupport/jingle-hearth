#include "common.hlsli"

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

VSOut VSFullscreen(uint vid : SV_VertexID)
{
    VSOut o;
    float2 uv = float2((vid << 1) & 2, vid & 2);
    o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    o.uv = uv;
    return o;
}

// Material IDs
#define MAT_NONE      0
#define MAT_BRICK     1
#define MAT_HEARTH    2
#define MAT_IRON      3
#define MAT_LOG       4
#define MAT_EMBERBED  5
#define MAT_MANTEL    6
#define MAT_WALL      7
#define MAT_SPRUCE    8
#define MAT_STOCKING1 9
#define MAT_STOCKING2 10
#define MAT_CUFF      11
#define MAT_CANDLE    12
#define MAT_FLAME_C   13
#define MAT_CLOCK     14
#define MAT_BRASS     15
#define MAT_ARCH_SOOT 16
#define MAT_BAUBLE_R  17
#define MAT_BAUBLE_G  18
#define MAT_BAUBLE_B  19
#define MAT_BUNNY_FUR 20
#define MAT_BUNNY_PNK 21
#define MAT_BUNNY_EYE 22

float2 MapScene(float3 p, out int outMat)
{
    float d = 100.0;
    outMat = MAT_WALL;

    // Firebox opening ~ 1.6 wide, 1.25 tall (about 60% of 16:9 screen)
    const float fw = 0.86;
    const float fh = 1.18;
    const float fd = 0.44;

    // 1. Hearth floor slab
    float dHearth = sdRoundBox(p - float3(0, -0.06, 0.25), float3(1.55, 0.065, 0.72), 0.02);
    if (dHearth < d) { d = dHearth; outMat = MAT_HEARTH; }

    // Firebox inner floor (ash & embers)
    float bedBump = (Fbm3D(p * 6.5 + float3(1.2, 0.0, 3.4)) - 0.5) * 0.055;
    float dBed = sdBox(p - float3(0, 0.02 + bedBump * 0.5, -0.05), float3(fw - 0.02, 0.045, fd + 0.04));
    if (dBed < d) { d = dBed; outMat = MAT_EMBERBED; }

    // 2. Back wall of firebox (slightly curved inward)
    // Signed distance is POSITIVE in front of the wall (p.z > -fd + backCurve)
    float backCurve = (p.x * p.x) * 0.14;
    float dBack = p.z + fd - backCurve;
    if (p.y < fh + 0.08 && abs(p.x) < fw + 0.15)
    {
        if (dBack < d) { d = dBack; outMat = MAT_ARCH_SOOT; }
    }

    // 3. Outer brick surround wall with arched firebox cutout
    float archY = fh - 0.26 * (p.x / fw) * (p.x / fw);
    float dOuterWall = sdBox(p - float3(0, 1.0, -0.22), float3(2.8, 2.2, 0.48));
    // Cutout firebox cavity (negative inside cavity)
    float dCavity = max(abs(p.x) - fw, p.y - archY);
    dCavity = max(dCavity, -(p.y + 0.01));
    dCavity = max(dCavity, -(p.z + fd - backCurve));
    float dSurround = max(dOuterWall, -dCavity);
    if (dSurround < d)
    {
        d = dSurround;
        // Inside firebox side walls are sooty brick
        outMat = (p.z < 0.14 && abs(p.x) < fw + 0.08 && p.y < archY + 0.08) ? MAT_ARCH_SOOT : MAT_BRICK;
    }

    // Subtle dark wallpaper room wall beyond the brick chimney breast (positive in front: p.z > 0.06)
    float dRoomWall = p.z - 0.06;
    if (abs(p.x) > 1.38 || p.y > 1.62)
    {
        if (dRoomWall < d) { d = dRoomWall; outMat = MAT_WALL; }
    }

    // 4. Brick arch trim lip
    float archDist = abs(length(float2(p.x * 0.72, (p.y - 0.58) * 1.15)) - 0.70);
    if (p.y > 0.72 && abs(p.x) < fw + 0.24)
    {
        float dArch = max(archDist - 0.10, abs(p.z - 0.26) - 0.05);
        if (dArch < d) { d = dArch; outMat = MAT_BRICK; }
    }

    // 5. Wrought-iron grate (horizontal bars + 2 vertical andirons)
    float dGrate = 100.0;
    float barY = 0.085;
    float dFrontBar = sdCapsule(p, float3(-0.56, barY, 0.24), float3(0.56, barY, 0.24), 0.016);
    float dBackBar  = sdCapsule(p, float3(-0.56, barY, -0.22), float3(0.56, barY, -0.22), 0.016);
    dGrate = min(dFrontBar, dBackBar);
    [unroll]
    for (int r = 0; r < 5; ++r)
    {
        float rx = lerp(-0.46, 0.46, r / 4.0);
        float dRib = sdCapsule(p, float3(rx, barY, -0.22), float3(rx, barY, 0.24), 0.013);
        float dLeg = sdCapsule(p, float3(rx, 0.0, 0.24), float3(rx, barY, 0.24), 0.014);
        dGrate = min(dGrate, min(dRib, dLeg));
    }
    // Andiron finials (front left & right)
    [unroll]
    for (int s = -1; s <= 1; s += 2)
    {
        float ax = s * 0.62;
        float dPost = sdCapsule(p, float3(ax, 0.0, 0.30), float3(ax, 0.30, 0.30), 0.022);
        float dBall = length(p - float3(ax, 0.33, 0.30)) - 0.036;
        dGrate = min(dGrate, min(dPost, dBall));
    }
    if (dGrate < d) { d = dGrate; outMat = MAT_IRON; }

    // 6. Procedural logs (bark ridges + slight organic bend)
    float dLogs = 100.0;
    [unroll]
    for (int i = 0; i < 5; ++i)
    {
        float3 a, b; float rad;
        GetLogParams(i, gLogSettleF, a, b, rad);
        float dl = sdCapsule(p, a, b, rad);
        // Only evaluate expensive bark displacement close to the log
        if (dl < 0.04)
        {
            float bark = (ValueNoise3D(p * 26.0 + i * 7.3) - 0.5) * 0.014
                       + (ValueNoise3D(p * 62.0 + i * 3.1) - 0.5) * 0.006;
            dl += bark;
        }
        dLogs = min(dLogs, dl);
    }
    if (dLogs < d) { d = dLogs; outMat = MAT_LOG; }

    // 7. Wooden mantelpiece
    float dMantelMain = sdRoundBox(p - float3(0, 1.48, 0.24), float3(1.56, 0.068, 0.26), 0.016);
    float dMantelTrim = sdRoundBox(p - float3(0, 1.40, 0.22), float3(1.48, 0.032, 0.21), 0.010);
    float dMantel = min(dMantelMain, dMantelTrim);
    if (dMantel < d) { d = dMantel; outMat = MAT_MANTEL; }

    // 8. Optional Festive Decor (spruce branch, 2 stockings, 2 candles)
    if (gDecorEnabled > 0.5)
    {
        // Spruce branch draped gently along mantel top-left to right
        float branchWave = sin(p.x * 2.6 + 0.5) * 0.045;
        float dBranch = sdCapsule(p, float3(-1.32, 1.56 + branchWave * 0.5, 0.42),
                                     float3( 1.28, 1.57 + branchWave, 0.41), 0.038);
        if (dBranch < 0.08 && abs(p.x) < 1.38)
        {
            float needles = (ValueNoise3D(p * 42.0) - 0.5) * 0.036;
            dBranch += needles;
        }
        if (dBranch < d) { d = dBranch; outMat = MAT_SPRUCE; }

        // Two knitted stockings gently swaying like a pendulum from their mantel hooks
        [unroll]
        for (int st = 0; st < 2; ++st)
        {
            float sx = (st == 0) ? -1.10 : 1.08;
            float angle = sin(gTime * 0.95 + st * 2.2) * 0.065 + sin(gTime * 1.7 + st) * 0.02;
            float3 sp = p - float3(sx, 1.38, 0.46);
            // Rotate around hook pivot (0, 0) in XY plane so toe swings smoothly
            float ca = cos(angle), sa = sin(angle);
            sp.xy = float2(ca * sp.x - sa * sp.y, sa * sp.x + ca * sp.y);
            float dCuff = sdRoundBox(sp - float3(0, -0.02, 0), float3(0.072, 0.045, 0.028), 0.018);
            float dLegS = sdCapsule(sp, float3(0, -0.06, 0), float3(0, -0.32, 0), 0.056);
            float dFoot = sdCapsule(sp, float3(0, -0.32, 0), float3(st == 0 ? 0.10 : -0.10, -0.35, 0.01), 0.054);
            float dSock = smin(dLegS, dFoot, 0.025);
            if (dCuff < d) { d = dCuff; outMat = MAT_CUFF; }
            if (dSock < d) { d = dSock; outMat = (st == 0) ? MAT_STOCKING1 : MAT_STOCKING2; }
        }

        // Six wax candles with melted wax drips
        static const float3 kCandlePos[6] = {
            float3(-1.32, 1.54, 0.28), // mantel left outer
            float3(-1.14, 1.54, 0.34), // mantel left inner
            float3( 1.14, 1.54, 0.34), // mantel right inner
            float3( 1.32, 1.54, 0.28), // mantel right outer
            float3(-1.12, 0.00, 0.50), // hearth left
            float3( 1.12, 0.00, 0.50), // hearth right
        };
        static const float kCandleH[6] = { 0.145, 0.095, 0.115, 0.155, 0.105, 0.080 };
        static const float kCandleR[6] = { 0.032, 0.028, 0.030, 0.032, 0.040, 0.036 };

        [unroll]
        for (int cIdx = 0; cIdx < 6; ++cIdx)
        {
            float ch = kCandleH[cIdx];
            float cr = kCandleR[cIdx];
            float3 cp = p - (kCandlePos[cIdx] + float3(0, ch, 0));
            float dBase = sdCylinderY(cp - float3(0, -ch + 0.01, 0), 0.012, cr * 1.7);
            float dWax  = sdCylinderY(cp, ch, cr);

            // Sculpted organic wax drips running down the side from the top rim
            if (dWax < 0.022 && cp.y > -ch * 0.4 && cp.y < ch + 0.01)
            {
                float ang = atan2(cp.z, cp.x);
                float dripWave = pow(max(0.0, sin(ang * 4.0 + cIdx * 1.7) * 0.5 + 0.5), 3.0)
                               + pow(max(0.0, cos(ang * 7.0 - cIdx * 2.3) * 0.5 + 0.5), 5.0) * 0.85;
                float dripLen = ch * (0.28 + 0.65 * dripWave);
                float topDist = ch - cp.y;
                float dripMask = smoothstep(dripLen + 0.018, dripLen - 0.008, topDist) * smoothstep(-0.01, 0.012, topDist);
                // Rounded teardrop bulge at bottom of each drip
                float blob = exp(-pow((topDist - dripLen) * 55.0, 2.0)) * step(0.18, dripWave);
                float rim = smoothstep(ch - 0.015, ch + 0.004, cp.y) * (0.5 + 0.5 * sin(ang * 5.0 + cIdx));
                dWax -= (dripMask * 0.0042 + blob * 0.0038 + rim * 0.0022);
            }

            if (dBase < d) { d = dBase; outMat = MAT_BRASS; }
            if (dWax < d)  { d = dWax;  outMat = MAT_CANDLE; }

            // Tiny flickering candle flame
            float flk = sin(gTime * (6.5 + cIdx * 0.7) + cIdx * 3.2) * 0.006
                      + sin(gTime * (12.1 + cIdx * 1.1) + cIdx) * 0.003;
            float3 fp = cp - float3(flk, ch + 0.042, 0);
            fp.xz *= 1.85;
            float dFlame = length(fp) - 0.022;
            if (dFlame < d) { d = dFlame; outMat = MAT_FLAME_C; }
        }

        // Plush white bunny sitting on the left side of the mantelpiece, looking toward the fire
        {
            float3 bp = p - float3(-0.76, 1.548, 0.27);
            // Gently turn bunny slightly inward toward the viewer & warm fire
            float ba = -0.34;
            float cb = cos(ba), sb = sin(ba);
            bp.xz = float2(cb * bp.x - sb * bp.z, sb * bp.x + cb * bp.z);

            // Soft fuzzy fur surface micro-displacement
            float fur = 0.0;
            if (length(bp - float3(0, 0.14, 0)) < 0.34)
                fur = (ValueNoise3D(bp * 62.0) - 0.5) * 0.0045;

            // Body, tummy, head
            float dBody = length((bp - float3(0, 0.088, 0)) * float3(1.05, 0.92, 1.0)) - 0.088;
            float dHead = length((bp - float3(0, 0.205, 0.012)) * float3(0.96, 1.04, 0.94)) - 0.068;
            float dBodyHead = smin(dBody, dHead, 0.024) + fur;

            // Two cute seated feet + little front paws
            float dFootL = length((bp - float3(-0.044, 0.024, 0.062)) * float3(1.2, 1.5, 0.8)) - 0.032 + fur;
            float dFootR = length((bp - float3( 0.044, 0.024, 0.062)) * float3(1.2, 1.5, 0.8)) - 0.032 + fur;
            float dPawL  = sdCapsule(bp, float3(-0.052, 0.125, 0.030), float3(-0.038, 0.085, 0.072), 0.020) + fur;
            float dPawR  = sdCapsule(bp, float3( 0.052, 0.125, 0.030), float3( 0.038, 0.085, 0.072), 0.020) + fur;

            // Fluffy tail behind
            float dTail = length(bp - float3(0, 0.062, -0.095)) - 0.030 + fur;

            // Two long soft bunny ears (one upright, one slightly tilted for charm!)
            float dEarL = sdCapsule(bp, float3(-0.030, 0.258, 0.005), float3(-0.056, 0.375, -0.018), 0.022) + fur;
            float dEarR = sdCapsule(bp, float3( 0.030, 0.258, 0.005), float3( 0.064, 0.358,  0.008), 0.022) + fur;

            float dBunny = min(min(dBodyHead, dTail), min(min(dFootL, dFootR), min(dPawL, dPawR)));
            dBunny = smin(dBunny, min(dEarL, dEarR), 0.012);
            if (dBunny < d) { d = dBunny; outMat = MAT_BUNNY_FUR; }

            // Cute rosy-pink inner ear tint & tiny button nose
            float dNose = length(bp - float3(0, 0.198, 0.081)) - 0.0095;
            float dInnerL = sdCapsule(bp, float3(-0.028, 0.270, 0.024), float3(-0.052, 0.358, 0.002), 0.008);
            float dInnerR = sdCapsule(bp, float3( 0.028, 0.270, 0.024), float3( 0.058, 0.342, 0.024), 0.008);
            float dPink = min(dNose, min(dInnerL, dInnerR));
            if (dPink < d) { d = dPink; outMat = MAT_BUNNY_PNK; }

            // Two glossy black glass-bead eyes reflecting the roaring firelight!
            float dEyeL = length(bp - float3(-0.026, 0.220, 0.072)) - 0.0115;
            float dEyeR = length(bp - float3( 0.026, 0.220, 0.072)) - 0.0115;
            float dEyes = min(dEyeL, dEyeR);
            if (dEyes < d) { d = dEyes; outMat = MAT_BUNNY_EYE; }
        }

        // Evergreen Christmas tree boughs peeking in from the right edge + glass baubles
        if (p.x > 1.32)
        {
            float dTree = 100.0;
            static const float3 kBoughA[5] = {
                float3(2.35, 1.92, 0.44),
                float3(2.38, 1.56, 0.42),
                float3(2.40, 1.16, 0.40),
                float3(2.42, 0.74, 0.40),
                float3(2.45, 0.32, 0.42),
            };
            static const float3 kBoughB[5] = {
                float3(1.66, 1.72, 0.46),
                float3(1.56, 1.34, 0.48),
                float3(1.48, 0.96, 0.50),
                float3(1.52, 0.56, 0.48),
                float3(1.62, 0.18, 0.46),
            };
            static const float kBoughR[5] = { 0.13, 0.15, 0.16, 0.16, 0.14 };

            [unroll]
            for (int bi = 0; bi < 5; ++bi)
            {
                float db = sdCapsule(p, kBoughA[bi], kBoughB[bi], kBoughR[bi]);
                dTree = smin(dTree, db, 0.08);
            }
            if (dTree < 0.09)
            {
                float pineNeedles = (ValueNoise3D(p * 34.0) - 0.5) * 0.055
                                  + (ValueNoise3D(p * 68.0) - 0.5) * 0.025;
                dTree += pineNeedles;
            }
            if (dTree < d) { d = dTree; outMat = MAT_SPRUCE; }

            // Five shiny glass Christmas baubles hanging on the right tree
            static const float3 kBaublePos[5] = {
                float3(1.78, 1.58, 0.56),
                float3(1.64, 1.18, 0.60),
                float3(1.86, 0.96, 0.58),
                float3(1.62, 0.64, 0.60),
                float3(1.84, 0.38, 0.56),
            };
            static const float kBaubleR[5] = { 0.052, 0.058, 0.050, 0.056, 0.048 };
            static const int   kBaubleMat[5] = { MAT_BAUBLE_G, MAT_BAUBLE_R, MAT_BAUBLE_B, MAT_BAUBLE_G, MAT_BAUBLE_R };

            [unroll]
            for (int oi = 0; oi < 5; ++oi)
            {
                float swayB = sin(gTime * 0.85 + oi * 1.4) * 0.005;
                float3 bp = p - (kBaublePos[oi] + float3(swayB, 0, 0));
                float dBall = length(bp) - kBaubleR[oi];
                float dCap = sdCylinderY(bp - float3(0, kBaubleR[oi] + 0.008, 0), 0.012, 0.014);
                if (dCap < d)  { d = dCap;  outMat = MAT_BRASS; }
                if (dBall < d) { d = dBall; outMat = kBaubleMat[oi]; }
            }
        }
    }

    // 9. Optional Mantel Clock (centered on mantelpiece)
    if (gClockEnabled > 0.5)
    {
        float3 clkP = p - float3(0.0, 1.72, 0.30);
        float dCase = sdRoundBox(clkP, float3(0.145, 0.175, 0.075), 0.018);
        float dDial = max(length(clkP.xy - float2(0, 0.02)) - 0.105, abs(clkP.z - 0.076) - 0.008);
        if (dCase < d) { d = dCase; outMat = MAT_MANTEL; }
        if (dDial < d) { d = dDial; outMat = MAT_CLOCK; }
    }

    return float2(d, float(outMat));
}

float3 CalcNormal(float3 p)
{
    int m;
    const float e = 0.0028;
    float2 k = float2(1, -1);
    return normalize(
        k.xyy * MapScene(p + k.xyy * e, m).x +
        k.yyx * MapScene(p + k.yyx * e, m).x +
        k.yxy * MapScene(p + k.yxy * e, m).x +
        k.xxx * MapScene(p + k.xxx * e, m).x
    );
}

float CalcSoftShadow(float3 ro, float3 rd, float maxT)
{
    float res = 1.0;
    float t = 0.03;
    int m;
    [loop]
    for (int i = 0; i < 18; ++i)
    {
        float h = MapScene(ro + rd * t, m).x;
        res = min(res, 6.0 * h / t);
        t += clamp(h, 0.02, 0.14);
        if (res < 0.02 || t > maxT) break;
    }
    return clamp(res, 0.08, 1.0);
}

float3 BrickColor(float3 p, float sootAmount)
{
    float row = floor(p.y * 5.2);
    float offset = fmod(abs(row), 2.0) * 0.5;
    float bx = frac(p.x * 2.15 + offset);
    float by = frac(p.y * 5.2);

    float mortar = smoothstep(0.0, 0.045, bx) * smoothstep(1.0, 0.955, bx)
                 * smoothstep(0.0, 0.085, by) * smoothstep(1.0, 0.915, by);

    float id = Hash21(float2(floor(p.x * 2.15 + offset), row));
    float grain = Fbm3D(p * 18.0);

    float3 brick = lerp(float3(0.18, 0.072, 0.048), float3(0.29, 0.115, 0.068), id);
    brick *= (0.82 + 0.36 * grain);
    float3 mortarCol = float3(0.11, 0.095, 0.082) * (0.85 + 0.3 * grain);

    float3 col = lerp(mortarCol, brick, mortar);
    // Soot darkening near the firebox arch & interior
    float soot = saturate(sootAmount * (0.65 + 0.45 * grain));
    col = lerp(col, float3(0.018, 0.015, 0.014), soot * 0.88);
    return col;
}

float3 ClockDialColor(float2 dxy)
{
    float r = length(dxy);
    float3 col = float3(0.88, 0.82, 0.70);
    // Outer brass ring
    if (r > 0.094) return float3(0.68, 0.52, 0.22);

    // Hour tick marks
    float ang = atan2(dxy.x, dxy.y);
    float ticks = abs(sin(ang * 6.0));
    if (r > 0.074 && r < 0.088 && ticks < 0.08)
        col = float3(0.10, 0.08, 0.06);

    // Hands driven by Windows local time
    float2 hDir = float2(sin(gClockHourAngle), cos(gClockHourAngle));
    float2 mDir = float2(sin(gClockMinAngle),  cos(gClockMinAngle));
    float2 sDir = float2(sin(gClockSecAngle),  cos(gClockSecAngle));

    float hDist = length(dxy - hDir * clamp(dot(dxy, hDir), 0.0, 0.052));
    float mDist = length(dxy - mDir * clamp(dot(dxy, mDir), 0.0, 0.076));
    float sDist = length(dxy - sDir * clamp(dot(dxy, sDir), 0.0, 0.080));

    if (hDist < 0.0055 || mDist < 0.0038) col = float3(0.06, 0.05, 0.04);
    if (sDist < 0.0020) col = float3(0.55, 0.12, 0.08);
    if (r < 0.008) col = float3(0.68, 0.52, 0.22);
    return col;
}

struct SceneOut
{
    float4 color : SV_Target0;
    float  depth : SV_Depth;
};

SceneOut PSScene(VSOut input)
{
    SceneOut o;
    float2 ndc = input.uv * 2.0 - 1.0;
    ndc.y = -ndc.y;

    float3 ro = gCameraPos;
    float3 rd = normalize(gCameraFwd + ndc.x * gAspect * gFovScale * gCameraRight + ndc.y * gFovScale * gCameraUp);

    // Raymarch scene SDF
    float t = 0.05;
    float maxT = 12.0;
    int mat = MAT_NONE;
    bool hit = false;
    [loop]
    for (int i = 0; i < 96; ++i)
    {
        float3 p = ro + rd * t;
        float2 res = MapScene(p, mat);
        if (res.x < 0.0025)
        {
            hit = true;
            break;
        }
        t += res.x * 0.92;
        if (t > maxT) break;
    }

    // Store linear depth normalized to [0..1] over [0..12] for volumetric fire occlusion
    o.depth = hit ? saturate(t / 12.0) : 1.0;

    if (!hit)
    {
        o.color = float4(0.010, 0.008, 0.009, 1.0);
        return o;
    }

    float3 p = ro + rd * t;
    float3 n = CalcNormal(p);
    float3 viewDir = -rd;

    // Base albedo & emission
    float3 albedo = float3(0.08, 0.06, 0.05);
    float3 emissive = float3(0, 0, 0);
    float rough = 0.85;
    float metal = 0.0;

    if (mat == MAT_BRICK)
    {
        float soot = smoothstep(0.42, 0.04, abs(p.x)) * smoothstep(1.42, 0.65, p.y);
        albedo = BrickColor(p, soot * 0.65);
        rough = 0.72;
    }
    else if (mat == MAT_ARCH_SOOT)
    {
        float soot = smoothstep(0.0, 1.15, p.y) * 0.82 + 0.28;
        albedo = BrickColor(p * float3(1.1, 1.15, 1.0), soot);
        rough = 0.84;
    }
    else if (mat == MAT_HEARTH)
    {
        float stone = Fbm3D(p * 6.0);
        albedo = lerp(float3(0.085, 0.078, 0.072), float3(0.14, 0.125, 0.115), stone);
        // Ash dusting near firebox front
        float ash = smoothstep(0.65, 0.15, length(p.xz - float2(0, 0.12))) * Fbm3D(p * 14.0);
        albedo = lerp(albedo, float3(0.22, 0.20, 0.18), ash * 0.45);
        rough = 0.36; // polished stone hearth catches warm fire reflections
    }
    else if (mat == MAT_IRON)
    {
        float wear = ValueNoise3D(p * 30.0);
        albedo = lerp(float3(0.032, 0.032, 0.036), float3(0.085, 0.078, 0.072), wear);
        metal = 0.88;
        rough = 0.26; // gleaming wrought iron highlights
    }
    else if (mat == MAT_LOG)
    {
        float n1 = Fbm3D(p * 12.0);
        float n2 = ValueNoise3D(p * 36.0);
        float rings = 0.5 + 0.5 * sin(length(p.yz - float2(0.25, 0.0)) * 95.0 + n1 * 6.0);

        // Charring stronger on underside & center closer to the ember bed
        float centerHeat = smoothstep(0.75, 0.10, abs(p.x)) * smoothstep(0.58, 0.10, p.y);
        float charMask = saturate(centerHeat * (0.65 + 0.55 * n1));
        float ashMask = smoothstep(0.55, 0.85, n2) * smoothstep(0.38, 0.08, p.y) * 0.65;

        float3 rawWood = lerp(float3(0.14, 0.075, 0.036), float3(0.24, 0.135, 0.068), rings);
        float3 charCol = float3(0.018, 0.016, 0.016);
        float3 ashCol  = float3(0.16, 0.15, 0.14);

        albedo = lerp(rawWood, charCol, charMask);
        albedo = lerp(albedo, ashCol, ashMask);

        // Glowing ember cracks inside charred bark
        float crack = smoothstep(0.66, 0.90, Fbm3D(p * 24.0 + float3(0.0, gTime * 0.02, 0.0)));
        float emberPulse = 0.72 + 0.28 * sin(gTime * 0.85 + p.x * 7.2 + p.z * 5.1);
        float glow = crack * charMask * emberPulse * gFireIntensityF;
        emissive = lerp(float3(1.1, 0.16, 0.02), float3(2.8, 0.95, 0.18), glow) * glow * 1.9;
        rough = 0.94;
    }
    else if (mat == MAT_EMBERBED)
    {
        float eNoise = Fbm3D(p * 11.0);
        float eFine  = ValueNoise3D(p * 28.0);
        float distC  = length(p.xz * float2(0.85, 1.35));
        float mask   = smoothstep(0.82, 0.12, distC);
        float pulse  = 0.55 + 0.45 * sin(gTime * 0.68 + eNoise * 9.0 + p.x * 4.5);
        float glow   = mask * smoothstep(0.28, 0.80, eNoise * 0.65 + eFine * 0.35) * pulse * gFireIntensityF;

        albedo = lerp(float3(0.03, 0.025, 0.025), float3(0.16, 0.14, 0.13), smoothstep(0.55, 0.90, eFine));
        emissive = lerp(float3(0.95, 0.10, 0.01), float3(3.1, 1.15, 0.22), saturate(glow * 1.25)) * glow * 2.4;
        rough = 0.98;
    }
    else if (mat == MAT_MANTEL)
    {
        float wood = Fbm3D(p * float3(2.5, 14.0, 6.0));
        albedo = lerp(float3(0.08, 0.044, 0.024), float3(0.16, 0.088, 0.048), wood);
        rough = 0.28; // varnished wood catches warm firelight sheen
    }
    else if (mat == MAT_WALL)
    {
        albedo = float3(0.020, 0.017, 0.019);
        rough = 0.95;
    }
    else if (mat == MAT_SPRUCE)
    {
        float g = ValueNoise3D(p * 30.0);
        albedo = lerp(float3(0.022, 0.068, 0.032), float3(0.045, 0.115, 0.048), g);
        rough = 0.86;
    }
    else if (mat == MAT_STOCKING1)
    {
        float knit = sin(p.y * 140.0) * 0.08 + 0.92;
        albedo = float3(0.32, 0.038, 0.042) * knit;
        rough = 0.95;
    }
    else if (mat == MAT_STOCKING2)
    {
        float knit = sin(p.y * 140.0) * 0.08 + 0.92;
        albedo = float3(0.038, 0.165, 0.072) * knit;
        rough = 0.95;
    }
    else if (mat == MAT_CUFF)
    {
        albedo = float3(0.46, 0.42, 0.36);
        rough = 0.96;
    }
    else if (mat == MAT_CANDLE)
    {
        albedo = float3(0.62, 0.55, 0.44);
        emissive = float3(0.28, 0.13, 0.04) * smoothstep(1.58, 1.82, p.y);
        rough = 0.55;
    }
    else if (mat == MAT_FLAME_C)
    {
        emissive = float3(3.6, 1.95, 0.65);
    }
    else if (mat == MAT_BRASS)
    {
        albedo = float3(0.76, 0.58, 0.24);
        metal = 0.96;
        rough = 0.16;
    }
    else if (mat == MAT_CLOCK)
    {
        float2 dxy = p.xy - float2(0.0, 1.74);
        albedo = ClockDialColor(dxy);
        emissive = albedo * 0.05;
        rough = 0.12; // glossy clock glass
    }
    else if (mat == MAT_BAUBLE_R || mat == MAT_BAUBLE_G || mat == MAT_BAUBLE_B)
    {
        if (mat == MAT_BAUBLE_R)      albedo = float3(0.68, 0.055, 0.055);
        else if (mat == MAT_BAUBLE_G) albedo = float3(0.88, 0.64, 0.18);
        else                          albedo = float3(0.10, 0.30, 0.72);
        metal = 0.96;
        rough = 0.06; // mirror-like glass ornament

        // True reflected view vector pointing into the flickering fireplace & candles!
        float3 refl = reflect(-viewDir, n);
        float3 toFire = normalize(gLightPos - p);
        float fireAlign = max(dot(refl, toFire), 0.0);

        // Animated flame tongue reflection inside the bauble glass
        float flameWave = Fbm3D(refl * 6.5 + float3(0.0, -gTime * 1.9, gTime * 0.4));
        float fireImg = pow(fireAlign, 4.5) * (0.65 + 0.85 * flameWave) * gLightIntensity;
        float fireCore = pow(fireAlign, 22.0) * (1.0 + 0.5 * flameWave) * gLightIntensity;

        // Crisp specular reflection of the bright room/window/fire edge
        float fres = pow(1.0 - max(dot(n, viewDir), 0.0), 2.4);
        float3 envRefl = lerp(albedo, float3(1.0, 0.85, 0.65), fres * 0.6)
                       * (gLightColor * (fireImg * 1.85 + fireCore * 3.8) + float3(0.12, 0.14, 0.22) * fres);
        emissive = envRefl;
    }
    else if (mat == MAT_BUNNY_FUR)
    {
        float fNoise = ValueNoise3D(p * 85.0);
        albedo = lerp(float3(0.68, 0.65, 0.62), float3(0.84, 0.81, 0.78), fNoise);
        rough = 0.92;
        // Soft velvety plush rim sheen catching warm firelight
        float velvet = pow(1.0 - max(dot(n, viewDir), 0.0), 2.5);
        emissive = gLightColor * velvet * gLightIntensity * 0.095;
    }
    else if (mat == MAT_BUNNY_PNK)
    {
        albedo = float3(0.76, 0.42, 0.44);
        rough = 0.70;
    }
    else if (mat == MAT_BUNNY_EYE)
    {
        // Glossy black glass bead eyes with crisp warm fire reflection!
        albedo = float3(0.012, 0.010, 0.012);
        metal = 0.96;
        rough = 0.03;
        float3 refl = reflect(-viewDir, n);
        float3 toFire = normalize(gLightPos - p);
        float fireAlign = max(dot(refl, toFire), 0.0);
        float fireSpark = pow(fireAlign, 18.0) * gLightIntensity * 4.5
                        + pow(fireAlign, 4.0) * gLightIntensity * 1.15;
        float fres = pow(1.0 - max(dot(n, viewDir), 0.0), 2.2);
        emissive = gLightColor * fireSpark + float3(0.35, 0.30, 0.25) * fres * 0.45;
    }

    // Dynamic firelight following the live simulation
    float3 lVec = gLightPos - p;
    float lDist = length(lVec);
    float3 lDir = lVec / max(lDist, 0.001);
    float ndl = max(dot(n, lDir), 0.0);
    float atten = gLightIntensity / (0.28 + lDist * lDist * 1.05);

    // Soft shadow only for interior firebox / nearby surfaces
    float shadow = 1.0;
    if (lDist < 2.2 && ndl > 0.001)
    {
        shadow = CalcSoftShadow(p + n * 0.015, lDir, min(lDist, 1.6));
    }

    float3 hDir = normalize(lDir + viewDir);
    float specPow = lerp(12.0, 140.0, pow(1.0 - rough, 1.5));
    float spec = pow(max(dot(n, hDir), 0.0), specPow) * lerp(0.12, 1.65, max(metal, 1.0 - rough));
    float fresnelAll = pow(1.0 - max(dot(n, viewDir), 0.0), 4.0);

    // Subtle global reflected fire sheen for hearth, mantel, iron, brass, candles
    float3 reflDir = reflect(-viewDir, n);
    float3 fireReflTint = lerp(float3(1.0, 0.65, 0.35), albedo, metal)
                        * pow(max(dot(reflDir, lDir), 0.0), lerp(3.0, 16.0, 1.0 - rough))
                        * (1.0 - rough) * (0.28 + 0.72 * fresnelAll) * atten * gLightColor;

    float3 diffuse = albedo * (1.0 - metal * 0.72);
    float3 fireLight = (diffuse * ndl + spec * lerp(float3(1.0, 0.90, 0.75), albedo, metal)) * gLightColor * atten * shadow
                     + fireReflTint * shadow * 0.55;

    // Gentle candle glow on mantel edges & hearth floor
    float3 candleLight = float3(0, 0, 0);
    if (gDecorEnabled > 0.5)
    {
        static const float3 kCLPos[6] = {
            float3(-1.32, 1.87, 0.28),
            float3(-1.14, 1.77, 0.34),
            float3( 1.14, 1.81, 0.34),
            float3( 1.32, 1.89, 0.28),
            float3(-1.12, 0.25, 0.50),
            float3( 1.12, 0.20, 0.50),
        };
        [unroll]
        for (int cIdx = 0; cIdx < 6; ++cIdx)
        {
            float3 cv = kCLPos[cIdx] - p;
            float cd = length(cv);
            if (cd < 1.15)
            {
                float cndl = max(dot(n, cv / max(cd, 0.001)), 0.0);
                float cAtt = 0.075 / (0.04 + cd * cd * 3.8);
                candleLight += diffuse * cndl * float3(1.45, 0.72, 0.24) * cAtt;
            }
        }
    }

    // Cool subtle winter room ambient fill so silhouettes remain legible
    float3 ambient = albedo * float3(0.055, 0.062, 0.088);

    float3 finalCol = emissive + fireLight + candleLight + ambient;
    o.color = float4(finalCol, 1.0);
    return o;
}

// ------------------------------------------------------------
// Secondary monitor shader: soft warm fire glow on brick wall
// ------------------------------------------------------------
float4 PSBrickGlow(VSOut input) : SV_Target0
{
    float2 ndc = input.uv * 2.0 - 1.0;
    float3 p = float3(ndc.x * gAspect * 1.4, ndc.y * 1.1 + 0.5, 0.0);
    float3 col = BrickColor(p, 0.22);

    float d = length((input.uv - float2(0.5, 0.62)) * float2(gAspect, 1.0));
    float flicker = 0.85 + 0.15 * sin(gTime * 1.3) + 0.08 * sin(gTime * 2.9);
    float glow = exp(-d * d * 2.2) * flicker * gLightIntensity * 0.42;

    float3 lit = col * (float3(0.06, 0.06, 0.08) + gLightColor * glow);
    lit = ACESFilm(lit * 1.1);
    lit = pow(max(lit, 0.0), 1.0 / 2.2);
    // Dithering against gradient banding
    float dither = (Hash21(input.pos.xy + gTime) - 0.5) * (1.0 / 255.0);
    return float4(saturate(lit + dither), 1.0);
}
