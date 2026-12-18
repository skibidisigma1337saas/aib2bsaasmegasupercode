#include "features/esp.h"
#include "features/entities.h"
#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

static ImU32 ToImU32(const float c[4]) {
    return IM_COL32(
        static_cast<int>(ClampFloat(c[0], 0.0f, 1.0f) * 255.0f),
        static_cast<int>(ClampFloat(c[1], 0.0f, 1.0f) * 255.0f),
        static_cast<int>(ClampFloat(c[2], 0.0f, 1.0f) * 255.0f),
        static_cast<int>(ClampFloat(c[3], 0.0f, 1.0f) * 255.0f)
    );
}

static void DrawSkeletonMST(ImDrawList* dl, const Vec3 bones[64], const Vec3& origin,
    const ViewMatrix& vm, float w, float h, ImU32 col, float thick) {
    int idx[22]{};
    int count = 0;
    for (int i = 1; i <= 22; ++i) {
        if (bones[i].IsFinite() && bones[i].DistTo(origin) < 120.0f) idx[count++] = i;
    }
    if (count < 4) return;

    bool inTree[22]{};
    inTree[0] = true;
    for (int step = 1; step < count; ++step) {
        int bestU = -1, bestV = -1;
        float bestD = 1e9f;
        for (int u = 0; u < count; ++u) {
            if (!inTree[u]) continue;
            for (int v = 0; v < count; ++v) {
                if (inTree[v]) continue;
                float d = bones[idx[u]].DistTo(bones[idx[v]]);
                if (d < bestD) { bestD = d; bestU = u; bestV = v; }
            }
        }
        if (bestV == -1) break;
        inTree[bestV] = true;
        if (bestD < 50.0f) {
            Vec2 s1{}, s2{};
            if (WorldToScreen(bones[idx[bestU]], vm, w, h, s1) &&
                WorldToScreen(bones[idx[bestV]], vm, w, h, s2)) {
                dl->AddLine(ImVec2(s1.x, s1.y), ImVec2(s2.x, s2.y), col, thick);
            }
        }
    }
}

void RenderESP(ImDrawList* dl, const ViewMatrix& vm, float w, float h, const Vec3& localOrigin) {
    if (g_Cfg.aimEnabled && g_Cfg.drawFovCircle && g_Cfg.aimFov < 85.0f) {
        float sx = 1.0f, sy = 1.0f;
        ExtractProjectionScalesFromVM(vm, w, h, sx, sy);
        float radius = tanf(ClampFloat(g_Cfg.aimFov, 0.5f, 84.0f) * DEG2RAD) * sy * (h * 0.5f);
        dl->AddCircle(ImVec2(w * 0.5f, h * 0.5f), radius, ToImU32(g_Cfg.colFovCircle), 64, 1.2f);
    }

    if (!g_Cfg.espEnabled) return;

    ImU32 colBox = ToImU32(g_Cfg.colBox);
    ImU32 colSkel = ToImU32(g_Cfg.colSkeleton);
    ImU32 colHead = ToImU32(g_Cfg.colHeadDot);
    ImU32 colSnap = ToImU32(g_Cfg.colSnapline);

    for (const auto& p : g_CachedPlayers) {
        if (p.health < 1 || p.health > 100) continue;

        float distM = p.origin.DistTo(localOrigin) * 0.01905f;
        if (distM > g_Cfg.maxDistanceM) continue;

        float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
        int   ptsOnScreen = 0;

        if (p.bonesValid) {
            for (int i = 1; i <= 22; ++i) {
                if (!p.bones[i].IsFinite() || p.bones[i].DistTo(p.origin) > 120.0f) continue;
                Vec2 s{};
                if (WorldToScreen(p.bones[i], vm, w, h, s)) {
                    minX = std::min(minX, s.x);
                    minY = std::min(minY, s.y);
                    maxX = std::max(maxX, s.x);
                    maxY = std::max(maxY, s.y);
                    ++ptsOnScreen;
                }
            }
        }

        Vec2 feetS{}, headTopS{};
        bool hasFeet = WorldToScreen(p.origin, vm, w, h, feetS);
        bool hasTop = WorldToScreen(p.origin + Vec3{ 0.0f, 0.0f, 72.0f }, vm, w, h, headTopS);

        if (ptsOnScreen < 4) {
            if (!hasFeet || !hasTop) continue;
            float boxH = fabsf(feetS.y - headTopS.y);
            float boxW = boxH * 0.48f;
            minX = feetS.x - boxW * 0.5f;
            maxX = feetS.x + boxW * 0.5f;
            minY = headTopS.y;
            maxY = feetS.y;
        }
        else {
            if (hasFeet) maxY = std::max(maxY, feetS.y);
            float boxH = std::max(10.0f, maxY - minY);
            float padX = boxH * 0.14f;
            float padY = boxH * 0.10f;
            minX -= padX;
            maxX += padX;
            minY -= padY;
            maxY += padY * 0.4f;
        }

        if (maxX < 0.0f || minX > w || maxY < 0.0f || minY > h) continue;

        float boxW = std::max(6.0f, maxX - minX);
        float boxH = std::max(12.0f, maxY - minY);

        if (g_Cfg.espBox) {
            float cLen = std::min(boxW, boxH) * 0.28f;
            dl->AddLine(ImVec2(minX, minY), ImVec2(minX + cLen, minY), colBox, 1.5f);
            dl->AddLine(ImVec2(minX, minY), ImVec2(minX, minY + cLen), colBox, 1.5f);
            dl->AddLine(ImVec2(maxX, minY), ImVec2(maxX - cLen, minY), colBox, 1.5f);
            dl->AddLine(ImVec2(maxX, minY), ImVec2(maxX, minY + cLen), colBox, 1.5f);
            dl->AddLine(ImVec2(minX, maxY), ImVec2(minX + cLen, maxY), colBox, 1.5f);
            dl->AddLine(ImVec2(minX, maxY), ImVec2(minX, maxY - cLen), colBox, 1.5f);
            dl->AddLine(ImVec2(maxX, maxY), ImVec2(maxX - cLen, maxY), colBox, 1.5f);
            dl->AddLine(ImVec2(maxX, maxY), ImVec2(maxX, maxY - cLen), colBox, 1.5f);
        }

        if (g_Cfg.espHealthBar) {
            float hpRatio = ClampFloat(static_cast<float>(p.health) / 100.0f, 0.0f, 1.0f);
            float barX = minX - 5.0f;
            dl->AddRectFilled(ImVec2(barX - 1.0f, minY - 1.0f), ImVec2(barX + 3.0f, maxY + 1.0f), IM_COL32(0, 0, 0, 170));
            ImU32 hpCol = IM_COL32(
                static_cast<int>((1.0f - hpRatio) * 255.0f),
                static_cast<int>(hpRatio * 255.0f),
                40, 235
            );
            float fillTop = maxY - boxH * hpRatio;
            dl->AddRectFilled(ImVec2(barX, fillTop), ImVec2(barX + 2.0f, maxY), hpCol);
        }

        if (g_Cfg.espDistance) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.1fm | %d HP", distM, p.health);
            ImVec2 ts = ImGui::CalcTextSize(buf);
            float tx = minX + (boxW - ts.x) * 0.5f;
            float ty = minY - ts.y - 3.0f;
            dl->AddText(ImVec2(tx + 1.0f, ty + 1.0f), IM_COL32(0, 0, 0, 200), buf);
            dl->AddText(ImVec2(tx, ty), IM_COL32(245, 245, 245, 255), buf);
        }

        if (g_Cfg.espSnaplines) {
            dl->AddLine(ImVec2(w * 0.5f, h), ImVec2((minX + maxX) * 0.5f, maxY), colSnap, 1.2f);
        }

        if (p.bonesValid) {
            if (g_Cfg.espSkeleton) {
                if (IsStandardBoneHierarchy(p.bones, p.origin)) {
                    for (const auto& link : kSkeletonLinks) {
                        Vec2 s1{}, s2{};
                        if (WorldToScreen(p.bones[link.a], vm, w, h, s1) &&
                            WorldToScreen(p.bones[link.b], vm, w, h, s2)) {
                            dl->AddLine(ImVec2(s1.x, s1.y), ImVec2(s2.x, s2.y), colSkel, g_Cfg.skelThickness);
                        }
                    }
                }
                else {
                    DrawSkeletonMST(dl, p.bones, p.origin, vm, w, h, colSkel, g_Cfg.skelThickness);
                }
            }

            if (g_Cfg.espHeadDot && p.bones[7].IsFinite()) {
                Vec2 headS{};
                if (WorldToScreen(p.bones[7], vm, w, h, headS)) {
                    float rad = ClampFloat(boxH * 0.045f, 2.5f, 7.0f);
                    dl->AddCircleFilled(ImVec2(headS.x, headS.y), rad, colHead);
                }
            }

            if (g_Cfg.debugBoneIds) {
                for (int i = 0; i < 64; ++i) {
                    if (!p.bones[i].IsFinite() || p.bones[i].DistTo(p.origin) > 120.0f) continue;
                    Vec2 bs{};
                    if (WorldToScreen(p.bones[i], vm, w, h, bs)) {
                        char idBuf[8];
                        std::snprintf(idBuf, sizeof(idBuf), "%d", i);
                        dl->AddText(ImVec2(bs.x, bs.y), IM_COL32(255, 230, 50, 255), idBuf);
                    }
                }
            }
        }
    }
}