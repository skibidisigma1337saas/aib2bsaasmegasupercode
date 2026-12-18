#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <Windows.h>
#include <Psapi.h>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "core/types.h"
#include "core/logger.h"

// Безопасное подключение MinHook
#if __has_include("MinHook.h")
#include "MinHook.h"
#elif __has_include("../MinHook.h")
#include "../MinHook.h"
#elif __has_include(<MinHook.h>)
#include <MinHook.h>
#else
extern "C" {
    typedef enum MH_STATUS { MH_UNKNOWN = -1, MH_OK = 0 } MH_STATUS;
    MH_STATUS __stdcall MH_Initialize(void);
    MH_STATUS __stdcall MH_CreateHook(void* pTarget, void* pDetour, void** ppOriginal);
    MH_STATUS __stdcall MH_EnableHook(void* pTarget);
    MH_STATUS __stdcall MH_DisableHook(void* pTarget);
}
#endif

// Логирование
extern void LogEvent(const char* fmt, ...);
extern void LogFlush();

// Глобальные переменные настроек
bool  g_bChamsEnabled = true;
bool  g_bChamsXQZ = true;
bool  g_bChamsEnemyOnly = true;
float g_flChamsColorVis[4] = { 1.0f, 0.0f, 1.0f, 1.0f }; // Magenta (в поле зрения)
float g_flChamsColorXQZ[4] = { 0.0f, 1.0f, 1.0f, 1.0f }; // Cyan (за стеной)

namespace {
    using DrawArrayFn = bool(__fastcall*)(
        void* pSceneAnimatableObject,
        void* dxCtx,
        void* drawList,
        int   count,
        void* a5,
        void* a6,
        void* a7,
        void* a8,
        void* a9,
        void* a10
        );

    DrawArrayFn oDrawArray = nullptr;

    void* g_pCustomChamsMat = nullptr;
    void* g_pEngineVisMat = nullptr;
    bool     g_bMaterialsInit = false;
    uint64_t g_LocalPawn = 0;
    uint8_t  g_LocalTeam = 0;

    inline bool IsValidMaterialPtr(void* ptr) {
        if (!ptr || reinterpret_cast<uintptr_t>(ptr) < 0x10000 || reinterpret_cast<uintptr_t>(ptr) > 0x7FFFFFFFFFFF) {
            return false;
        }
        __try {
            uintptr_t vtbl = *reinterpret_cast<uintptr_t*>(ptr);
            if (vtbl < 0x10000 || vtbl > 0x7FFFFFFFFFFF) return false;
            if (IsBadReadPtr(reinterpret_cast<void*>(vtbl), 8)) return false;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    const char* SafeGetMaterialName(void* pMat) {
        if (!IsValidMaterialPtr(pMat)) return nullptr;
        __try {
            static const uintptr_t candidateOffsets[] = { 0x10, 0x18, 0x20, 0x28, 0x08, 0x30 };
            for (uintptr_t off : candidateOffsets) {
                const char* pName = *reinterpret_cast<const char**>(reinterpret_cast<uintptr_t>(pMat) + off);
                if (pName && !IsBadReadPtr(pName, 4)) {
                    if (pName[0] >= 0x20 && pName[0] <= 0x7E) {
                        if (strchr(pName, '/') != nullptr || strstr(pName, ".vmat") != nullptr) {
                            return pName;
                        }
                    }
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return nullptr;
        }
        return nullptr;
    }

    void* UnwrapMaterialHandle(void* outHandle) {
        if (!outHandle) return nullptr;
        __try {
            void* pData = *reinterpret_cast<void**>(outHandle);
            if (IsValidMaterialPtr(pData)) {
                LogEvent("[CHAMS] Successfully unwrapped CMaterial2*: %p", pData);
                return pData;
            }
            if (IsValidMaterialPtr(outHandle)) {
                LogEvent("[CHAMS] outHandle is directly CMaterial2*: %p", outHandle);
                return outHandle;
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            LogEvent("[CHAMS] Exception during unwrapping outHandle");
        }
        return nullptr;
    }

    struct SavedPrimitive {
        void** pMatSlot1;
        void* pOrigMat1;
        void** pMatSlot2;
        void* pOrigMat2;
        uint8_t* pColorBytes;
        uint8_t  origColor[4];
    };

    // Диагностика: раз в секунду пишет в лог, сколько было вызовов DrawArray,
    // сколько примитивов персонажа и сколько материалов реально подменено.
    uint32_t  g_diagCalls = 0;
    uint32_t  g_diagEntries = 0;
    uint32_t  g_diagChar = 0;
    uint32_t  g_diagSwapped = 0;
    uint16_t  g_diagFlags62 = 0;
    uint16_t  g_diagFlags64 = 0;
    char      g_diagName[64] = {};
    ULONGLONG g_diagLastTick = 0;

    void DiagTick() {
        ULONGLONG now = GetTickCount64();
        if (g_diagLastTick == 0) { g_diagLastTick = now; return; }
        if (now - g_diagLastTick < 1000) return;
        g_diagLastTick = now;
        LogEventNow("[CHAMS][DIAG] calls=%u entries=%u char=%u swapped=%u flags62=0x%04X flags64=0x%04X last=%s",
            g_diagCalls, g_diagEntries, g_diagChar, g_diagSwapped,
            g_diagFlags62, g_diagFlags64, g_diagName);
        g_diagCalls = g_diagEntries = g_diagChar = g_diagSwapped = 0;
        g_diagFlags62 = g_diagFlags64 = 0;
        g_diagName[0] = 0;
    }

    bool __fastcall hkDrawArray(
        void* pSceneAnimatableObject,
        void* dxCtx,
        void* drawList,
        int   count,
        void* a5,
        void* a6,
        void* a7,
        void* a8,
        void* a9,
        void* a10
    ) {
        if (!oDrawArray) return false;
        if (!drawList || count <= 0 || !g_Cfg.espChams) {
            return oDrawArray(pSceneAnimatableObject, dxCtx, drawList, count, a5, a6, a7, a8, a9, a10);
        }
        if (count > 4096 || IsBadReadPtr(drawList, static_cast<UINT>(count) * 0x70)) {
            return oDrawArray(pSceneAnimatableObject, dxCtx, drawList, count, a5, a6, a7, a8, a9, a10);
        }

        ++g_diagCalls;
        g_diagEntries += static_cast<uint32_t>(count);
        DiagTick();

        // Автозахват оригинального материала видимости Valve (только чтение)
        __try {
            for (int i = 0; i < count && i < 8; ++i) {
                uint8_t* pElem = reinterpret_cast<uint8_t*>(drawList) + (i * 0x70);
                void* curMat = *reinterpret_cast<void**>(pElem + 0x20);
                const char* name = SafeGetMaterialName(curMat);
                if (name && strstr(name, "player_visibility_datacolor.vmat")) {
                    if (!g_pEngineVisMat) {
                        g_pEngineVisMat = curMat;
                        LogEventNow("[CHAMS] Engine player_visibility_datacolor.vmat captured = %p", curMat);
                    }
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return oDrawArray(pSceneAnimatableObject, dxCtx, drawList, count, a5, a6, a7, a8, a9, a10);
        }

        void* pTargetMat = nullptr;
        if (g_pCustomChamsMat && IsValidMaterialPtr(g_pCustomChamsMat)) {
            pTargetMat = g_pCustomChamsMat;
        }
        else if (g_pEngineVisMat && IsValidMaterialPtr(g_pEngineVisMat)) {
            pTargetMat = g_pEngineVisMat;
        }
        if (!pTargetMat) {
            return oDrawArray(pSceneAnimatableObject, dxCtx, drawList, count, a5, a6, a7, a8, a9, a10);
        }

        SavedPrimitive saved[32]{};
        int savedCount = 0;
        bool faulted = false;

        __try {
            for (int i = 0; i < count && savedCount < 32; ++i) {
                uint8_t* pElem = reinterpret_cast<uint8_t*>(drawList) + (i * 0x70);
                void** pMatSlot1 = reinterpret_cast<void**>(pElem + 0x20);
                void** pMatSlot2 = reinterpret_cast<void**>(pElem + 0x28);

                void* curMat = *pMatSlot1;
                const char* name = SafeGetMaterialName(curMat);
                if (!name) continue;

                if (strstr(name, "sleeve") != nullptr || strstr(name, "arms") != nullptr ||
                    strstr(name, "glove") != nullptr || strstr(name, "v_models") != nullptr ||
                    strstr(name, "weapons/") != nullptr || strstr(name, "shared/arms") != nullptr) {
                    continue;
                }

                bool isCharacter = (strstr(name, "characters/models/") != nullptr) ||
                    (strstr(name, "_balaclava_") != nullptr) ||
                    (strstr(name, "_body_") != nullptr) ||
                    (strstr(name, "_legs_") != nullptr);
                if (!isCharacter) continue;

                ++g_diagChar;
                if (!g_diagName[0]) {
                    size_t nlen = strnlen(name, sizeof(g_diagName) - 1);
                    memcpy(g_diagName, name, nlen);
                    g_diagName[nlen] = 0;
                    g_diagFlags62 = *reinterpret_cast<uint16_t*>(pElem + 0x62);
                    g_diagFlags64 = *reinterpret_cast<uint16_t*>(pElem + 0x64);
                }

                saved[savedCount].pMatSlot1 = pMatSlot1;
                saved[savedCount].pOrigMat1 = curMat;
                saved[savedCount].pMatSlot2 = nullptr;
                saved[savedCount].pOrigMat2 = nullptr;
                saved[savedCount].pColorBytes = nullptr;
                memset(saved[savedCount].origColor, 0, 4);
                (void)pMatSlot2;

                // only the verified material pointer at +0x20 is touched;
                // +0x28 and +0x40..43 hold engine fields whose layout is unverified
                *pMatSlot1 = pTargetMat;

                ++g_diagSwapped;
                savedCount++;
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            faulted = true;
        }

        if (faulted) {
            LogEventNow("[CHAMS] hkDrawArray mutation faulted, passing through");
            __try {
                for (int i = 0; i < savedCount; ++i) {
                    *saved[i].pMatSlot1 = saved[i].pOrigMat1;
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
            return oDrawArray(pSceneAnimatableObject, dxCtx, drawList, count, a5, a6, a7, a8, a9, a10);
        }

        bool ret = oDrawArray(pSceneAnimatableObject, dxCtx, drawList, count, a5, a6, a7, a8, a9, a10);

        // restore original material after the draw
        __try {
            for (int i = 0; i < savedCount; ++i) {
                *saved[i].pMatSlot1 = saved[i].pOrigMat1;
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}

        return ret;
    }
}

// -----------------------------------------------------------------------------
// Экспортируемые функции для hooks.cpp и menu.cpp
// -----------------------------------------------------------------------------

void EnsureChamsMaterials() {
    if (g_bMaterialsInit) return;
    g_bMaterialsInit = true;

    if (!g_Cfg.espChams) {
        LogEventNow("[CHAMS] EnsureChamsMaterials skipped (chams off)");
        return;
    }

    HMODULE hMatSys = GetModuleHandleA("materialsystem2.dll");
    HMODULE hTier0 = GetModuleHandleA("tier0.dll");
    HMODULE hClient = GetModuleHandleA("client.dll");

    if (!hMatSys) return;

    using CreateInterfaceFn = void* (*)(const char*, int*);
    CreateInterfaceFn matSysFactory = reinterpret_cast<CreateInterfaceFn>(GetProcAddress(hMatSys, "CreateInterface"));
    if (!matSysFactory) return;

    void* pMatSys = nullptr;
    __try {
        pMatSys = matSysFactory("VMaterialSystem2_001", nullptr);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        pMatSys = nullptr;
    }
    if (!pMatSys) return;

    using KV3CtorFn = void* (*)(void*, __int64, __int64);
    using LoadKV3Fn = bool (*)(void*, void*, const char*, const void*, const char*, unsigned int);
    using CreateMatFn = void* (__fastcall*)(void*, void**, const char*, void*, __int64, __int64);

    KV3CtorFn fnKV3Ctor = nullptr;
    LoadKV3Fn fnLoadKV3 = nullptr;

    if (hClient) {
        MODULEINFO clientInfo{};
        uintptr_t clientStart = reinterpret_cast<uintptr_t>(hClient);
        uintptr_t ctorAddr = clientStart + 0x19B64D0;
        if (GetModuleInformation(GetCurrentProcess(), hClient, &clientInfo, sizeof(clientInfo))) {
            if (ctorAddr < reinterpret_cast<uintptr_t>(clientInfo.lpBaseOfDll) ||
                ctorAddr >= reinterpret_cast<uintptr_t>(clientInfo.lpBaseOfDll) + clientInfo.SizeOfImage - 16) {
                ctorAddr = 0;
            }
        }
        if (ctorAddr) fnKV3Ctor = reinterpret_cast<KV3CtorFn>(ctorAddr);
    }
    if (hTier0) {
        fnLoadKV3 = reinterpret_cast<LoadKV3Fn>(GetProcAddress(hTier0, "?LoadKV3@@YA_NPEAVKeyValues3@@PEAVCUtlString@@PEBDAEBUKV3ID_t@@2I@Z"));
        if (!fnLoadKV3) {
            MODULEINFO tier0Info{};
            uintptr_t fallbackAddr = reinterpret_cast<uintptr_t>(hTier0) + 0x1249E0;
            if (GetModuleInformation(GetCurrentProcess(), hTier0, &tier0Info, sizeof(tier0Info))) {
                uintptr_t base = reinterpret_cast<uintptr_t>(tier0Info.lpBaseOfDll);
                if (fallbackAddr < base || fallbackAddr >= base + tier0Info.SizeOfImage - 16) fallbackAddr = 0;
            }
            if (fallbackAddr) fnLoadKV3 = reinterpret_cast<LoadKV3Fn>(fallbackAddr);
        }
    }

    CreateMatFn fnCreateMat = nullptr;
    __try {
        void** pMatSysVt = *reinterpret_cast<void***>(pMatSys);
        if (pMatSysVt && !IsBadReadPtr(pMatSysVt, 30 * sizeof(void*))) {
            fnCreateMat = reinterpret_cast<CreateMatFn>(pMatSysVt[29]);
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        fnCreateMat = nullptr;
    }

    if (!fnKV3Ctor || !fnLoadKV3 || !fnCreateMat) {
        LogEventNow("[CHAMS] Missing required functions (Ctor=%p, Load=%p, Create=%p)", fnKV3Ctor, fnLoadKV3, fnCreateMat);
        return;
    }
    LogEventNow("[CHAMS] Functions ready: Ctor=%p Load=%p Create=%p matSys=%p",
        reinterpret_cast<void*>(fnKV3Ctor), reinterpret_cast<void*>(fnLoadKV3),
        reinterpret_cast<void*>(fnCreateMat), pMatSys);

    {
        bool createMatVerified = false;
        HMODULE hOwner = nullptr;
        if (fnCreateMat &&
            GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCSTR>(fnCreateMat), &hOwner) && hOwner == hMatSys) {
            uintptr_t rva = reinterpret_cast<uintptr_t>(fnCreateMat) - reinterpret_cast<uintptr_t>(hMatSys);
            createMatVerified = (rva == 0x3AF00);
            LogEventNow("[CHAMS] CreateMat rva=0x%llX (expected 0x3AF00) verified=%d",
                static_cast<unsigned long long>(rva), createMatVerified ? 1 : 0);
        }
        if (!createMatVerified) {
            LogEventNow("[CHAMS] custom KV3 material disabled, using captured engine material only");
            return;
        }
    }

    // KeyValues3 ctor at client+0x19B64D0 dereferences a null member (fault at +0x19B63B4),
    // so runtime KV3 material compile is disabled until a valid ctor offset is dumped.
    LogEventNow("[CHAMS] custom KV3 compile disabled (invalid KeyValues3 ctor), using captured engine material only");
    return;

    alignas(16) uint8_t kvBuffer[512]{};
    void* pKV3 = nullptr;
    __try {
        pKV3 = fnKV3Ctor(kvBuffer, 0, 0);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        pKV3 = nullptr;
    }
    if (!pKV3) pKV3 = kvBuffer;

    alignas(16) uint8_t dummyKV3ID[64]{};

    // Нативный шейдер персонажей Source 2 с отключенным Z-буфером
    const char vmatData[] =
        "<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} "
        "format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->\n"
        "{\n"
        "    shader = \"csgo_character.vfx\"\n"
        "    F_DISABLE_Z_BUFFERING = 1\n"
        "    F_DISABLE_Z_PREPASS = 1\n"
        "    F_DISABLE_Z_WRITE = 1\n"
        "    g_tColor = resource:\"materials/dev/primary_white_color_tga_f7b257f6.vtex\"\n"
        "}\n";

    LogEvent("[CHAMS] Compiling custom csgo_character.vfx KV3 material...");
    bool loadCharacter = false;
    __try {
        loadCharacter = fnLoadKV3(pKV3, nullptr, vmatData, dummyKV3ID, nullptr, 0);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        loadCharacter = false;
    }
    if (loadCharacter) {
        void* outHandle = nullptr;
        __try {
            fnCreateMat(pMatSys, &outHandle, "materials/dev/goyware_chams_char.vmat", pKV3, 0, 1);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            outHandle = nullptr;
        }
        g_pCustomChamsMat = UnwrapMaterialHandle(outHandle);
        LogEvent("[CHAMS] Compiled custom material = %p", g_pCustomChamsMat);
    }
    else {
        LogEvent("[CHAMS] fnLoadKV3 parse failed, trying unlitgeneric fallback");
        const char vmatUnlit[] =
            "<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} "
            "format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->\n"
            "{\n"
            "    shader = \"csgo_unlitgeneric.vfx\"\n"
            "    F_DISABLE_Z_BUFFERING = 1\n"
            "    g_tColor = resource:\"materials/dev/primary_white_color_tga_f7b257f6.vtex\"\n"
            "}\n";
        bool loadUnlit = false;
        __try {
            loadUnlit = fnLoadKV3(pKV3, nullptr, vmatUnlit, dummyKV3ID, nullptr, 0);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            loadUnlit = false;
        }
        if (loadUnlit) {
            void* outHandle = nullptr;
            __try {
                fnCreateMat(pMatSys, &outHandle, "materials/dev/goyware_chams_flat.vmat", pKV3, 0, 1);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                outHandle = nullptr;
            }
            g_pCustomChamsMat = UnwrapMaterialHandle(outHandle);
            LogEvent("[CHAMS] Compiled unlit fallback material = %p", g_pCustomChamsMat);
        }
    }
}

void UpdateChamsTargets(uint64_t localPawn, uint8_t localTeam) {
    g_LocalPawn = localPawn;
    g_LocalTeam = localTeam;
}

void ShutdownChamsBegin() {
    if (oDrawArray) {
        HMODULE hSceneSystem = GetModuleHandleA("scenesystem.dll");
        if (hSceneSystem) {
            void* pTarget = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(hSceneSystem) + 0x59FC0);
            MH_DisableHook(pTarget);
        }
    }
    LogEvent("[CHAMS] ShutdownChamsBegin completed");
}

void ShutdownChamsEnd() {
    oDrawArray = nullptr;
    g_pCustomChamsMat = nullptr;
    g_pEngineVisMat = nullptr;
    g_bMaterialsInit = false;
    LogEvent("[CHAMS] ShutdownChamsEnd completed");
}

const char* GetChamsStatusText() {
    if (!g_bChamsEnabled) return "Disabled";
    if (g_pCustomChamsMat && IsValidMaterialPtr(g_pCustomChamsMat)) return "Custom KV3 Active";
    if (g_pEngineVisMat && IsValidMaterialPtr(g_pEngineVisMat)) return "Engine Vis Active";
    if (oDrawArray != nullptr) return "Hooked (Waiting mat)";
    return "Not Hooked";
}

void InitChams() {
    static bool s_InitDone = false;
    if (s_InitDone) return;

    LogEventNow("[CHAMS] InitChams enter (espChams=%d)", g_Cfg.espChams ? 1 : 0);

    if (!g_Cfg.espChams) {
        LogEventNow("[CHAMS] disabled in config, DrawArray not hooked");
        return;
    }

    s_InitDone = true;

    HMODULE hSceneSystem = GetModuleHandleA("scenesystem.dll");
    if (!hSceneSystem) {
        hSceneSystem = LoadLibraryA("scenesystem.dll");
    }
    if (!hSceneSystem) {
        LogEventNow("[CHAMS] scenesystem.dll not found");
        return;
    }

    MODULEINFO moduleInfo{};
    if (!GetModuleInformation(GetCurrentProcess(), hSceneSystem, &moduleInfo, sizeof(moduleInfo))) {
        LogEventNow("[CHAMS] Unable to validate scenesystem.dll");
        return;
    }

    uintptr_t moduleStart = reinterpret_cast<uintptr_t>(moduleInfo.lpBaseOfDll);
    uintptr_t moduleEnd = moduleStart + moduleInfo.SizeOfImage;
    uintptr_t drawArrayAddr = moduleStart + 0x59FC0;
    if (drawArrayAddr < moduleStart || drawArrayAddr >= moduleEnd - 16) {
        LogEventNow("[CHAMS] DrawArray offset is outside scenesystem.dll");
        return;
    }
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(reinterpret_cast<LPCVOID>(drawArrayAddr), &mbi, sizeof(mbi)) != sizeof(mbi) ||
        mbi.State != MEM_COMMIT ||
        (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) == 0) {
        LogEventNow("[CHAMS] DrawArray address is not executable");
        return;
    }

    const unsigned char* pro = reinterpret_cast<const unsigned char*>(drawArrayAddr);
    LogEventNow("[CHAMS] DrawArray prologue: %02X %02X %02X %02X %02X %02X %02X %02X",
        pro[0], pro[1], pro[2], pro[3], pro[4], pro[5], pro[6], pro[7]);

    LogEventNow("[CHAMS] Hooking DrawArray at %p (rva 0x59FC0)", reinterpret_cast<void*>(drawArrayAddr));

    MH_STATUS st = MH_CreateHook(
        reinterpret_cast<void*>(drawArrayAddr),
        reinterpret_cast<void*>(hkDrawArray),
        reinterpret_cast<void**>(&oDrawArray)
    );

    if (st == MH_OK) {
        MH_STATUS en = MH_EnableHook(reinterpret_cast<void*>(drawArrayAddr));
        LogEventNow("[CHAMS] DrawArray hook enabled (create=%d enable=%d)", static_cast<int>(st), static_cast<int>(en));
        EnsureChamsMaterials();
    }
    else {
        LogEventNow("[CHAMS] MH_CreateHook failed (status=%d)", static_cast<int>(st));
    }
}