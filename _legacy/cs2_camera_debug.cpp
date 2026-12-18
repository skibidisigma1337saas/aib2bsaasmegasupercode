#include "core/types.h"
#include "core/logger.h"
#include "hooks/hooks.h"

#include <Psapi.h>

AppConfig     g_Cfg{};
HMODULE       g_SelfModule = nullptr;
uintptr_t     g_ClientBase = 0;
uintptr_t     g_ClientSize = 0;
bool          g_MenuOpen = true;
float         g_DeltaTime = 0.016f;
volatile bool g_UnloadRequested = false;

namespace {
    DWORD WINAPI MainThread(LPVOID) {
        LogInit();
        InstallCrashLogger();
        LogEventNow("MainThread started (self=0x%p)", static_cast<void*>(g_SelfModule));

        HMODULE hClient = nullptr;
        while (!(hClient = GetModuleHandleA("client.dll")) && !g_UnloadRequested) {
            Sleep(100);
        }

        if (!g_UnloadRequested && hClient) {
            MODULEINFO mi{};
            if (GetModuleInformation(GetCurrentProcess(), hClient, &mi, sizeof(mi))) {
                g_ClientBase = reinterpret_cast<uintptr_t>(mi.lpBaseOfDll);
                g_ClientSize = static_cast<uintptr_t>(mi.SizeOfImage);
            }
            else {
                g_ClientBase = reinterpret_cast<uintptr_t>(hClient);
                g_ClientSize = 0x2996000;
            }
            LogEventNow("client.dll base=0x%llX size=0x%llX",
                static_cast<unsigned long long>(g_ClientBase),
                static_cast<unsigned long long>(g_ClientSize));

            InstallHooks();
            LogEventNow("InstallHooks returned");

            while (!g_UnloadRequested) {
                Sleep(50);
            }

            ULONGLONG waitStart = GetTickCount64();
            while (!IsHooksCleanupDone() && (GetTickCount64() - waitStart) < 2000) {
                Sleep(10);
            }
            UnloadHooks();
        }

        LogShutdown();
        HMODULE self = g_SelfModule;
        FreeLibraryAndExitThread(self, 0);
        return 0;
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_SelfModule = hModule;
        DisableThreadLibraryCalls(hModule);
        HANDLE hThread = CreateThread(nullptr, 0, MainThread, nullptr, 0, nullptr);
        if (hThread) CloseHandle(hThread);
    }
    return TRUE;
}