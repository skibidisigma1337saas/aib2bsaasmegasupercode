#include "features.h"
#include "memory.h"
#include "imgui.h"
#include <cmath>
#include <cstdio>
#include <vector>

enum CalibState { CAL_IDLE = 0, CAL_SCANNING = 1, CAL_WAITING_MOVE = 2, CAL_LOCKED = 3 };

struct PlayerInfo {
    uintptr_t pawn = 0;
    int health = 0;
    Vec3 origin = {};
    Vec3 bones[28] = {};
    bool hasBones = false;
    float distM = 0.0f;
};

static CalibState g_CalState = CAL_IDLE;
static std::vector<MemRegion> g_CalRegions;
static size_t g_CalRegIdx = 0;
static uintptr_t g_CalCursor = 0;
static std::vector<uintptr_t> g_CalCands;
static size_t g_CalCandIdx = 0;
static uintptr_t g_ViewAnglesAddr = 0;
static float g_CalRefPitch = 0.0f, g_CalRefYaw = 0.0f;
static char g_CalStatus[128] = "Idle (Mouse Aim works without calibration)";

static std::vector<int> g_ActiveSlots;
static int g_RollingCursor = 1;
static std::vector<PlayerInfo> g_Players;

static bool ExtractCameraFromVM(const ViewMatrix& vm, float& pitch, float& yaw) {
    float fx = vm.m[12], fy = vm.m[13], fz = vm.m[14];
    if (!IsFiniteF(fx) || !IsFiniteF(fy) || !IsFiniteF(fz)) return false;
    if (fx * fx + fy * fy + fz * fz < 1e-6f) return false;
    float horiz = std::sqrt(fx * fx + fy * fy);
    yaw = std::atan2(fy, fx) * 57.2957795f;
    pitch = std::atan2(-fz, horiz) * 57.2957795f;
    return IsFiniteF(pitch) && IsFiniteF(yaw);
}

void StartCalibration() {
    if (!g_ClientBase) return;
    ViewMatrix vm{};
    if (!SafeRead(g_ClientBase + Offsets::dwViewMatrix, vm)) {
        std::snprintf(g_CalStatus, sizeof(g_CalStatus), "Failed: cannot read ViewMatrix");
        return;
    }
    float cp = 0.0f, cy = 0.0f;
    if (!ExtractCameraFromVM(vm, cp, cy) || (AbsF(cp) < 0.05f && AbsF(cy) < 0.05f)) {
        std::snprintf(g_CalStatus, sizeof(g_CalStatus), "Look away from (0,0) in-game first!");
        return;
    }

    g_CalRegions.clear();
    g_CalCands.clear();
    g_CalCandIdx = 0;
    g_ViewAnglesAddr = 0;

    float gVec[2]{};
    uintptr_t guess = g_ClientBase + Offsets::dwViewAngles_Guess;
    if (SafeReadRaw(guess, gVec, 8) && AbsF(gVec[0] - cp) < 0.5f && AbsF(AngleDiff(gVec[1], cy)) < 0.5f) {
        g_CalCands.push_back(guess);
    }

    CollectWritableDataRegions(g_ClientBase, g_CalRegions);
    CollectWritableDataRegions(g_EngineBase, g_CalRegions);
    if (g_CalRegions.empty()) {
        std::snprintf(g_CalStatus, sizeof(g_CalStatus), "No writable .data regions found");
        g_CalState = CAL_IDLE;
        return;
    }

    g_CalRegIdx = 0;
    g_CalCursor = g_CalRegions[0].start;
    g_CalRefPitch = cp;
    g_CalRefYaw = cy;
    g_CalState = CAL_SCANNING;
    std::snprintf(g_CalStatus, sizeof(g_CalStatus), "Scanning .data (non-blocking)...");
}

void NextCalibCandidate() {
    if (g_CalCands.size() <= 1) return;
    g_CalCandIdx = (g_CalCandIdx + 1) % g_CalCands.size();
    g_ViewAnglesAddr = g_CalCands[g_CalCandIdx];
    std::snprintf(g_CalStatus, sizeof(g_CalStatus), "Locked! Cand %zu/%zu @ 0x%llX",
        g_CalCandIdx + 1, g_CalCands.size(), (unsigned long long)g_ViewAnglesAddr);
}

size_t GetCalibCandidateCount() { return g_CalCands.size(); }
const char* GetCalibStatus() { return g_CalStatus; }

static void StepCalibration(float camPitch, float camYaw, bool camValid) {
    if (!camValid) return;

    if (g_CalState == CAL_SCANNING) {
        constexpr size_t BYTES_PER_FRAME = 262144;
        size_t scanned = 0;
        uint8_t pageBuf[4096]{};

        while (scanned < BYTES_PER_FRAME && g_CalRegIdx < g_CalRegions.size()) {
            MemRegion& r = g_CalRegions[g_CalRegIdx];
            if (g_CalCursor + 12 > r.end) {
                ++g_CalRegIdx;
                if (g_CalRegIdx < g_CalRegions.size()) g_CalCursor = g_CalRegions[g_CalRegIdx].start;
                continue;
            }
            size_t avail = (size_t)(r.end - g_CalCursor);
            size_t chunk = avail > 4096 ? 4096 : avail;
            if (chunk >= 12 && ProbeChunk4K(g_CalCursor, pageBuf, chunk)) {
                for (size_t off = 0; off + 12 <= chunk; off += 4) {
                    float f0, f1, f2;
                    std::memcpy(&f0, pageBuf + off, 4);
                    std::memcpy(&f1, pageBuf + off + 4, 4);
                    std::memcpy(&f2, pageBuf + off + 8, 4);
                    if (IsFiniteF(f0) && IsFiniteF(f1) && IsFiniteF(f2) &&
                        AbsF(f0 - camPitch) < 0.4f &&
                        AbsF(AngleDiff(f1, camYaw)) < 0.4f &&
                        AbsF(f2) < 1.0f) {
                        if (g_CalCands.size() < 4096) g_CalCands.push_back(g_CalCursor + off);
                    }
                }
            }
            g_CalCursor += chunk;
            scanned += chunk;
        }

        if (g_CalRegIdx >= g_CalRegions.size()) {
            if (g_CalCands.empty()) {
                g_CalState = CAL_IDLE;
                std::snprintf(g_CalStatus, sizeof(g_CalStatus), "0 candidates found. Try again in-game.");
            }
            else {
                g_CalRefPitch = camPitch;
                g_CalRefYaw = camYaw;
                g_CalState = CAL_WAITING_MOVE;
                std::snprintf(g_CalStatus, sizeof(g_CalStatus), "Close menu (INS) & look around! (%zu cands)", g_CalCands.size());
            }
        }
        else {
            std::snprintf(g_CalStatus, sizeof(g_CalStatus), "Scanning... region %zu/%zu (%zu hits)",
                g_CalRegIdx + 1, g_CalRegions.size(), g_CalCands.size());
        }
    }
    else if (g_CalState == CAL_WAITING_MOVE) {
        if (AbsF(camPitch - g_CalRefPitch) > 2.0f || AbsF(AngleDiff(camYaw, g_CalRefYaw)) > 2.0f) {
            std::vector<uintptr_t> kept;
            for (uintptr_t addr : g_CalCands) {
                float v[3]{};
                if (SafeReadRaw(addr, v, 12) &&
                    AbsF(v[0] - camPitch) < 0.4f &&
                    AbsF(AngleDiff(v[1], camYaw)) < 0.4f) {
                    kept.push_back(addr);
                }
            }
            g_CalCands.swap(kept);
            g_CalRefPitch = camPitch;
            g_CalRefYaw = camYaw;

            if (g_CalCands.empty()) {
                g_CalState = CAL_IDLE;
                std::snprintf(g_CalStatus, sizeof(g_CalStatus), "Filtered to 0. Retry Auto-Calibrate.");
            }
            else {
                g_CalCandIdx = 0;
                g_ViewAnglesAddr = g_CalCands[0];
                g_CalState = CAL_LOCKED;
                g_Cfg.aimMode = 1;
                std::snprintf(g_CalStatus, sizeof(g_CalStatus), "Locked! Cand 1/%zu @ 0x%llX",
                    g_CalCands.size(), (unsigned long long)g_ViewAnglesAddr);
            }
        }
    }
}

static uintptr_t ResolveEntityFromList(uintptr_t entList, int idx) {
    if (!entList || idx <= 0 || idx >= 1536) return 0;
    uintptr_t chunk = 0;
    if (!SafeRead(entList + 0x10 + (uintptr_t)(idx >> 9) * 8, chunk) || !chunk) return 0;
    uintptr_t slot = chunk + (uintptr_t)(idx & 0x1FF) * Offsets::entityIdentityStride;
    uintptr_t ent = 0;
    if (!SafeRead(slot, ent) || !ent) return 0;
    return ent;
}

static bool ReadPawnInfo(uintptr_t pawn, uintptr_t localPawn, const Vec3& localPos, PlayerInfo& out) {
    if (!pawn || pawn == localPawn) return false;
    int hp = 0;
    if (!SafeRead(pawn + Offsets::m_iHealth, hp) || hp <= 0 || hp > 1000) return false;

    uintptr_t scene = 0;
    if (!SafeRead(pawn + Offsets::m_pGameSceneNode, scene) || !scene) return false;

    Vec3 org{};
    if (!SafeRead(scene + Offsets::scene_m_vecAbsOrigin, org)) return false;
    if (!IsFiniteF(org.x) || !IsFiniteF(org.y) || !IsFiniteF(org.z)) return false;
    if (AbsF(org.x) < 0.01f && AbsF(org.y) < 0.01f && AbsF(org.z) < 0.01f) return false;

    float dx = org.x - localPos.x, dy = org.y - localPos.y, dz = org.z - localPos.z;
    float distM = std::sqrt(dx * dx + dy * dy + dz * dz) * 0.01905f;
    if (distM > g_Cfg.espMaxDist) return false;

    out.pawn = pawn;
    out.health = hp;
    out.origin = org;
    out.distM = distM;
    out.hasBones = false;

    uintptr_t bonePtr = 0;
    if (SafeRead(scene + Offsets::scene_BoneArray, bonePtr) && bonePtr) {
        BoneData bd[28]{};
        int count = 0;
        if (SafeReadRaw(bonePtr, bd, sizeof(BoneData) * 28)) count = 28;
        else if (SafeReadRaw(bonePtr, bd, sizeof(BoneData) * 23)) count = 23;
        if (count >= 16) {
            for (int b = 0; b < count; ++b) out.bones[b] = bd[b].pos;
            for (int b = count; b < 28; ++b) out.bones[b] = org;
            out.hasBones = IsFiniteF(out.bones[6].x) && IsFiniteF(out.bones[6].y) && IsFiniteF(out.bones[6].z);
        }
    }
    return true;
}

static void CollectPlayers(uintptr_t& outLocalPawn, Vec3& outLocalEye) {
    g_Players.clear();
    outLocalPawn = 0;
    outLocalEye = {};
    if (!g_ClientBase) return;

    uintptr_t entList = 0;
    SafeRead(g_ClientBase + Offsets::dwEntityList, entList);
    SafeRead(g_ClientBase + Offsets::dwLocalPlayerPawn, outLocalPawn);
    if (!entList) return;

    Vec3 localOrigin{};
    if (outLocalPawn) {
        uintptr_t lScene = 0;
        if (SafeRead(outLocalPawn + Offsets::m_pGameSceneNode, lScene) && lScene) {
            SafeRead(lScene + Offsets::scene_m_vecAbsOrigin, localOrigin);
            outLocalEye = { localOrigin.x, localOrigin.y, localOrigin.z + 64.0f };
            uintptr_t lBone = 0;
            if (SafeRead(lScene + Offsets::scene_BoneArray, lBone) && lBone) {
                BoneData headBd{};
                if (SafeReadRaw(lBone + 6 * sizeof(BoneData), &headBd, sizeof(headBd)) &&
                    IsFiniteF(headBd.pos.z) && AbsF(headBd.pos.z - localOrigin.z) < 90.0f) {
                    outLocalEye = { headBd.pos.x, headBd.pos.y, headBd.pos.z + 3.0f };
                }
            }
        }
    }

    for (int step = 0; step < 32; ++step) {
        int idx = g_RollingCursor++;
        if (g_RollingCursor >= 1536) g_RollingCursor = 1;
        uintptr_t ent = ResolveEntityFromList(entList, idx);
        if (ent && ent != outLocalPawn) {
            int hp = 0;
            uintptr_t scene = 0;
            if (SafeRead(ent + Offsets::m_iHealth, hp) && hp > 0 && hp <= 1000 &&
                SafeRead(ent + Offsets::m_pGameSceneNode, scene) && scene) {
                bool exists = false;
                for (int s : g_ActiveSlots) if (s == idx) { exists = true; break; }
                if (!exists && g_ActiveSlots.size() < 64) g_ActiveSlots.push_back(idx);
            }
        }
    }

    std::vector<int> nextSlots;
    nextSlots.reserve(g_ActiveSlots.size());
    for (int idx : g_ActiveSlots) {
        uintptr_t pawn = ResolveEntityFromList(entList, idx);
        PlayerInfo info{};
        if (ReadPawnInfo(pawn, outLocalPawn, localOrigin, info)) {
            g_Players.push_back(info);
            nextSlots.push_back(idx);
        }
        else if (pawn && pawn != outLocalPawn) {
            int hp = 0;
            if (SafeRead(pawn + Offsets::m_iHealth, hp) && hp >= 0 && hp <= 1000)
                nextSlots.push_back(idx);
        }
    }
    g_ActiveSlots.swap(nextSlots);
}

static bool WorldToScreen(const Vec3& pos, const ViewMatrix& vm, float sw, float sh, Vec2& out) {
    float cw = vm.m[12] * pos.x + vm.m[13] * pos.y + vm.m[14] * pos.z + vm.m[15];
    if (cw < 0.001f) return false;
    float cx = vm.m[0] * pos.x + vm.m[1] * pos.y + vm.m[2] * pos.z + vm.m[3];
    float cy = vm.m[4] * pos.x + vm.m[5] * pos.y + vm.m[6] * pos.z + vm.m[7];
    float invW = 1.0f / cw;
    float x = sw * 0.5f + 0.5f * cx * invW * sw;
    float y = sh * 0.5f - 0.5f * cy * invW * sh;
    if (!IsFiniteF(x) || !IsFiniteF(y)) return false;
    out = { x, y };
    return true;
}

static void SendMouseMove(int dx, int dy) {
    if (dx == 0 && dy == 0) return;
    INPUT inp{};
    inp.type = INPUT_MOUSE;
    inp.mi.dx = dx;
    inp.mi.dy = dy;
    inp.mi.dwFlags = MOUSEEVENTF_MOVE;
    SendInput(1, &inp, sizeof(INPUT));
}

static void SendMouseClick() {
    INPUT inp[2]{};
    inp[0].type = INPUT_MOUSE;
    inp[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    inp[1].type = INPUT_MOUSE;
    inp[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(2, inp, sizeof(INPUT));
}

void RenderESPAndAim(float sw, float sh) {
    if (!g_ClientBase) return;
    ViewMatrix vm{};
    if (!SafeRead(g_ClientBase + Offsets::dwViewMatrix, vm)) return;

    float camPitch = 0.0f, camYaw = 0.0f;
    bool camValid = ExtractCameraFromVM(vm, camPitch, camYaw);
    StepCalibration(camPitch, camYaw, camValid);

    uintptr_t localPawn = 0;
    Vec3 localEye{};
    CollectPlayers(localPawn, localEye);

    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    if (g_Cfg.watermark) {
        char wm[96];
        std::snprintf(wm, sizeof(wm), "GOYWARE | %.0f FPS | Players: %zu", ImGui::GetIO().Framerate, g_Players.size());
        dl->AddRectFilled(ImVec2(12, 12), ImVec2(245, 36), IM_COL32(14, 17, 24, 210), 4.0f);
        dl->AddRect(ImVec2(12, 12), ImVec2(245, 36), IM_COL32(45, 130, 255, 220), 4.0f);
        dl->AddText(ImVec2(20, 17), IM_COL32(235, 240, 255, 255), wm);
    }

    if (g_Cfg.crosshair) {
        ImVec2 c(sw * 0.5f, sh * 0.5f);
        dl->AddLine(ImVec2(c.x - 6, c.y), ImVec2(c.x + 6, c.y), IM_COL32(80, 180, 255, 230), 1.5f);
        dl->AddLine(ImVec2(c.x, c.y - 6), ImVec2(c.x, c.y + 6), IM_COL32(80, 180, 255, 230), 1.5f);
    }

    float fovRadiusPx = std::tan(g_Cfg.aimFov * 0.0174533f) * (sh * 0.5f);
    if (g_Cfg.aimEnabled && g_Cfg.drawFov && !g_MenuOpen) {
        dl->AddCircle(ImVec2(sw * 0.5f, sh * 0.5f), fovRadiusPx, IM_COL32(70, 145, 255, 140), 64, 1.2f);
    }

    static const int boneLinks[][2] = {
        { 6,5 },{ 5,4 },{ 4,2 },{ 2,0 },
        { 5,8 },{ 8,9 },{ 9,10 },
        { 5,13 },{ 13,14 },{ 14,15 },
        { 0,22 },{ 22,23 },{ 23,24 },
        { 0,25 },{ 25,26 },{ 26,27 }
    };

    float bestDistPx = fovRadiusPx;
    Vec3 bestTargetPos{};
    Vec2 bestTargetScreen{};
    bool hasBestTarget = false;
    bool trigHit = false;

    for (const PlayerInfo& p : g_Players) {
        Vec3 feet = p.origin;
        Vec3 head = p.hasBones ? Vec3{ p.bones[6].x, p.bones[6].y, p.bones[6].z + 8.0f }
        : Vec3{ p.origin.x, p.origin.y, p.origin.z + 72.0f };

        Vec2 sFeet{}, sHead{};
        if (WorldToScreen(feet, vm, sw, sh, sFeet) && WorldToScreen(head, vm, sw, sh, sHead) && sFeet.y > sHead.y) {
            float h = sFeet.y - sHead.y;
            float w = h * 0.48f;
            float x1 = sHead.x - w * 0.5f, y1 = sHead.y;
            float x2 = sHead.x + w * 0.5f, y2 = sFeet.y;

            if (sw * 0.5f >= x1 && sw * 0.5f <= x2 && sh * 0.5f >= y1 && sh * 0.5f <= y2) trigHit = true;

            if (g_Cfg.espEnabled) {
                if (g_Cfg.espBox) {
                    if (g_Cfg.espBoxStyle == 0) {
                        dl->AddRect(ImVec2(x1 - 1, y1 - 1), ImVec2(x2 + 1, y2 + 1), IM_COL32(0, 0, 0, 180));
                        dl->AddRect(ImVec2(x1, y1), ImVec2(x2, y2), IM_COL32(65, 150, 255, 255), 0.0f, 0, 1.3f);
                    }
                    else {
                        float cw = w * 0.28f, ch = h * 0.22f;
                        ImU32 col = IM_COL32(65, 150, 255, 255);
                        dl->AddLine(ImVec2(x1, y1), ImVec2(x1 + cw, y1), col, 1.5f);
                        dl->AddLine(ImVec2(x1, y1), ImVec2(x1, y1 + ch), col, 1.5f);
                        dl->AddLine(ImVec2(x2, y1), ImVec2(x2 - cw, y1), col, 1.5f);
                        dl->AddLine(ImVec2(x2, y1), ImVec2(x2, y1 + ch), col, 1.5f);
                        dl->AddLine(ImVec2(x1, y2), ImVec2(x1 + cw, y2), col, 1.5f);
                        dl->AddLine(ImVec2(x1, y2), ImVec2(x1, y2 - ch), col, 1.5f);
                        dl->AddLine(ImVec2(x2, y2), ImVec2(x2 - cw, y2), col, 1.5f);
                        dl->AddLine(ImVec2(x2, y2), ImVec2(x2, y2 - ch), col, 1.5f);
                    }
                }
                if (g_Cfg.espHealth) {
                    float frac = ClampF((float)p.health / 100.0f, 0.0f, 1.0f);
                    dl->AddRectFilled(ImVec2(x1 - 6, y1), ImVec2(x1 - 3, y2), IM_COL32(15, 15, 20, 200));
                    ImU32 hpCol = IM_COL32((int)(255 * (1.0f - frac)), (int)(255 * frac), 50, 255);
                    dl->AddRectFilled(ImVec2(x1 - 6, y2 - h * frac), ImVec2(x1 - 3, y2), hpCol);
                }
                if (g_Cfg.espDistance) {
                    char dbuf[24];
                    std::snprintf(dbuf, sizeof(dbuf), "%.0fm", p.distM);
                    dl->AddText(ImVec2(x1, y2 + 2), IM_COL32(220, 230, 245, 230), dbuf);
                }
                if (g_Cfg.espSnaplines) {
                    dl->AddLine(ImVec2(sw * 0.5f, sh), ImVec2(sFeet.x, y2), IM_COL32(65, 150, 255, 130), 1.0f);
                }
            }
        }

        if (g_Cfg.espEnabled && g_Cfg.espSkeleton && p.hasBones) {
            for (const auto& link : boneLinks) {
                Vec2 a{}, b{};
                if (WorldToScreen(p.bones[link[0]], vm, sw, sh, a) &&
                    WorldToScreen(p.bones[link[1]], vm, sw, sh, b)) {
                    dl->AddLine(ImVec2(a.x, a.y), ImVec2(b.x, b.y), IM_COL32(235, 242, 255, 200), 1.2f);
                }
            }
        }

        if (g_Cfg.aimEnabled) {
            int bIdx = (g_Cfg.aimBone == 0) ? 6 : (g_Cfg.aimBone == 1 ? 5 : 4);
            Vec3 aimPos = p.hasBones ? p.bones[bIdx] : Vec3{ p.origin.x, p.origin.y, p.origin.z + 60.0f };
            Vec2 sAim{};
            if (WorldToScreen(aimPos, vm, sw, sh, sAim)) {
                float dx = sAim.x - sw * 0.5f, dy = sAim.y - sh * 0.5f;
                float d = std::sqrt(dx * dx + dy * dy);
                if (d < bestDistPx) {
                    bestDistPx = d;
                    bestTargetPos = aimPos;
                    bestTargetScreen = sAim;
                    hasBestTarget = true;
                }
            }
        }
    }

    if (g_MenuOpen) return;

    static ULONGLONG s_LastTrig = 0;
    if (g_Cfg.trigEnabled && trigHit) {
        bool keyOk = !g_Cfg.trigNeedKey || (g_Cfg.trigKey != 0 && (GetAsyncKeyState(g_Cfg.trigKey) & 0x8000));
        ULONGLONG now = GetTickCount64();
        if (keyOk && now - s_LastTrig >= (ULONGLONG)g_Cfg.trigDelayMs) {
            SendMouseClick();
            s_LastTrig = now;
        }
    }

    if (g_Cfg.aimEnabled && hasBestTarget && g_Cfg.aimKey != 0 && (GetAsyncKeyState(g_Cfg.aimKey) & 0x8000)) {
        if (g_Cfg.aimMode == 1 && g_ViewAnglesAddr && camValid) {
            Vec3 delta{ bestTargetPos.x - localEye.x, bestTargetPos.y - localEye.y, bestTargetPos.z - localEye.z };
            float hyp = std::sqrt(delta.x * delta.x + delta.y * delta.y);
            if (hyp > 0.001f) {
                float tPitch = ClampF(std::atan2(-delta.z, hyp) * 57.2957795f, -89.0f, 89.0f);
                float tYaw = std::atan2(delta.y, delta.x) * 57.2957795f;
                float cur[2]{};
                if (SafeReadRaw(g_ViewAnglesAddr, cur, 8)) {
                    float smooth = ClampF(g_Cfg.aimSmooth, 1.0f, 25.0f);
                    float np = ClampF(cur[0] + (tPitch - cur[0]) / smooth, -89.0f, 89.0f);
                    float ny = NormalizeYaw(cur[1] + AngleDiff(tYaw, cur[1]) / smooth);
                    SafeWriteVec2(g_ViewAnglesAddr, np, ny);
                }
            }
        }
        else {
            float dx = (bestTargetScreen.x - sw * 0.5f) / ClampF(g_Cfg.aimSmooth, 1.0f, 25.0f);
            float dy = (bestTargetScreen.y - sh * 0.5f) / ClampF(g_Cfg.aimSmooth, 1.0f, 25.0f);
            float scale = g_Cfg.mouseSensScale * 0.1f;
            int mx = (int)ClampF(dx * scale, -50.0f, 50.0f);
            int my = (int)ClampF(dy * scale, -50.0f, 50.0f);
            if (mx == 0 && AbsF(dx) > 0.5f) mx = dx > 0 ? 1 : -1;
            if (my == 0 && AbsF(dy) > 0.5f) my = dy > 0 ? 1 : -1;
            SendMouseMove(mx, my);
        }
    }
}