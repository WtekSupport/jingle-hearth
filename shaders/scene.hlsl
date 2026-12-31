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
#define MAT_STAR_GLS  23
#define MAT_RIBBON_R  24
#define MAT_RIBBON_G  25
#define MAT_GIFT_G    26
#define MAT_GIFT_R    27
#define MAT_GIFT_B    28

float sdTorusZ(float3 p, float2 t)
{
    float2 q = float2(length(p.xy) - t.x, p.z);
    return length(q) - t.y;
}

float2 MapScene(float3 p, out int outMat)
{
    float d = 100.0;
    outMat = MAT_WALL;

    // Firebox opening ~ 1.6 wide, 1.08 tall (leaves headroom above lowered mantelpiece for 2-3 rows of globes)
    const float fw = 0.86;
    const float fh = 1.08;
    const float fd = 0.44;

    // 1. Wide, deep stone hearth tabletop (comfortably seats 80-90+ snow globes in staggered rows)
    float dHearth = sdRoundBox(p - float3(0, -0.06, 0.56), float3(2.35, 0.065, 0.72), 0.02);
    if (dHearth < d) { d = dHearth; outMat = MAT_HEARTH; }

    // Firebox inner floor (ash & embers)
    float bedBound = sdBox(p - float3(0, 0.02, -0.05), float3(fw + 0.04, 0.10, fd + 0.08));
    if (bedBound < d)
    {
        if (bedBound > 0.03)
        {
            d = min(d, bedBound);
        }
        else
        {
            float bedBump = (Fbm3D(p * 6.5 + float3(1.2, 0.0, 3.4)) - 0.5) * 0.055;
            float dBed = sdBox(p - float3(0, 0.02 + bedBump * 0.5, -0.05), float3(fw - 0.02, 0.045, fd + 0.04));
            if (dBed < d) { d = dBed; outMat = MAT_EMBERBED; }
        }
    }

    // 2. Back wall of firebox (slightly curved inward)
    float backCurve = (p.x * p.x) * 0.14;
    float dBack = p.z + fd - backCurve;
    float backBound = sdBox(p - float3(0, 0.60, -fd), float3(fw + 0.14, fh * 0.55 + 0.10, 0.28));
    if (backBound < d)
    {
        if (backBound > 0.03)
        {
            d = min(d, backBound);
        }
        else if (dBack < d)
        {
            d = dBack;
            outMat = MAT_ARCH_SOOT;
        }
    }

    // 3. Outer brick surround wall with arched firebox cutout
    float archY = fh - 0.26 * (p.x / fw) * (p.x / fw);
    float dOuterWall = sdBox(p - float3(0, 1.0, -0.22), float3(2.8, 2.2, 0.48));
    float dCavity = max(abs(p.x) - fw, p.y - archY);
    dCavity = max(dCavity, -(p.y + 0.01));
    dCavity = max(dCavity, -(p.z + fd - backCurve));
    float dSurround = max(dOuterWall, -dCavity);
    if (dSurround < d)
    {
        d = dSurround;
        outMat = (p.z < 0.14 && abs(p.x) < fw + 0.08 && p.y < archY + 0.08) ? MAT_ARCH_SOOT : MAT_BRICK;
    }

    // Subtle dark room wall beyond the brick chimney breast (positive in front: p.z > 0.06)
    float dRoomWall = p.z - 0.06;
    if (dRoomWall < d && (abs(p.x) > 1.38 || p.y > 1.62))
    {
        d = dRoomWall;
        outMat = MAT_WALL;
    }

    // 4. Brick arch trim lip (conservative bound)
    float archBound = sdBox(p - float3(0, 0.95, 0.26), float3(fw + 0.26, 0.40, 0.10));
    if (archBound < d)
    {
        if (archBound > 0.025)
        {
            d = min(d, archBound);
        }
        else
        {
            float archDist = abs(length(float2(p.x * 0.72, (p.y - 0.48) * 1.15)) - 0.70);
            float dArch = max(archDist - 0.10, abs(p.z - 0.26) - 0.05);
            if (dArch < d) { d = dArch; outMat = MAT_BRICK; }
        }
    }

    // 5. Wrought-iron grate (horizontal bars + 2 vertical andirons, conservative bound)
    float grateBound = sdBox(p - float3(0, 0.18, 0.04), float3(0.72, 0.24, 0.36));
    if (grateBound < d)
    {
        if (grateBound > 0.025)
        {
            d = min(d, grateBound);
        }
        else
        {
            float barY = 0.085;
            float dGrate = min(
                sdCapsule(p, float3(-0.56, barY,  0.24), float3(0.56, barY,  0.24), 0.016),
                sdCapsule(p, float3(-0.56, barY, -0.22), float3(0.56, barY, -0.22), 0.016)
            );
            [loop]
            for (int r = 0; r < 5; ++r)
            {
                float rx = lerp(-0.46, 0.46, r / 4.0);
                float dRib = sdCapsule(p, float3(rx, barY, -0.22), float3(rx, barY, 0.24), 0.013);
                float dLeg = sdCapsule(p, float3(rx, 0.0, 0.24), float3(rx, barY, 0.24), 0.014);
                dGrate = min(dGrate, min(dRib, dLeg));
            }
            float sx = abs(p.x);
            float dPost = sdCapsule(float3(sx, p.y, p.z), float3(0.62, 0.0, 0.30), float3(0.62, 0.30, 0.30), 0.022);
            float dBall = length(float3(sx - 0.62, p.y - 0.33, p.z - 0.30)) - 0.036;
            dGrate = min(dGrate, min(dPost, dBall));
            if (dGrate < d) { d = dGrate; outMat = MAT_IRON; }
        }
    }

    // 6. Procedural logs (bark ridges + slight organic bend, conservative bound)
    float logsBound = sdBox(p - float3(0, 0.35, 0.0), float3(0.78, 0.36, 0.34));
    if (logsBound < d)
    {
        if (logsBound > 0.025)
        {
            d = min(d, logsBound);
        }
        else
        {
            float dLogs = 100.0;
            [loop]
            for (int i = 0; i < 5; ++i)
            {
                float3 a, b; float rad;
                GetLogParams(i, gLogSettleF, a, b, rad);
                float dl = sdCapsule(p, a, b, rad);
                if (dl < 0.04)
                {
                    float bark = (ValueNoise3D(p * 26.0 + i * 7.3) - 0.5) * 0.014
                               + (ValueNoise3D(p * 62.0 + i * 3.1) - 0.5) * 0.006;
                    dl += bark;
                }
                dLogs = min(dLogs, dl);
            }
            if (dLogs < d) { d = dLogs; outMat = MAT_LOG; }
        }
    }

    // 7. Wooden mantelpiece (lowered by -0.12 so 2-3 rows of globes are completely visible with headroom!)
    float dMantelMain = sdRoundBox(p - float3(0, 1.36, 0.26), float3(1.60, 0.068, 0.28), 0.016);
    float dMantelTrim = sdRoundBox(p - float3(0, 1.28, 0.23), float3(1.52, 0.032, 0.22), 0.010);
    float dMantel = min(dMantelMain, dMantelTrim);
    if (dMantel < d) { d = dMantel; outMat = MAT_MANTEL; }

    // 7.5 Two wooden side wall shelves (left above antique clock & right beside Christmas tree) with wrought-iron brackets
    {
        // Left shelf: x in [-2.10, -1.02], top surface y = 0.822, z in [0.10, 0.50]
        float leftShBound = sdBox(p - float3(-1.56, 0.72, 0.30), float3(0.60, 0.20, 0.26));
        if (leftShBound < d)
        {
            if (leftShBound > 0.025)
            {
                d = min(d, leftShBound);
            }
            else
            {
                float dShL = sdRoundBox(p - float3(-1.56, 0.790, 0.30), float3(0.54, 0.022, 0.20), 0.010);
                if (dShL < d) { d = dShL; outMat = MAT_MANTEL; }

                // Two wrought-iron support brackets under left shelf
                float dBrkL = min(
                    min(sdCapsule(p, float3(-1.90, 0.765, 0.14), float3(-1.90, 0.62, 0.14), 0.013),
                        sdCapsule(p, float3(-1.90, 0.62, 0.14), float3(-1.90, 0.765, 0.44), 0.012)),
                    min(sdCapsule(p, float3(-1.20, 0.765, 0.26), float3(-1.20, 0.62, 0.26), 0.013),
                        sdCapsule(p, float3(-1.20, 0.62, 0.26), float3(-1.20, 0.765, 0.44), 0.012))
                );
                if (dBrkL < d) { d = dBrkL; outMat = MAT_IRON; }
            }
        }

        // Right shelf: x in [1.02, 1.78], top surface y = 0.822, z in [0.10, 0.50]
        float rightShBound = sdBox(p - float3(1.40, 0.72, 0.30), float3(0.46, 0.20, 0.26));
        if (rightShBound < d)
        {
            if (rightShBound > 0.025)
            {
                d = min(d, rightShBound);
            }
            else
            {
                float dShR = sdRoundBox(p - float3(1.40, 0.790, 0.30), float3(0.38, 0.022, 0.20), 0.010);
                if (dShR < d) { d = dShR; outMat = MAT_MANTEL; }

                // Two wrought-iron support brackets under right shelf
                float dBrkR = min(
                    min(sdCapsule(p, float3(1.16, 0.765, 0.26), float3(1.16, 0.62, 0.26), 0.013),
                        sdCapsule(p, float3(1.16, 0.62, 0.26), float3(1.16, 0.765, 0.44), 0.012)),
                    min(sdCapsule(p, float3(1.64, 0.765, 0.14), float3(1.64, 0.62, 0.14), 0.013),
                        sdCapsule(p, float3(1.64, 0.62, 0.14), float3(1.64, 0.765, 0.44), 0.012))
                );
                if (dBrkR < d) { d = dBrkR; outMat = MAT_IRON; }
            }
        }
    }

    // 8. Optional Festive Decor
    if (gDecorEnabled > 0.5)
    {
        // Spruce branch draped along mantel front edge (conservative bound)
        float brBound = sdBox(p - float3(-0.02, 1.44, 0.42), float3(1.40, 0.14, 0.12));
        if (brBound < d)
        {
            if (brBound > 0.025)
            {
                d = min(d, brBound);
            }
            else
            {
                float branchWave = sin(p.x * 2.6 + 0.5) * 0.045;
                float dBranch = sdCapsule(p, float3(-1.32, 1.44 + branchWave * 0.5, 0.42),
                                             float3( 1.28, 1.45 + branchWave, 0.41), 0.038);
                if (dBranch < 0.08 && abs(p.x) < 1.38)
                {
                    float needles = (ValueNoise3D(p * 42.0) - 0.5) * 0.036;
                    dBranch += needles;
                }
                if (dBranch < d) { d = dBranch; outMat = MAT_SPRUCE; }
            }
        }

        // Two knitted stockings gently swaying from mantel hooks (tucked closer to the fireplace arch, clear of side shelves!)
        float sockBound = sdBox(float3(abs(p.x) - 0.94, p.y - 1.06, p.z - 0.46), float3(0.22, 0.28, 0.14));
        if (sockBound < d)
        {
            if (sockBound > 0.025)
            {
                d = min(d, sockBound);
            }
            else
            {
                [loop]
                for (int st = 0; st < 2; ++st)
                {
                    float sx = (st == 0) ? -0.94 : 0.94;
                    float angle = sin(gTime * 0.95 + st * 2.2) * 0.065 + sin(gTime * 1.7 + st) * 0.02;
                    float3 sp = p - float3(sx, 1.26, 0.46);
                    float ca = cos(angle), sa = sin(angle);
                    sp.xy = float2(ca * sp.x - sa * sp.y, sa * sp.x + ca * sp.y);
                    float dCuff = sdRoundBox(sp - float3(0, -0.02, 0), float3(0.072, 0.045, 0.028), 0.018);
                    float dLegS = sdCapsule(sp, float3(0, -0.06, 0), float3(0, -0.32, 0), 0.056);
                    float dFoot = sdCapsule(sp, float3(0, -0.32, 0), float3(st == 0 ? 0.10 : -0.10, -0.35, 0.01), 0.054);
                    float dSock = smin(dLegS, dFoot, 0.025);
                    if (dCuff < d) { d = dCuff; outMat = MAT_CUFF; }
                    if (dSock < d) { d = dSock; outMat = (st == 0) ? MAT_STOCKING1 : MAT_STOCKING2; }
                }
            }
        }

        // Six wax candles with melted wax drips (two conservative bounds: mantel sides + hearth)
        float cMantelBound = sdBox(float3(abs(p.x) - 1.23, p.y - 1.62, p.z - 0.31), float3(0.24, 0.28, 0.16));
        float cHearthBound = sdBox(float3(abs(p.x) - 1.04, p.y - 0.15, p.z - 0.49), float3(0.22, 0.22, 0.14));
        float cAnyBound = min(cMantelBound, cHearthBound);
        if (cAnyBound < d)
        {
            if (cAnyBound > 0.025)
            {
                d = min(d, cAnyBound);
            }
            else
            {
                static const float3 kCandlePos[6] = {
                    float3(-1.32, 1.42, 0.28),
                    float3(-1.14, 1.42, 0.34),
                    float3( 1.14, 1.42, 0.34),
                    float3( 1.32, 1.42, 0.28),
                    float3(-0.96, 0.00, 0.48), // left hearth candle right next to antique clock
                    float3( 1.12, 0.00, 0.50),
                };
                static const float kCandleH[6] = { 0.145, 0.095, 0.115, 0.155, 0.105, 0.080 };
                static const float kCandleR[6] = { 0.032, 0.028, 0.030, 0.032, 0.040, 0.036 };

                [loop]
                for (int cIdx = 0; cIdx < 6; ++cIdx)
                {
                    float ch = kCandleH[cIdx];
                    float cr = kCandleR[cIdx];
                    float3 cp = p - (kCandlePos[cIdx] + float3(0, ch, 0));
                    float cDist = length(cp) - (ch + 0.10);
                    if (cDist > d) continue;

                    float dBase = sdCylinderY(cp - float3(0, -ch + 0.01, 0), 0.012, cr * 1.7);
                    float dWax  = sdCylinderY(cp, ch, cr);

                    if (dWax < 0.022 && cp.y > -ch * 0.4 && cp.y < ch + 0.01)
                    {
                        float ang = atan2(cp.z, cp.x);
                        float dripWave = pow(max(0.0, sin(ang * 4.0 + cIdx * 1.7) * 0.5 + 0.5), 3.0)
                                       + pow(max(0.0, cos(ang * 7.0 - cIdx * 2.3) * 0.5 + 0.5), 5.0) * 0.85;
                        float dripLen = ch * (0.28 + 0.65 * dripWave);
                        float topDist = ch - cp.y;
                        float dripMask = smoothstep(dripLen + 0.018, dripLen - 0.008, topDist) * smoothstep(-0.01, 0.012, topDist);
                        float blob = exp(-pow((topDist - dripLen) * 55.0, 2.0)) * step(0.18, dripWave);
                        float rim = smoothstep(ch - 0.015, ch + 0.004, cp.y) * (0.5 + 0.5 * sin(ang * 5.0 + cIdx));
                        dWax -= (dripMask * 0.0042 + blob * 0.0038 + rim * 0.0022);
                    }

                    if (dBase < d) { d = dBase; outMat = MAT_BRASS; }
                    if (dWax < d)  { d = dWax;  outMat = MAT_CANDLE; }

                    float flk = sin(gTime * (6.5 + cIdx * 0.7) + cIdx * 3.2) * 0.006
                              + sin(gTime * (12.1 + cIdx * 1.1) + cIdx) * 0.003;
                    float3 fp = cp - float3(flk, ch + 0.042, 0);
                    fp.xz *= 1.85;
                    float dFlame = length(fp) - 0.022;
                    if (dFlame < d) { d = dFlame; outMat = MAT_FLAME_C; }
                }
            }
        }

        // Plush white bunny sitting on the left side of the mantelpiece (conservative bound)
        float bunnyBound = sdBox(p - float3(-0.76, 1.62, 0.38), float3(0.20, 0.24, 0.18));
        if (bunnyBound < d)
        {
            if (bunnyBound > 0.025)
            {
                d = min(d, bunnyBound);
            }
            else
            {
                float3 bp = p - float3(-0.76, 1.428, 0.38);
                float ba = -0.34;
                float cb = cos(ba), sb = sin(ba);
                bp.xz = float2(cb * bp.x - sb * bp.z, sb * bp.x + cb * bp.z);

                float fur = 0.0;
                if (length(bp - float3(0, 0.14, 0)) < 0.34)
                    fur = (ValueNoise3D(bp * 62.0) - 0.5) * 0.0045;

                float dBody = length((bp - float3(0, 0.088, 0)) * float3(1.05, 0.92, 1.0)) - 0.088;
                float dHead = length((bp - float3(0, 0.205, 0.012)) * float3(0.96, 1.04, 0.94)) - 0.068;
                float dBodyHead = smin(dBody, dHead, 0.024) + fur;

                float dFootL = length((bp - float3(-0.044, 0.024, 0.062)) * float3(1.2, 1.5, 0.8)) - 0.032 + fur;
                float dFootR = length((bp - float3( 0.044, 0.024, 0.062)) * float3(1.2, 1.5, 0.8)) - 0.032 + fur;
                float dPawL  = sdCapsule(bp, float3(-0.052, 0.125, 0.030), float3(-0.038, 0.085, 0.072), 0.020) + fur;
                float dPawR  = sdCapsule(bp, float3( 0.052, 0.125, 0.030), float3( 0.038, 0.085, 0.072), 0.020) + fur;
                float dTail  = length(bp - float3(0, 0.062, -0.095)) - 0.030 + fur;
                float dEarL  = sdCapsule(bp, float3(-0.030, 0.258, 0.005), float3(-0.056, 0.375, -0.018), 0.022) + fur;
                float dEarR  = sdCapsule(bp, float3( 0.030, 0.258, 0.005), float3( 0.064, 0.358,  0.008), 0.022) + fur;

                float dBunny = min(min(dBodyHead, dTail), min(min(dFootL, dFootR), min(dPawL, dPawR)));
                dBunny = smin(dBunny, min(dEarL, dEarR), 0.012);
                if (dBunny < d) { d = dBunny; outMat = MAT_BUNNY_FUR; }

                float dNose = length(bp - float3(0, 0.198, 0.081)) - 0.0095;
                float dInnerL = sdCapsule(bp, float3(-0.028, 0.270, 0.024), float3(-0.052, 0.358, 0.002), 0.008);
                float dInnerR = sdCapsule(bp, float3( 0.028, 0.270, 0.024), float3( 0.058, 0.342, 0.024), 0.008);
                float dPink = min(dNose, min(dInnerL, dInnerR));
                if (dPink < d) { d = dPink; outMat = MAT_BUNNY_PNK; }

                float dEyeL = length(bp - float3(-0.026, 0.220, 0.072)) - 0.0115;
                float dEyeR = length(bp - float3( 0.026, 0.220, 0.072)) - 0.0115;
                float dEyes = min(dEyeL, dEyeR);
                if (dEyes < d) { d = dEyes; outMat = MAT_BUNNY_EYE; }
            }
        }

        // Faceted glass Christmas star standing on its two bottom rays (conservative bound)
        float starBound = sdBox(p - float3(-0.56, 1.60, 0.35), float3(0.24, 0.23, 0.12));
        if (starBound < d)
        {
            if (starBound > 0.025)
            {
                d = min(d, starBound);
            }
            else
            {
                float3 stp = p - float3(-0.56, 1.582, 0.35);
                float sa = -0.18;
                float cs = cos(sa), sn = sin(sa);
                stp.xz = float2(cs * stp.x - sn * stp.z, sn * stp.x + cs * stp.z);

                float dStar = 100.0;
                [loop]
                for (int ri = 0; ri < 5; ++ri)
                {
                    float ang = ri * 1.2566371;
                    float ca = cos(ang), sa2 = sin(ang);
                    float2 q = float2(ca * stp.x - sa2 * stp.y, sa2 * stp.x + ca * stp.y);
                    float w = max(0.0, 1.0 - abs(q.y) / 0.19);
                    float dSpike = (abs(q.x) + abs(stp.z) * 1.15) - 0.052 * w;
                    dSpike = max(dSpike, q.y - 0.19);
                    dSpike = max(dSpike, -q.y - 0.040);
                    dStar = min(dStar, dSpike * 0.72);
                }
                float dCore = (length(stp.xy) + abs(stp.z) * 1.15) - 0.066;
                dStar = min(dStar, dCore * 0.78);
                if (dStar < d) { d = dStar; outMat = MAT_STAR_GLS; }
            }
        }

        // Evergreen Christmas tree boughs peeking in from right edge + glass baubles (conservative bound)
        float treeBound = sdBox(p - float3(1.94, 1.05, 0.48), float3(0.62, 1.05, 0.28));
        if (treeBound < d)
        {
            if (treeBound > 0.03)
            {
                d = min(d, treeBound);
            }
            else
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

                [loop]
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

                static const float3 kBaublePos[5] = {
                    float3(1.78, 1.58, 0.56),
                    float3(1.64, 1.18, 0.60),
                    float3(1.86, 0.96, 0.58),
                    float3(1.62, 0.64, 0.60),
                    float3(1.84, 0.38, 0.56),
                };
                static const float kBaubleR[5] = { 0.052, 0.058, 0.050, 0.056, 0.048 };
                static const int   kBaubleMat[5] = { MAT_BAUBLE_G, MAT_BAUBLE_R, MAT_BAUBLE_B, MAT_BAUBLE_G, MAT_BAUBLE_R };

                [loop]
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
    }

    // 9. Ornate antique gold baroque clock on the LEFT hearth floor (conservative bound!)
    float clockBound = sdBox(p - float3(-1.30, 0.28, 0.45), float3(0.32, 0.32, 0.20));
    if (clockBound < d)
    {
        if (clockBound > 0.025)
        {
            d = min(d, clockBound);
        }
        else
        {
            float3 cp = p - float3(-1.30, 0.255, 0.45);
            float ca = -0.30, sa = sin(ca), c2 = cos(ca);
            cp.xz = float2(c2 * cp.x - sa * cp.z, sa * cp.x + c2 * cp.z);

            float sx = abs(cp.x);
            float sz = abs(cp.z);

            // Stepped carved plinth base & 4 symmetric ball feet resting on hearth y = 0
            float dBase1 = sdRoundBox(cp - float3(0.0, -0.212, 0.0), float3(0.198, 0.022, 0.088), 0.010);
            float dBase2 = sdRoundBox(cp - float3(0.0, -0.174, 0.0), float3(0.164, 0.018, 0.076), 0.008);
            float dFoot  = length(float3(sx - 0.168, cp.y + 0.236, sz - 0.056)) - 0.020;

            // Cylindrical gold case + bold torus bezel ring
            float dBody  = max(length(cp.xy) - 0.162, abs(cp.z) - 0.062);
            float dBezel = sdTorusZ(cp - float3(0.0, 0.0, 0.060), float2(0.148, 0.018));

            // Real 3D baroque C-scroll & S-scroll filigree volutes + top crest scrolls
            float dScrollLow  = max(sdTorusZ(float3(sx - 0.195, cp.y + 0.095, cp.z - 0.012), float2(0.044, 0.015)), -(sx - 0.165));
            float dScrollHigh = max(sdTorusZ(float3(sx - 0.178, cp.y - 0.055, cp.z - 0.012), float2(0.036, 0.013)), -(sx - 0.155));
            float dCrest      = sdTorusZ(float3(sx - 0.075, cp.y - 0.168, cp.z - 0.010), float2(0.032, 0.012));

            // Sculpted central urn finial
            float dCrownStem = sdCylinderY(cp - float3(0.0, 0.198, 0.0), 0.022, 0.020);
            float dCrownOrb  = length(cp - float3(0.0, 0.234, 0.0)) - 0.024;

            float dGold = min(min(dBase1, dBase2), dFoot);
            dGold = min(dGold, min(dBody, dBezel));
            dGold = smin(dGold, min(min(dScrollLow, dScrollHigh), dCrest), 0.010);
            dGold = smin(dGold, min(dCrownStem, dCrownOrb), 0.010);
            if (dGold < d) { d = dGold; outMat = MAT_BRASS; }

            // Large recessed ivory-cream antique dial
            float dDial = max(length(cp.xy) - 0.136, abs(cp.z - 0.062) - 0.006);
            if (dDial < d) { d = dDial; outMat = MAT_CLOCK; }
        }
    }

    // 9.5 Realistic folded red satin Christmas bow centered above the fireplace (conservative bound)
    if (gDecorEnabled > 0.5)
    {
        float bowBound = sdBox(p - float3(0.0, 1.22, 0.54), float3(0.28, 0.30, 0.12));
        if (bowBound < d)
        {
            if (bowBound > 0.025)
            {
                d = min(d, bowBound);
            }
            else
            {
                float3 bwp = p - float3(0.0, 1.325, 0.535);
                float bx = abs(bwp.x);

                // Pinched wrapped center knot with gentle cloth gather creases
                float knotCrease = sin(bwp.y * 95.0) * 0.0015;
                float dKnot = sdRoundBox(bwp - float3(0, 0, 0.012), float3(0.028, 0.032, 0.022), 0.012) + knotCrease;

                // Hollow folded teardrop satin ribbon loops (open shadowed fold inside!)
                float u = saturate((bx - 0.015) / 0.155);
                float arch = sin(u * 3.14159265);
                float halfH = 0.016 + 0.044 * pow(max(1e-4, arch), 0.72);
                float ly = bwp.y - 0.010 * u;
                float zCenter = 0.018 * arch;
                float zHalf   = 0.020 * arch;
                float dShellZ = abs(abs(bwp.z - zCenter) - zHalf) - 0.0045;
                float pleat   = sin(ly * 70.0) * 0.0016;
                float dLoop   = max(max(dShellZ + pleat, abs(ly) - halfH), max(0.012 - bx, bx - 0.172)) * 0.75;

                // Draped flat ribbon tails with soft S-curve ripple & V-shaped swallowtail notches
                float v = saturate((-bwp.y - 0.015) / 0.275);
                float tailCx    = 0.024 + 0.072 * v + sin(v * 4.5) * 0.010;
                float tailZ     = 0.008 + sin(v * 6.5) * 0.009;
                float tailHalfW = lerp(0.020, 0.032, v);
                float tx = abs(bx - tailCx);
                float dStrip = max(max(tx - tailHalfW, abs(bwp.z - tailZ) - 0.0042), max(bwp.y + 0.015, -bwp.y - 0.290));
                float notchY = -0.290 + (tailHalfW - tx) * 0.85;
                float dNotch = -(bwp.y - notchY);
                float dTail  = max(dStrip, dNotch) * 0.78;

                float dBow = min(dKnot, min(dLoop, dTail));
                if (dBow < d) { d = dBow; outMat = MAT_RIBBON_R; }
            }
        }

        // 9.6 Christmas gift boxes wrapped with crossed satin ribbons on the hearth between the candles
        float giftsBoundL = sdBox(p - float3(-0.70, 0.11, 0.65), float3(0.24, 0.15, 0.22));
        float giftsBoundR = sdBox(p - float3( 0.82, 0.12, 0.62), float3(0.26, 0.16, 0.24));
        float giftsBound = min(giftsBoundL, giftsBoundR);
        if (giftsBound < d)
        {
            if (giftsBound > 0.025)
            {
                d = min(d, giftsBound);
            }
            else
            {
                static const float3 kGiftPos[4] = {
                    float3(-0.77, 0.005, 0.61), // Left emerald box with gold ribbon
                    float3(-0.62, 0.005, 0.72), // Left small crimson box with gold ribbon
                    float3( 0.76, 0.005, 0.58), // Right crimson box with gold ribbon
                    float3( 0.93, 0.005, 0.69), // Right royal blue box with red ribbon
                };
                static const float3 kGiftSize[4] = {
                    float3(0.085, 0.072, 0.082),
                    float3(0.056, 0.048, 0.056),
                    float3(0.088, 0.080, 0.084),
                    float3(0.068, 0.058, 0.068),
                };
                static const float kGiftRot[4] = { 0.26, -0.34, -0.22, 0.31 };
                static const int kGiftBoxMat[4] = { MAT_GIFT_G, MAT_GIFT_R, MAT_GIFT_R, MAT_GIFT_B };
                static const int kGiftRibMat[4] = { MAT_RIBBON_G, MAT_RIBBON_G, MAT_RIBBON_G, MAT_RIBBON_R };

                [loop]
                for (int gi = 0; gi < 4; ++gi)
                {
                    float3 sz = kGiftSize[gi];
                    float3 gp = p - (kGiftPos[gi] + float3(0, sz.y, 0));
                    float cg = cos(kGiftRot[gi]), sg = sin(kGiftRot[gi]);
                    gp.xz = float2(cg * gp.x - sg * gp.z, sg * gp.x + cg * gp.z);

                    // Box body + slightly wider lid overhang
                    float dBoxBody = sdRoundBox(gp, sz, 0.006);
                    float dLid     = sdRoundBox(gp - float3(0, sz.y * 0.72, 0), float3(sz.x + 0.008, sz.y * 0.28, sz.z + 0.008), 0.005);
                    float dGift    = min(dBoxBody, dLid);
                    if (dGift < d) { d = dGift; outMat = kGiftBoxMat[gi]; }

                    // Crossed satin ribbons hugging the box + cute tiny ribbon bow on top
                    float rw = sz.x * 0.19;
                    float dRibX = sdRoundBox(gp, float3(rw, sz.y + 0.006, sz.z + 0.012), 0.003);
                    float dRibZ = sdRoundBox(gp, float3(sz.x + 0.012, sz.y + 0.006, rw), 0.003);
                    float3 topP = gp - float3(0, sz.y + 0.016, 0);
                    float dTopBow = min(
                        sdTorusZ(float3(abs(topP.x) - rw * 1.15, topP.y, topP.z) * float3(0.85, 1.15, 1.0), float2(rw * 0.95, 0.007)),
                        length(topP) - rw * 0.48
                    );
                    float dRib = min(min(dRibX, dRibZ), dTopBow);
                    if (dRib < d) { d = dRib; outMat = kGiftRibMat[gi]; }
                }
            }
        }
    }

    // Optional centered clock kept compatible with settings toggle (conservative bound)
    if (gClockEnabled > 0.5)
    {
        float clkBound = sdBox(p - float3(0.0, 1.60, 0.36), float3(0.20, 0.22, 0.12));
        if (clkBound < d)
        {
            if (clkBound > 0.025)
            {
                d = min(d, clkBound);
            }
            else
            {
                float3 clkP = p - float3(0.0, 1.60, 0.36);
                float dCase = sdRoundBox(clkP, float3(0.145, 0.175, 0.068), 0.018);
                float dDial = max(length(clkP.xy - float2(0, 0.02)) - 0.105, abs(clkP.z - 0.069) - 0.008);
                if (dCase < d) { d = dCase; outMat = MAT_BRASS; }
                if (dDial < d) { d = dDial; outMat = MAT_CLOCK; }
            }
        }
    }

    return float2(d, float(outMat));
}

float3 CalcNormal(float3 p)
{
    int m;
    const float e = 0.0024;
    static const float3 kDirs[4] = {
        float3( 1, -1, -1),
        float3(-1, -1,  1),
        float3(-1,  1, -1),
        float3( 1,  1,  1)
    };
    float3 n = float3(0, 0, 0);
    [loop]
    for (int i = 0; i < 4; ++i)
    {
        n += kDirs[i] * MapScene(p + kDirs[i] * e, m).x;
    }
    return normalize(n);
}

float CalcSoftShadow(float3 ro, float3 rd, float maxT)
{
    float res = 1.0;
    float t = 0.03;
    int m;
    [loop]
    for (int i = 0; i < 12; ++i)
    {
        float h = MapScene(ro + rd * t, m).x;
        res = min(res, 6.0 * h / t);
        t += clamp(h, 0.025, 0.18);
        if (res < 0.02 || t > maxT) break;
    }
    return clamp(res, 0.08, 1.0);
}

// 4-tap SDF ambient occlusion for grounded contact shadows
float CalcAO(float3 p, float3 n)
{
    float occ = 0.0;
    float sca = 1.0;
    int m;
    [loop]
    for (int i = 0; i < 4; ++i)
    {
        float h = 0.018 + 0.055 * float(i);
        float d = MapScene(p + n * h, m).x;
        occ += (h - d) * sca;
        sca *= 0.70;
    }
    return clamp(1.0 - 2.4 * occ, 0.18, 1.0);
}

// Cook-Torrance GGX microfacet PBR lighting
float3 EvalPBR(float3 n, float3 v, float3 l, float3 albedo, float rough, float metal, float3 radiance)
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
    float Gv = ndv / (ndv * (1.0 - k) + k);
    float Gl = ndl / (ndl * (1.0 - k) + k);
    float G = Gv * Gl;

    float3 F0 = lerp(float3(0.04, 0.04, 0.04), albedo, metal);
    float3 F  = F0 + (1.0 - F0) * pow(max(1e-4, 1.0 - hdv), 5.0);

    float3 spec = (D * G * F) / max(4.0 * ndv * ndl, 1e-4);
    float3 kD   = (1.0 - F) * (1.0 - metal);
    float3 diff = kD * albedo * (1.0 / 3.14159265);
    return (diff + spec) * radiance * ndl;
}

float BrickHeight(float3 p)
{
    float row = floor(p.y * 5.2);
    float offset = fmod(abs(row), 2.0) * 0.5;
    float bx = frac(p.x * 2.15 + offset);
    float by = frac(p.y * 5.2);
    float mortar = smoothstep(0.0, 0.055, bx) * smoothstep(1.0, 0.945, bx)
                 * smoothstep(0.0, 0.095, by) * smoothstep(1.0, 0.905, by);
    float clay = ValueNoise3D(p * 22.0) * 0.18 + ValueNoise3D(p * 52.0) * 0.08;
    return mortar * 0.85 + clay * (0.4 + 0.6 * mortar);
}

float3 PerturbNormal(float3 p, float3 n, float3 dpdx, float strength, float hC, float hX, float hY, float hZ)
{
    float3 grad = float3(hX - hC, hY - hC, hZ - hC) / max(dpdx.x, 1e-4);
    grad -= n * dot(grad, n);
    return normalize(n - grad * strength);
}

float3 BrickColor(float3 p, float sootAmount)
{
    float row = floor(p.y * 5.2);
    float offset = fmod(abs(row), 2.0) * 0.5;
    float bx = frac(p.x * 2.15 + offset);
    float by = frac(p.y * 5.2);

    float mortar = smoothstep(0.0, 0.048, bx) * smoothstep(1.0, 0.952, bx)
                 * smoothstep(0.0, 0.088, by) * smoothstep(1.0, 0.912, by);

    float id = Hash21(float2(floor(p.x * 2.15 + offset), row));
    float grain = Fbm3D(p * 18.0);

    float3 brick = lerp(float3(0.18, 0.070, 0.044), float3(0.31, 0.118, 0.068), id);
    brick *= (0.78 + 0.42 * grain);
    float3 mortarCol = float3(0.105, 0.092, 0.080) * (0.82 + 0.34 * grain);

    float3 col = lerp(mortarCol, brick, mortar);
    float soot = saturate(sootAmount * (0.65 + 0.45 * grain));
    col = lerp(col, float3(0.016, 0.014, 0.013), soot * 0.88);
    return col;
}

float3 ClockDialColor(float2 dxy)
{
    float r = length(dxy);
    // Aged cream enamel dial with subtle warm vignette toward the rim
    float vig = 1.0 - smoothstep(0.06, 0.136, r) * 0.24;
    float3 col = float3(0.92, 0.85, 0.72) * vig;
    if (r > 0.130) return float3(0.80, 0.61, 0.24);

    // Outer railway minute track & 60 crisp minute ticks
    float ang = atan2(dxy.x, dxy.y);
    if (abs(r - 0.128) < 0.0022 || abs(r - 0.118) < 0.0018)
        col = float3(0.10, 0.08, 0.06);
    float minTick = abs(sin(ang * 30.0));
    if (r > 0.118 && r < 0.128 && minTick < 0.16)
        col = float3(0.10, 0.08, 0.06);

    // 12 bold antique hour markers (extra prominent at 12 / 3 / 6 / 9)
    float hourTick = abs(sin(ang * 6.0));
    bool cardinal = (abs(sin(ang * 2.0)) < 0.12);
    float tickInner = cardinal ? 0.090 : 0.098;
    if (r > tickInner && r < 0.116 && hourTick < (cardinal ? 0.12 : 0.08))
        col = float3(0.07, 0.05, 0.04);

    // Gilded inner filigree ring
    if (abs(r - 0.082) < 0.0026)
        col = float3(0.68, 0.50, 0.20);

    // Breguet-style dark blued-steel/ebony hour & minute hands + crimson second hand
    float2 hDir = float2(sin(gClockHourAngle), cos(gClockHourAngle));
    float2 mDir = float2(sin(gClockMinAngle),  cos(gClockMinAngle));
    float2 sDir = float2(sin(gClockSecAngle),  cos(gClockSecAngle));

    float hDist = length(dxy - hDir * clamp(dot(dxy, hDir), -0.012, 0.074));
    float mDist = length(dxy - mDir * clamp(dot(dxy, mDir), -0.015, 0.106));
    float sDist = length(dxy - sDir * clamp(dot(dxy, sDir), -0.020, 0.114));

    // Classic Breguet pomme circles near hand tips
    float hPomme = abs(length(dxy - hDir * 0.052) - 0.0085);
    float mPomme = abs(length(dxy - mDir * 0.080) - 0.0068);

    if (hDist < 0.0062 || hPomme < 0.0026) col = float3(0.05, 0.04, 0.06);
    if (mDist < 0.0044 || mPomme < 0.0022) col = float3(0.05, 0.04, 0.06);
    if (sDist < 0.0024) col = float3(0.66, 0.11, 0.07);
    if (r < 0.011) col = float3(0.80, 0.61, 0.24);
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

    float t = 0.05;
    float maxT = 12.0;
    int mat = MAT_NONE;
    bool hit = false;
    [loop]
    for (int i = 0; i < 72; ++i)
    {
        float3 p = ro + rd * t;
        float2 res = MapScene(p, mat);
        if (res.x < 0.0018 * (1.0 + t * 0.30))
        {
            hit = true;
            break;
        }
        t += res.x * 0.95;
        if (t > maxT) break;
    }

    o.depth = hit ? saturate(t / 12.0) : 1.0;
    if (!hit)
    {
        o.color = float4(0.010, 0.008, 0.009, 1.0);
        return o;
    }

    float3 p = ro + rd * t;
    float3 n = CalcNormal(p);
    float3 viewDir = -rd;
    float ao = CalcAO(p, n);

    float3 albedo = float3(0.08, 0.06, 0.05);
    float3 emissive = float3(0, 0, 0);
    float rough = 0.85;
    float metal = 0.0;

    // Micro-normal bump perturbation per material
    const float be = 0.0035;
    if (mat == MAT_BRICK || mat == MAT_ARCH_SOOT)
    {
        float hC = BrickHeight(p);
        float hX = BrickHeight(p + float3(be, 0, 0));
        float hY = BrickHeight(p + float3(0, be, 0));
        float hZ = BrickHeight(p + float3(0, 0, be));
        n = PerturbNormal(p, n, float3(be, be, be), 0.014, hC, hX, hY, hZ);
    }
    else if (mat == MAT_HEARTH)
    {
        float hC = ValueNoise3D(p * 18.0);
        float hX = ValueNoise3D(p * 18.0 + float3(0.08, 0, 0));
        float hY = ValueNoise3D(p * 18.0 + float3(0, 0.08, 0));
        float hZ = ValueNoise3D(p * 18.0 + float3(0, 0, 0.08));
        n = PerturbNormal(p, n, float3(be, be, be), 0.004, hC, hX, hY, hZ);
    }
    else if (mat == MAT_MANTEL)
    {
        float3 wp = p * float3(4.0, 22.0, 10.0);
        float hC = ValueNoise3D(wp);
        float hX = ValueNoise3D(wp + float3(0.06, 0, 0));
        float hY = ValueNoise3D(wp + float3(0, 0.06, 0));
        float hZ = ValueNoise3D(wp + float3(0, 0, 0.06));
        n = PerturbNormal(p, n, float3(be, be, be), 0.003, hC, hX, hY, hZ);
    }
    else if (mat == MAT_LOG)
    {
        float3 lp = p * 38.0;
        float hC = ValueNoise3D(lp);
        float hX = ValueNoise3D(lp + float3(0.10, 0, 0));
        float hY = ValueNoise3D(lp + float3(0, 0.10, 0));
        float hZ = ValueNoise3D(lp + float3(0, 0, 0.10));
        n = PerturbNormal(p, n, float3(be, be, be), 0.010, hC, hX, hY, hZ);
    }
    else if (mat == MAT_STOCKING1 || mat == MAT_STOCKING2 || mat == MAT_CUFF)
    {
        float hC = sin(p.y * 165.0) * sin(p.x * 165.0);
        float hX = sin(p.y * 165.0) * sin((p.x + be) * 165.0);
        float hY = sin((p.y + be) * 165.0) * sin(p.x * 165.0);
        n = PerturbNormal(p, n, float3(be, be, be), 0.0035, hC, hX, hY, hC);
    }
    else if (mat == MAT_RIBBON_R)
    {
        float hC = sin(p.y * 190.0) * 0.5 + ValueNoise3D(p * 75.0) * 0.5;
        float hX = sin(p.y * 190.0) * 0.5 + ValueNoise3D((p + float3(be, 0, 0)) * 75.0) * 0.5;
        float hY = sin((p.y + be) * 190.0) * 0.5 + ValueNoise3D((p + float3(0, be, 0)) * 75.0) * 0.5;
        n = PerturbNormal(p, n, float3(be, be, be), 0.0025, hC, hX, hY, hC);
    }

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
        rough = 0.86;
    }
    else if (mat == MAT_HEARTH)
    {
        float stone = Fbm3D(p * 6.0);
        albedo = lerp(float3(0.075, 0.068, 0.064), float3(0.145, 0.130, 0.118), stone);
        float ash = smoothstep(0.65, 0.15, length(p.xz - float2(0, 0.12))) * Fbm3D(p * 14.0);
        albedo = lerp(albedo, float3(0.22, 0.20, 0.18), ash * 0.45);
        rough = lerp(0.32, 0.78, ash);
    }
    else if (mat == MAT_IRON)
    {
        float wear = ValueNoise3D(p * 30.0);
        albedo = lerp(float3(0.032, 0.032, 0.038), float3(0.095, 0.086, 0.078), wear);
        metal = 0.90;
        rough = lerp(0.24, 0.42, wear);
    }
    else if (mat == MAT_LOG)
    {
        float n1 = Fbm3D(p * 12.0);
        float n2 = ValueNoise3D(p * 36.0);
        float rings = 0.5 + 0.5 * sin(length(p.yz - float2(0.25, 0.0)) * 95.0 + n1 * 6.0);

        float centerHeat = smoothstep(0.75, 0.10, abs(p.x)) * smoothstep(0.58, 0.10, p.y);
        float charMask = saturate(centerHeat * (0.65 + 0.55 * n1));
        float ashMask = smoothstep(0.55, 0.85, n2) * smoothstep(0.38, 0.08, p.y) * 0.65;

        float3 rawWood = lerp(float3(0.14, 0.075, 0.036), float3(0.24, 0.135, 0.068), rings);
        albedo = lerp(rawWood, float3(0.016, 0.014, 0.014), charMask);
        albedo = lerp(albedo, float3(0.16, 0.15, 0.14), ashMask);

        float crack = smoothstep(0.60, 0.88, Fbm3D(p * 24.0 + float3(0.0, gTime * 0.02, 0.0)));
        float emberPulse = 0.72 + 0.28 * sin(gTime * 0.85 + p.x * 7.2 + p.z * 5.1);
        float emberBoost = (gFireIntensityF < 0.45) ? 1.25 : lerp(0.95, 1.18, saturate(gFireIntensityF / 1.5));
        float glow = crack * charMask * emberPulse * emberBoost;
        emissive = lerp(float3(1.15, 0.14, 0.015), float3(2.8, 0.90, 0.16), glow) * glow * 2.15;
        rough = 0.92;
    }
    else if (mat == MAT_EMBERBED)
    {
        float eNoise = Fbm3D(p * 11.0);
        float eFine  = ValueNoise3D(p * 28.0);
        float distC  = length(p.xz * float2(0.85, 1.35));
        float mask   = smoothstep(0.82, 0.12, distC);
        float pulse  = 0.55 + 0.45 * sin(gTime * 0.68 + eNoise * 9.0 + p.x * 4.5);
        float emberBoost = (gFireIntensityF < 0.45) ? 1.35 : lerp(1.0, 1.22, saturate(gFireIntensityF / 1.5));
        float glow   = mask * smoothstep(0.24, 0.78, eNoise * 0.65 + eFine * 0.35) * pulse * emberBoost;

        albedo = lerp(float3(0.028, 0.024, 0.024), float3(0.16, 0.14, 0.13), smoothstep(0.55, 0.90, eFine));
        emissive = lerp(float3(1.05, 0.10, 0.01), float3(3.2, 1.05, 0.18), saturate(glow * 1.15)) * glow * 2.8;
        rough = 0.96;
    }
    else if (mat == MAT_MANTEL)
    {
        float wood = Fbm3D(p * float3(2.5, 14.0, 6.0));
        albedo = lerp(float3(0.078, 0.042, 0.022), float3(0.165, 0.090, 0.048), wood);
        rough = lerp(0.26, 0.40, wood);
    }
    else if (mat == MAT_WALL)
    {
        albedo = float3(0.020, 0.017, 0.019);
        rough = 0.94;
    }
    else if (mat == MAT_SPRUCE)
    {
        float g = ValueNoise3D(p * 30.0);
        albedo = lerp(float3(0.020, 0.068, 0.030), float3(0.048, 0.122, 0.050), g);
        rough = 0.78;
    }
    else if (mat == MAT_STOCKING1)
    {
        float knit = sin(p.y * 165.0) * 0.08 + 0.92;
        albedo = float3(0.34, 0.038, 0.042) * knit;
        rough = 0.94;
    }
    else if (mat == MAT_STOCKING2)
    {
        float knit = sin(p.y * 165.0) * 0.08 + 0.92;
        albedo = float3(0.038, 0.175, 0.072) * knit;
        rough = 0.94;
    }
    else if (mat == MAT_CUFF)
    {
        albedo = float3(0.48, 0.44, 0.38);
        rough = 0.95;
    }
    else if (mat == MAT_CANDLE)
    {
        albedo = float3(0.68, 0.60, 0.48);
        // Subsurface scattering near the top of BOTH mantel & hearth candles!
        float sssTop = (p.y > 1.0)
            ? smoothstep(1.56, 1.82, p.y)
            : smoothstep(0.04, 0.22, p.y);
        emissive = float3(0.75, 0.34, 0.09) * sssTop * 0.52;
        rough = 0.44;
    }
    else if (mat == MAT_FLAME_C)
    {
        emissive = float3(3.8, 2.05, 0.68);
    }
    else if (mat == MAT_BRASS)
    {
        // Antique hammered gold patina
        float patina = ValueNoise3D(p * 48.0);
        albedo = lerp(float3(0.68, 0.50, 0.18), float3(0.86, 0.67, 0.28), patina);
        metal = 0.96;
        rough = lerp(0.14, 0.26, patina);
    }
    else if (mat == MAT_CLOCK)
    {
        float2 dxy;
        if (p.y < 1.0)
        {
            float3 cp = p - float3(-1.30, 0.255, 0.45);
            float ca = -0.30, sa = sin(ca), c2 = cos(ca);
            cp.xz = float2(c2 * cp.x - sa * cp.z, sa * cp.x + c2 * cp.z);
            dxy = cp.xy;
        }
        else
        {
            dxy = p.xy - float2(0.0, 1.62);
        }
        albedo = ClockDialColor(dxy);
        emissive = albedo * 0.18;
        rough = 0.10;
    }
    else if (mat == MAT_BAUBLE_R || mat == MAT_BAUBLE_G || mat == MAT_BAUBLE_B)
    {
        if (mat == MAT_BAUBLE_R)      albedo = float3(0.70, 0.055, 0.055);
        else if (mat == MAT_BAUBLE_G) albedo = float3(0.90, 0.66, 0.18);
        else                          albedo = float3(0.10, 0.30, 0.74);
        metal = 0.96;
        rough = 0.06;

        float3 refl = reflect(-viewDir, n);
        float3 toFire = normalize(gLightPos - p);
        float fireAlign = max(dot(refl, toFire), 0.0);
        float flameWave = Fbm3D(refl * 6.5 + float3(0.0, -gTime * 1.9, gTime * 0.4));
        float fireImg = pow(max(1e-4, fireAlign), 4.5) * (0.65 + 0.85 * flameWave) * gLightIntensity;
        float fireCore = pow(max(1e-4, fireAlign), 22.0) * (1.0 + 0.5 * flameWave) * gLightIntensity;
        float fres = pow(max(1e-4, 1.0 - max(dot(n, viewDir), 0.0)), 2.4);
        emissive = lerp(albedo, float3(1.0, 0.86, 0.66), fres * 0.6)
                 * (gLightColor * (fireImg * 1.85 + fireCore * 3.8) + float3(0.12, 0.14, 0.22) * fres);
    }
    else if (mat == MAT_BUNNY_FUR)
    {
        float fNoise = ValueNoise3D(p * 85.0);
        albedo = lerp(float3(0.68, 0.65, 0.62), float3(0.86, 0.83, 0.80), fNoise);
        rough = 0.92;
        float velvet = pow(max(1e-4, 1.0 - max(dot(n, viewDir), 0.0)), 2.5);
        emissive = gLightColor * velvet * gLightIntensity * 0.10;
    }
    else if (mat == MAT_BUNNY_PNK)
    {
        albedo = float3(0.76, 0.42, 0.44);
        rough = 0.70;
    }
    else if (mat == MAT_BUNNY_EYE)
    {
        albedo = float3(0.012, 0.010, 0.012);
        metal = 0.96;
        rough = 0.03;
        float3 refl = reflect(-viewDir, n);
        float3 toFire = normalize(gLightPos - p);
        float fireAlign = max(dot(refl, toFire), 0.0);
        float fireSpark = pow(max(1e-4, fireAlign), 18.0) * gLightIntensity * 4.5
                        + pow(max(1e-4, fireAlign), 4.0) * gLightIntensity * 1.15;
        float fres = pow(max(1e-4, 1.0 - max(dot(n, viewDir), 0.0)), 2.2);
        emissive = gLightColor * fireSpark + float3(0.35, 0.30, 0.25) * fres * 0.45;
    }
    else if (mat == MAT_STAR_GLS)
    {
        albedo = float3(0.84, 0.92, 1.0);
        metal = 0.85;
        rough = 0.04;
        float3 refl = reflect(-viewDir, n);
        float3 toFire = normalize(gLightPos - p);
        float fireAlign = max(dot(refl, toFire), 0.0);
        float sparkle = pow(max(1e-4, fireAlign), 12.0) * gLightIntensity * 4.5
                      + pow(max(1e-4, fireAlign), 3.0) * gLightIntensity * 1.45;
        float fres = pow(max(1e-4, 1.0 - max(dot(n, viewDir), 0.0)), 1.8);
        emissive = gLightColor * sparkle + float3(0.62, 0.80, 1.0) * fres * 0.85
                 + float3(0.38, 0.30, 0.20) * (0.55 + 0.45 * sin(gTime * 1.8 + p.x * 16.0));
    }
    else if (mat == MAT_RIBBON_R)
    {
        // Deep ruby-crimson velvet satin with silky grazing sheen in firelight
        albedo = float3(0.48, 0.022, 0.030);
        metal = 0.18;
        rough = 0.30;
        float sheen = pow(max(1e-4, 1.0 - max(dot(n, viewDir), 0.0)), 2.0);
        emissive = float3(0.52, 0.055, 0.045) * sheen * gLightIntensity * 0.28;
    }
    else if (mat == MAT_RIBBON_G)
    {
        // Shimmering gold satin gift ribbon
        albedo = float3(0.88, 0.66, 0.22);
        metal = 0.88;
        rough = 0.22;
    }
    else if (mat == MAT_GIFT_G)
    {
        float tex = ValueNoise3D(p * 42.0);
        albedo = lerp(float3(0.035, 0.16, 0.068), float3(0.055, 0.22, 0.092), tex);
        rough = 0.68;
    }
    else if (mat == MAT_GIFT_R)
    {
        float tex = ValueNoise3D(p * 42.0);
        albedo = lerp(float3(0.42, 0.036, 0.040), float3(0.56, 0.058, 0.058), tex);
        rough = 0.66;
    }
    else if (mat == MAT_GIFT_B)
    {
        float tex = ValueNoise3D(p * 42.0);
        albedo = lerp(float3(0.045, 0.095, 0.28), float3(0.075, 0.145, 0.38), tex);
        rough = 0.66;
    }

    // 1. Primary dynamic firelight (with soft SDF shadows)
    float3 lVec = gLightPos - p;
    float lDist = length(lVec);
    float3 lDir = lVec / max(lDist, 0.001);
    float atten = gLightIntensity / (0.28 + lDist * lDist * 0.95);
    float shadow = 1.0;
    if (lDist < 2.4 && dot(n, lDir) > 0.001)
    {
        shadow = CalcSoftShadow(p + n * 0.015, lDir, min(lDist, 1.8));
    }
    float3 fireLight = EvalPBR(n, viewDir, lDir, albedo, rough, metal, gLightColor * atten * 3.1) * shadow;

    // 2. Secondary low ember-bed bounce light (deep crimson-orange under-glow on logs, grate & clock scrolls)
    float3 eVec = float3(0.0, 0.10, 0.08) - p;
    float eDist = length(eVec);
    float3 eDir = eVec / max(eDist, 0.001);
    float eAtten = (gLightIntensity * 0.55) / (0.24 + eDist * eDist * 1.25);
    float3 emberLight = EvalPBR(n, viewDir, eDir, albedo, rough, metal, float3(1.0, 0.24, 0.04) * eAtten * 2.2);

    // 3. All 6 flickering candles evaluated with Cook-Torrance PBR ([loop] keeps DXBC compact!)
    float3 candleLight = float3(0, 0, 0);
    if (gDecorEnabled > 0.5)
    {
        static const float3 kCLPos[6] = {
            float3(-1.32, 1.75, 0.28),
            float3(-1.14, 1.65, 0.34),
            float3( 1.14, 1.69, 0.34),
            float3( 1.32, 1.77, 0.28),
            float3(-0.96, 0.25, 0.48),
            float3( 1.12, 0.20, 0.50),
        };
        [loop]
        for (int cIdx = 0; cIdx < 6; ++cIdx)
        {
            float3 cv = kCLPos[cIdx] - p;
            float cd = length(cv);
            if (cd < 1.30)
            {
                float cFlk = 0.90 + 0.10 * sin(gTime * (6.2 + cIdx * 0.8) + cIdx * 2.1);
                float cAtt = (0.19 * cFlk) / (0.04 + cd * cd * 3.4);
                candleLight += EvalPBR(n, viewDir, cv / max(cd, 0.001), albedo, rough, metal, float3(1.45, 0.72, 0.24) * cAtt);
            }
        }
    }

    // Subtle cool winter room ambient modulated by SDF ambient occlusion
    float3 ambient = albedo * float3(0.052, 0.060, 0.088) * ao;

    float3 finalCol = emissive + (fireLight + emberLight + candleLight) * lerp(0.55, 1.0, ao) + ambient;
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
    float dither = (Hash21(input.pos.xy + gTime) - 0.5) * (1.0 / 255.0);
    return float4(saturate(lit + dither), 1.0);
}
