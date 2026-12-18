#include "features/aimbot.h"
#include "features/entities.h"
#include "core/types.h"
#include "core/memory.h"
#include "core/logger.h"

#include <algorithm>
#include <cmath>

CalibState             g_CalibState = CALIB_IDLE;
uintptr_t              g_ViewAnglesAddr = 0;
std::vector<uintptr_t> g_CalibCands;
size_t                 g_CalibIndex = 0;

namespace {
    int   s_CalibPhase = 0;
    int   s_CalibWaitFrames = 0;
    Vec2  s_CalibOrigAngle{};
    float s_CalibPreVmPitch = 0.0f;
    float s_CalibBaseVmPitch = 0.0f;
    float s_CalibBaseVmYaw = 0.0f;

    enum TrigState : int {
        TRIG_IDLE = 0,
        TRIG_DELAY = 1,
        TRIG_HOLD = 2,
        TRIG_COOLDOWN = 3
    };
    TrigState s_TrigState = TRIG_IDLE;
    ULONGLONG s_TrigTimer = 0;
    bool      s_TrigMouseHeld = false;

    void SendLeftMouseFlag(DWORD flag) {
        INPUT inp{};
        inp.type = INPUT_MOUSE;
        inp.mi.dwFlags = flag;
        SendInput(1, &inp, sizeof(INPUT));
    }

    void CollectAngleMatchesInBuffer(const uint8_t* data, size_t bytes, uintptr_t baseAddr,
        float vmPitch, float vmYaw, float tol,
        std::vector<uintptr_t>& outCands, size_t maxCands) {
        for (size_t off = 0; off + 12 <= bytes; off += 4) {
            float p = *reinterpret_cast<const float*>(data + off);
            float y = *reinterpret_cast<const float*>(data + off + 4);
            float r = *reinterpret_cast<const float*>(data + off + 8);
            if (!IsFiniteF(p) || !IsFiniteF(y) || fabsf(r) > 0.05f) continue;
            if (fabsf(p) > 89.1f || fabsf(y) > 180.0f) continue;

            float dp = fabsf(p - vmPitch);
            float dy = fabsf(NormalizeAngleDeg(y - vmYaw));
            if (dp < tol && dy < tol) {
                uintptr_t addr = baseAddr + off;
                if (std::find(outCands.begin(), outCands.end(), addr) == outCands.end()) {
                    outCands.push_back(addr);
                    if (outCands.size() >= maxCands) return;
                }
            }
        }
    }

    void CheckSingleAddressForAngles(uintptr_t addr, float vmPitch, float vmYaw, float tol,
        std::vector<uintptr_t>& outCands, size_t maxCands) {
        if (outCands.size() >= maxCands) return;
        float v[3]{};
        if (!SafeCopyRaw(addr, v, sizeof(v))) return;
        CollectAngleMatchesInBuffer(reinterpret_cast<const uint8_t*>(v), sizeof(v), addr, vmPitch, vmYaw, tol, outCands, maxCands);
    }

    bool IsKeyDownReal(int vk) {
        if (oGetAsyncKeyState) return (oGetAsyncKeyState(vk) & 0x8000) != 0;
        return (GetAsyncKeyState(vk) & 0x8000) != 0;
    }

    bool IsKeyModePressed(int mode) {
        switch (mode) {
        case AIM_KEY_RMB:    return IsKeyDownReal(VK_RBUTTON);
        case AIM_KEY_LMB:    return IsKeyDownReal(VK_LBUTTON);
        case AIM_KEY_SHIFT:  return IsKeyDownReal(VK_SHIFT);
        case AIM_KEY_ALT:    return IsKeyDownReal(VK_MENU);
        case AIM_KEY_X1:     return IsKeyDownReal(VK_XBUTTON1);
        case AIM_KEY_X2:     return IsKeyDownReal(VK_XBUTTON2);
        case AIM_KEY_ALWAYS: return true;
        default:             return false;
        }
    }

    int GetDesiredBoneIndex() {
        switch (g_Cfg.aimBone) {
        case AIM_BONE_HEAD:  return 7;
        case AIM_BONE_NECK:  return 6;
        case AIM_BONE_CHEST: return 4;
        default:             return 7;
        }
    }

    // Silent aim (как в TKazer/CS2-External-Silent-AimBot): угол выстрела подменяется
    // в глобальных ViewAngles на один тик, затем возвращается исходный угол камеры.
    bool s_SilentWritten = false;
    Vec2 s_SilentRestore{};
    Vec2 s_SilentWrittenValue{};

    void RunSilentAim(const ViewMatrix& vm, float screenW, float screenH, const Vec3& localOrigin) {
        (void)screenW;
        (void)screenH;
        if (!g_ViewAnglesAddr) return;

        // Возврат угла камеры после тика выстрела.
        if (s_SilentWritten) {
            Vec2 cur{};
            if (SafeRead(g_ViewAnglesAddr, cur) &&
                cur.x == s_SilentWrittenValue.x && cur.y == s_SilentWrittenValue.y) {
                SafeWrite(g_ViewAnglesAddr, s_SilentRestore);
            }
            s_SilentWritten = false;
        }

        if (!g_Cfg.silentAim || g_MenuOpen || g_UnloadRequested) return;
        if (!IsKeyModePressed(g_Cfg.silentKey)) return;

        float currentPitch = 0.0f, currentYaw = 0.0f;
        ExtractCameraAnglesFromVM(vm, currentPitch, currentYaw);

        const float crouchEyeZ = IsKeyDownReal(VK_LCONTROL) ? 46.0f : 64.0f;
        const Vec3 eye = localOrigin + Vec3{ 0.0f, 0.0f, crouchEyeZ };
        const int boneIdx = GetDesiredBoneIndex();

        float bestAngDist = g_Cfg.aimFov;
        float bestPitch = 0.0f, bestYaw = 0.0f;
        bool found = false;

        for (const auto& p : g_CachedPlayers) {
            if (p.health < 1 || p.health > 100) continue;
            const float distM = p.origin.DistTo(localOrigin) * 0.01905f;
            if (distM > g_Cfg.maxDistanceM) continue;

            Vec3 target{};
            if (p.bonesValid && p.bones[boneIdx].IsFinite()) target = p.bones[boneIdx];
            else if (p.bonesValid && p.bones[7].IsFinite()) target = p.bones[7];
            else target = p.origin + Vec3{ 0.0f, 0.0f, 58.0f };

            float tp = 0.0f, ty = 0.0f;
            CalcAngle3D(eye, target, tp, ty);
            const float dPitch = tp - currentPitch;
            const float dYaw = NormalizeAngleDeg(ty - currentYaw);
            const float d = sqrtf(dPitch * dPitch + dYaw * dYaw);
            if (d <= bestAngDist) {
                bestAngDist = d;
                bestPitch = tp;
                bestYaw = ty;
                found = true;
            }
        }

        if (!found) return;

        Vec2 cur{};
        if (!SafeRead(g_ViewAnglesAddr, cur) || !IsFiniteF(cur.x) || !IsFiniteF(cur.y)) return;

        s_SilentRestore = cur;
        s_SilentWrittenValue = { ClampFloat(bestPitch, -89.0f, 89.0f), NormalizeAngleDeg(bestYaw) };
        if (SafeWrite(g_ViewAnglesAddr, s_SilentWrittenValue)) {
            s_SilentWritten = true;
        }
    }

    float PointToSegmentDistSq2D(float px, float py, float ax, float ay, float bx, float by) {
        float vx = bx - ax, vy = by - ay;
        float wx = px - ax, wy = py - ay;
        float lenSq = vx * vx + vy * vy;
        float t = (lenSq > 0.0001f) ? ClampFloat((wx * vx + wy * vy) / lenSq, 0.0f, 1.0f) : 0.0f;
        float dx = px - (ax + vx * t);
        float dy = py - (ay + vy * t);
        return dx * dx + dy * dy;
    }

    bool IsCrosshairOnCapsule(const Vec3& a, const Vec3& b, float radiusWorld,
        const ViewMatrix& vm, float screenW, float screenH,
        float cx, float cy, float pxScale) {
        Vec2 sa{}, sb{};
        float wa = 0.0f, wb = 0.0f;
        if (!WorldToScreen(a, vm, screenW, screenH, sa, &wa) || wa < 1.0f) return false;
        if (!WorldToScreen(b, vm, screenW, screenH, sb, &wb) || wb < 1.0f) return false;

        float avgW = 0.5f * (wa + wb);
        float radPx = (radiusWorld / avgW) * pxScale;
        return PointToSegmentDistSq2D(cx, cy, sa.x, sa.y, sb.x, sb.y) <= (radPx * radPx);
    }

    bool IsCrosshairOnPlayer(const CachedPlayer& p, const ViewMatrix& vm,
        float screenW, float screenH, float cx, float cy, float pxScale) {
        if (p.bonesValid && p.bones[7].IsFinite()) {
            Vec3 skullTop = p.bones[7] + Vec3{ 0.0f, 0.0f, 2.5f };
            if (IsCrosshairOnCapsule(p.bones[7], skullTop, 4.6f, vm, screenW, screenH, cx, cy, pxScale)) {
                return true;
            }
            if (g_Cfg.trigHitbox == 1) return false;

            struct CapDef { int a, b; float r; };
            static constexpr CapDef kBodyCaps[] = {
                { 7, 6, 4.2f },
                { 6, 5, 5.2f },{ 5, 4, 6.8f },{ 4, 3, 7.0f },{ 3, 1, 6.8f },
                { 5, 8, 3.2f },{ 8, 9, 3.0f },{ 9, 10, 2.8f },
                { 5, 13, 3.2f },{ 13, 14, 3.0f },{ 14, 15, 2.8f },
                { 1, 17, 4.2f },{ 17, 18, 3.8f },{ 18, 19, 3.5f },
                { 1, 20, 4.2f },{ 20, 21, 3.8f },{ 21, 22, 3.5f }
            };
            for (const auto& c : kBodyCaps) {
                if (p.bones[c.a].IsFinite() && p.bones[c.b].IsFinite()) {
                    if (IsCrosshairOnCapsule(p.bones[c.a], p.bones[c.b], c.r, vm, screenW, screenH, cx, cy, pxScale)) {
                        return true;
                    }
                }
            }
            return false;
        }

        if (g_Cfg.trigHitbox == 1) {
            return IsCrosshairOnCapsule(p.origin + Vec3{ 0.0f, 0.0f, 60.0f },
                p.origin + Vec3{ 0.0f, 0.0f, 68.0f },
                4.8f, vm, screenW, screenH, cx, cy, pxScale);
        }
        return IsCrosshairOnCapsule(p.origin + Vec3{ 0.0f, 0.0f, 10.0f },
            p.origin + Vec3{ 0.0f, 0.0f, 68.0f },
            11.0f, vm, screenW, screenH, cx, cy, pxScale);
    }

    void RunTriggerbot(const ViewMatrix& vm, float screenW, float screenH, const Vec3& localOrigin) {
        ULONGLONG nowMs = GetTickCount64();

        if (!g_Cfg.trigEnabled || g_MenuOpen || g_UnloadRequested) {
            if (s_TrigMouseHeld) {
                SendLeftMouseFlag(MOUSEEVENTF_LEFTUP);
                s_TrigMouseHeld = false;
            }
            s_TrigState = TRIG_IDLE;
            return;
        }

        if (s_TrigState == TRIG_HOLD) {
            if ((nowMs - s_TrigTimer) >= 22) {
                if (s_TrigMouseHeld) {
                    SendLeftMouseFlag(MOUSEEVENTF_LEFTUP);
                    s_TrigMouseHeld = false;
                }
                s_TrigTimer = nowMs;
                s_TrigState = TRIG_COOLDOWN;
            }
            return;
        }

        if (s_TrigState == TRIG_COOLDOWN) {
            ULONGLONG cd = static_cast<ULONGLONG>((std::max)(20.0f, g_Cfg.trigCooldownMs));
            if ((nowMs - s_TrigTimer) < cd) return;
            s_TrigState = TRIG_IDLE;
        }

        if (!IsKeyModePressed(g_Cfg.trigKey)) {
            s_TrigState = TRIG_IDLE;
            return;
        }

        if (g_Cfg.trigKey != AIM_KEY_LMB && IsKeyDownReal(VK_LBUTTON)) {
            s_TrigState = TRIG_IDLE;
            return;
        }

        float cx = screenW * 0.5f;
        float cy = screenH * 0.5f;
        if (cx < 1.0f || cy < 1.0f) return;

        float sx = 1.0f, sy = 1.0f;
        ExtractProjectionScalesFromVM(vm, screenW, screenH, sx, sy);
        float pxScale = sy * (screenH * 0.5f);

        bool onTarget = false;
        for (const auto& p : g_CachedPlayers) {
            if (p.health < 1 || p.health > 100) continue;
            float distM = p.origin.DistTo(localOrigin) * 0.01905f;
            if (distM > g_Cfg.maxDistanceM) continue;

            if (IsCrosshairOnPlayer(p, vm, screenW, screenH, cx, cy, pxScale)) {
                onTarget = true;
                break;
            }
        }

        if (!onTarget) {
            s_TrigState = TRIG_IDLE;
            return;
        }

        if (s_TrigState == TRIG_IDLE) {
            if (g_Cfg.trigDelayMs <= 1.0f) {
                SendLeftMouseFlag(MOUSEEVENTF_LEFTDOWN);
                s_TrigMouseHeld = true;
                s_TrigTimer = nowMs;
                s_TrigState = TRIG_HOLD;
                LogEvent("Triggerbot shot (instant)");
            }
            else {
                s_TrigTimer = nowMs;
                s_TrigState = TRIG_DELAY;
            }
        }
        else if (s_TrigState == TRIG_DELAY) {
            if ((nowMs - s_TrigTimer) >= static_cast<ULONGLONG>(g_Cfg.trigDelayMs)) {
                SendLeftMouseFlag(MOUSEEVENTF_LEFTDOWN);
                s_TrigMouseHeld = true;
                s_TrigTimer = nowMs;
                s_TrigState = TRIG_HOLD;
                LogEvent("Triggerbot shot (delayed %.0fms)", g_Cfg.trigDelayMs);
            }
        }
    }
}

void StartViewAngleCalibration(const ViewMatrix& vm) {
    if (!g_ClientBase || !g_ClientSize) return;

    float vmPitch = 0.0f, vmYaw = 0.0f;
    ExtractCameraAnglesFromVM(vm, vmPitch, vmYaw);

    if (fabsf(vmPitch) < 2.0f && fabsf(vmYaw) < 2.0f) {
        g_CalibState = CALIB_FAILED;
        LogEvent("CalibStart rejected near (0,0) vm=(%.2f, %.2f)", vmPitch, vmYaw);
        return;
    }

    LONGLONG t0 = LogQpcNow();
    g_CalibCands.clear();
    g_ViewAnglesAddr = 0;

    CheckSingleAddressForAngles(g_ClientBase + Offsets::dwViewAngles, vmPitch, vmYaw, 1.0f, g_CalibCands, 64);

    uintptr_t inputBase = g_ClientBase + Offsets::dwCCSGOInput;
    std::vector<uint8_t> buf(4096);
    if (SafeCopyRaw(inputBase, buf.data(), 4096)) {
        CollectAngleMatchesInBuffer(buf.data(), 4096, inputBase, vmPitch, vmYaw, 1.0f, g_CalibCands, 64);
        for (int i = 0; i < 128 && g_CalibCands.size() < 64; ++i) {
            uintptr_t subPtr = *reinterpret_cast<const uintptr_t*>(buf.data() + static_cast<size_t>(i) * 8);
            if (subPtr > 0x10000000ULL && subPtr < 0x7FFFFFFFFFFFULL && (subPtr & 0x7) == 0) {
                std::vector<uint8_t> subBuf(4096);
                if (SafeCopyRaw(subPtr, subBuf.data(), 4096)) {
                    CollectAngleMatchesInBuffer(subBuf.data(), 4096, subPtr, vmPitch, vmYaw, 1.0f, g_CalibCands, 64);
                }
            }
        }
    }

    uintptr_t cursor = g_ClientBase;
    uintptr_t endMod = g_ClientBase + g_ClientSize;
    while (cursor < endMod && g_CalibCands.size() < 64) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<LPCVOID>(cursor), &mbi, sizeof(mbi)) != sizeof(mbi)) break;

        uintptr_t regStart = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        uintptr_t regEnd = regStart + mbi.RegionSize;
        bool writable = (mbi.State == MEM_COMMIT) && ((mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY)) != 0);

        if (writable) {
            for (uintptr_t page = regStart; page < regEnd && page < endMod && g_CalibCands.size() < 64; page += 4096) {
                size_t toRead = (std::min)(static_cast<size_t>(4096), static_cast<size_t>(regEnd - page));
                if (!SafeCopyRaw(page, buf.data(), toRead)) continue;
                CollectAngleMatchesInBuffer(buf.data(), toRead, page, vmPitch, vmYaw, 1.0f, g_CalibCands, 64);
            }
        }
        cursor = regEnd;
    }

    double scanMs = LogQpcMs(t0);
    if (g_CalibCands.empty()) {
        g_CalibState = CALIB_FAILED;
        LogEvent("CalibStart FAILED (0 cands) in %.2fms vm=(%.2f, %.2f)", scanMs, vmPitch, vmYaw);
        return;
    }

    s_CalibBaseVmPitch = vmPitch;
    s_CalibBaseVmYaw = vmYaw;
    g_CalibIndex = 0;
    s_CalibPhase = 0;
    s_CalibWaitFrames = 0;
    g_CalibState = CALIB_WAIT_MOVE;
    LogEvent("CalibStart WAIT_MOVE cands=%zu scanMs=%.2f vm=(%.2f, %.2f)", g_CalibCands.size(), scanMs, vmPitch, vmYaw);
}

void StepViewAngleCalibration(const ViewMatrix& vm) {
    float vmPitch = 0.0f, vmYaw = 0.0f;
    ExtractCameraAnglesFromVM(vm, vmPitch, vmYaw);

    if (g_CalibState == CALIB_WAIT_MOVE) {
        float dp = fabsf(vmPitch - s_CalibBaseVmPitch);
        float dy = fabsf(NormalizeAngleDeg(vmYaw - s_CalibBaseVmYaw));
        if (dp < 2.5f && dy < 2.5f) return;

        std::vector<uintptr_t> filtered;
        for (uintptr_t addr : g_CalibCands) {
            CheckSingleAddressForAngles(addr, vmPitch, vmYaw, 1.2f, filtered, 8);
        }
        g_CalibCands = std::move(filtered);
        if (g_CalibCands.empty()) {
            g_CalibState = CALIB_FAILED;
            LogEvent("CalibWaitMove FAILED after move (0 matched)");
            return;
        }
        g_CalibIndex = 0;
        s_CalibPhase = 0;
        s_CalibWaitFrames = 0;
        g_CalibState = CALIB_TESTING;
        LogEvent("CalibWaitMove -> TESTING filtered=%zu", g_CalibCands.size());
        return;
    }

    if (g_CalibState != CALIB_TESTING) return;
    if (g_CalibIndex >= g_CalibCands.size()) {
        g_CalibState = CALIB_FAILED;
        LogEvent("CalibTesting FAILED (all candidates exhausted)");
        return;
    }

    uintptr_t cand = g_CalibCands[g_CalibIndex];
    if (s_CalibPhase == 0) {
        Vec2 cur{};
        if (!SafeRead(cand, cur) || !IsFiniteF(cur.x) || !IsFiniteF(cur.y) ||
            fabsf(cur.x - vmPitch) > 1.8f || fabsf(NormalizeAngleDeg(cur.y - vmYaw)) > 1.8f) {
            ++g_CalibIndex;
            return;
        }
        s_CalibOrigAngle = cur;
        s_CalibPreVmPitch = vmPitch;

        float testPitch = cur.x + ((cur.x > 0.0f) ? -2.0f : 2.0f);
        SafeWrite(cand, Vec2{ testPitch, cur.y });
        s_CalibPhase = 1;
        s_CalibWaitFrames = 0;
    }
    else {
        if (++s_CalibWaitFrames < 2) return;

        SafeWrite(cand, s_CalibOrigAngle);

        if (fabsf(vmPitch - s_CalibPreVmPitch) > 0.8f) {
            g_ViewAnglesAddr = cand;
            g_CalibState = CALIB_OK;
            LogEvent("CalibResult OK va=0x%llX (delta=%.2f)",
                static_cast<unsigned long long>(cand),
                fabsf(vmPitch - s_CalibPreVmPitch));
        }
        else {
            ++g_CalibIndex;
            s_CalibPhase = 0;
        }
    }
}

float ComputeSmoothStepFraction(float smoothVal, float dt) {
    if (smoothVal <= 1.05f) return 1.0f;
    float t = ClampFloat((smoothVal - 1.0f) / 9.0f, 0.0f, 1.0f);
    float lambda = 55.0f * powf(1.8f / 55.0f, t);
    return ClampFloat(1.0f - expf(-lambda * dt), 0.002f, 1.0f);
}

void RunAimbot(const ViewMatrix& vm, float screenW, float screenH, const Vec3& localOrigin) {
    RunTriggerbot(vm, screenW, screenH, localOrigin);
    RunSilentAim(vm, screenW, screenH, localOrigin);

    if (!g_Cfg.aimEnabled || g_MenuOpen || !IsKeyModePressed(g_Cfg.aimKey)) {
        return;
    }
    if (!g_ViewAnglesAddr) {
        return;
    }

    float cx = screenW * 0.5f;
    float cy = screenH * 0.5f;
    if (cx < 1.0f || cy < 1.0f) return;

    float scaleX = 1.0f, scaleY = 1.0f;
    ExtractProjectionScalesFromVM(vm, screenW, screenH, scaleX, scaleY);

    float currentPitchDeg = 0.0f, currentYawDeg = 0.0f;
    ExtractCameraAnglesFromVM(vm, currentPitchDeg, currentYawDeg);

    float crouchEyeZ = IsKeyDownReal(VK_LCONTROL) ? 46.0f : 64.0f;
    Vec3 fallbackEye = localOrigin + Vec3{ 0.0f, 0.0f, crouchEyeZ };

    int boneIdx = GetDesiredBoneIndex();

    float bestAngDist = g_Cfg.aimFov;
    float bestErrYaw = 0.0f;
    float bestErrPitch = 0.0f;
    bool  found = false;

    for (const auto& p : g_CachedPlayers) {
        if (p.health < 1 || p.health > 100) continue;
        float distM = p.origin.DistTo(localOrigin) * 0.01905f;
        if (distM > g_Cfg.maxDistanceM) continue;

        Vec3 targetPos{};
        if (p.bonesValid && p.bones[boneIdx].IsFinite()) {
            targetPos = p.bones[boneIdx];
        }
        else if (p.bonesValid && p.bones[7].IsFinite()) {
            targetPos = p.bones[7];
        }
        else {
            targetPos = p.origin + Vec3{ 0.0f, 0.0f, 58.0f };
        }

        float clipW = 0.0f;
        Vec2 scr{};
        bool inFront = WorldToScreen(targetPos, vm, screenW, screenH, scr, &clipW) && clipW > 0.05f;

        float errYawDeg = 0.0f;
        float errPitchDeg = 0.0f;

        if (inFront) {
            float dx = scr.x - cx;
            float dy = scr.y - cy;
            errYawDeg = atanf((dx / cx) / scaleX) * RAD2DEG;
            errPitchDeg = atanf((dy / cy) / scaleY) * RAD2DEG;
        }
        else if (g_Cfg.aimFov > 80.0f) {
            float tPitch = 0.0f, tYaw = 0.0f;
            CalcAngle3D(fallbackEye, targetPos, tPitch, tYaw);
            errPitchDeg = tPitch - currentPitchDeg;
            errYawDeg = -NormalizeAngleDeg(tYaw - currentYawDeg);
        }
        else {
            continue;
        }

        float angDist = sqrtf(errYawDeg * errYawDeg + errPitchDeg * errPitchDeg);
        if (angDist <= bestAngDist) {
            bestAngDist = angDist;
            bestErrYaw = errYawDeg;
            bestErrPitch = errPitchDeg;
            found = true;
        }
    }

    if (!found) return;

    float stepFraction = ComputeSmoothStepFraction(g_Cfg.aimSmooth, g_DeltaTime);

    Vec2 curAngles{};
    if (SafeRead(g_ViewAnglesAddr, curAngles) &&
        IsFiniteF(curAngles.x) && IsFiniteF(curAngles.y)) {
        float newPitch = ClampFloat(curAngles.x + bestErrPitch * stepFraction, -89.0f, 89.0f);
        float newYaw = NormalizeAngleDeg(curAngles.y - bestErrYaw * stepFraction);
        SafeWrite(g_ViewAnglesAddr, Vec2{ newPitch, newYaw });
    }
}