#include "hooks/hooks.h"
#include "core/types.h"
#include "core/memory.h"
#include "core/logger.h"
#include "core/config_io.h"
#include "features/entities.h"
#include "features/aimbot.h"
#include "features/esp.h"
#include "features/chams.h"
#include "features/camera.h"
#include "features/glow.h"
#include "ui/menu.h"

#include "MinHook.h"
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

#include <d3d11.h>
#include <dxgi.h>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

GetAsyncKeyStateFn oGetAsyncKeyState = nullptr;

namespace {
    IDXGISwapChain* g_SwapChain = nullptr;
    ID3D11Device* g_Device = nullptr;
    ID3D11DeviceContext* g_Context = nullptr;
    ID3D11RenderTargetView* g_RTV = nullptr;
    HWND                    g_GameHwnd = nullptr;
    WNDPROC                 g_OrigWndProc = nullptr;
    bool                    g_ImGuiReady = false;
    volatile bool           g_CleanupDone = false;

    using PresentFn = HRESULT(WINAPI*)(IDXGISwapChain*, UINT, UINT);
    using ResizeBuffersFn = HRESULT(WINAPI*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
    using ClipCursorFn = BOOL(WINAPI*)(const RECT*);
    using SetCursorPosFn = BOOL(WINAPI*)(int, int);
    using GetRawInputDataFn = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
    using GetRawInputBufFn = UINT(WINAPI*)(PRAWINPUT, PUINT, UINT);

    PresentFn         oPresent = nullptr;
    ResizeBuffersFn   oResizeBuffers = nullptr;
    ClipCursorFn      oClipCursor = nullptr;
    SetCursorPosFn    oSetCursorPos = nullptr;
    GetRawInputDataFn oGetRawInputData = nullptr;
    GetRawInputBufFn  oGetRawInputBuffer = nullptr;

    struct QueuedMsg {
        UINT   msg = 0;
        WPARAM wParam = 0;
        LPARAM lParam = 0;
    };
    QueuedMsg        g_MsgRing[256]{};
    int              g_MsgHead = 0;
    int              g_MsgTail = 0;
    CRITICAL_SECTION g_QueueLock{};
    bool             g_QueueInit = false;

    LARGE_INTEGER g_PerfFreq{};
    LARGE_INTEGER g_LastFrameTime{};
    LONGLONG      g_PrevPresentQpc = 0;

    uintptr_t g_LastLocalPawn = 0;
    ULONGLONG g_MapDetectedTick = 0;
    uintptr_t g_AutoCalibPawn = 0;

    bool ShouldBlockGameInput() {
        return g_ImGuiReady && g_MenuOpen && !g_UnloadRequested;
    }

    BOOL WINAPI hkClipCursor(const RECT* lpRect) {
        if (ShouldBlockGameInput()) return oClipCursor(nullptr);
        return oClipCursor(lpRect);
    }

    BOOL WINAPI hkSetCursorPos(int X, int Y) {
        if (ShouldBlockGameInput()) return TRUE;
        return oSetCursorPos(X, Y);
    }

    UINT WINAPI hkGetRawInputData(HRAWINPUT hRawInput, UINT uiCommand, LPVOID pData, PUINT pcbSize, UINT cbSizeHeader) {
        UINT ret = oGetRawInputData(hRawInput, uiCommand, pData, pcbSize, cbSizeHeader);
        if (ShouldBlockGameInput() && uiCommand == RID_INPUT && pData != nullptr && ret != static_cast<UINT>(-1)) {
            if (ret >= sizeof(RAWINPUTHEADER)) {
                RAWINPUT* raw = reinterpret_cast<RAWINPUT*>(pData);
                if (raw->header.dwType == RIM_TYPEMOUSE && ret >= sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE)) {
                    raw->data.mouse.usButtonFlags = 0;
                    raw->data.mouse.usButtonData = 0;
                    raw->data.mouse.lLastX = 0;
                    raw->data.mouse.lLastY = 0;
                }
            }
        }
        return ret;
    }

    UINT WINAPI hkGetRawInputBuffer(PRAWINPUT pData, PUINT pcbSize, UINT cbSizeHeader) {
        if (ShouldBlockGameInput()) {
            if (pData != nullptr) oGetRawInputBuffer(pData, pcbSize, cbSizeHeader);
            return 0;
        }
        return oGetRawInputBuffer(pData, pcbSize, cbSizeHeader);
    }

    SHORT WINAPI hkGetAsyncKeyState(int vKey) {
        if (ShouldBlockGameInput()) {
            if (vKey == VK_LBUTTON || vKey == VK_RBUTTON || vKey == VK_MBUTTON ||
                vKey == VK_XBUTTON1 || vKey == VK_XBUTTON2) {
                return 0;
            }
        }
        return oGetAsyncKeyState(vKey);
    }

    void CreateRenderTarget() {
        if (!g_SwapChain || !g_Device) return;
        ID3D11Texture2D* backBuf = nullptr;
        if (SUCCEEDED(g_SwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&backBuf))) && backBuf) {
            g_Device->CreateRenderTargetView(backBuf, nullptr, &g_RTV);
            backBuf->Release();
        }
    }

    void ReleaseRenderTarget() {
        if (g_RTV) {
            g_RTV->Release();
            g_RTV = nullptr;
        }
    }

    LRESULT CALLBACK hkWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        if (g_UnloadRequested) {
            return CallWindowProcA(g_OrigWndProc, hWnd, msg, wParam, lParam);
        }

        if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
            if (wParam == VK_INSERT && !(lParam & (1LL << 30))) {
                g_MenuOpen = !g_MenuOpen;
                if (g_MenuOpen && oClipCursor) oClipCursor(nullptr);
                return 0;
            }
        }

        EnterCriticalSection(&g_QueueLock);
        int nextTail = (g_MsgTail + 1) & 255;
        if (nextTail != g_MsgHead) {
            g_MsgRing[g_MsgTail] = { msg, wParam, lParam };
            g_MsgTail = nextTail;
        }
        LeaveCriticalSection(&g_QueueLock);

        if (ShouldBlockGameInput()) {
            if (msg == WM_SETCURSOR) {
                SetCursor(nullptr);
                return TRUE;
            }
            if (msg == WM_INPUT) {
                return DefWindowProcA(hWnd, msg, wParam, lParam);
            }
            switch (msg) {
            case WM_MOUSEMOVE:
            case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
            case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK:
            case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MBUTTONDBLCLK:
            case WM_XBUTTONDOWN: case WM_XBUTTONUP: case WM_XBUTTONDBLCLK:
            case WM_MOUSEWHEEL:  case WM_MOUSEHWHEEL:
            case WM_KEYDOWN:     case WM_KEYUP:
            case WM_SYSKEYDOWN:  case WM_SYSKEYUP:
            case WM_CHAR:
                return 0;
            default:
                break;
            }
        }

        return CallWindowProcA(g_OrigWndProc, hWnd, msg, wParam, lParam);
    }

    HRESULT WINAPI hkResizeBuffers(IDXGISwapChain* pSwapChain, UINT BufferCount, UINT Width, UINT Height,
        DXGI_FORMAT NewFormat, UINT SwapChainFlags) {
        if (!oResizeBuffers) return DXGI_ERROR_INVALID_CALL;
        if (g_ImGuiReady && pSwapChain == g_SwapChain) {
            ImGui_ImplDX11_InvalidateDeviceObjects();
            ReleaseRenderTarget();
        }
        return oResizeBuffers(pSwapChain, BufferCount, Width, Height, NewFormat, SwapChainFlags);
    }

    void CleanupRenderOnPresentThread() {
        if (g_GameHwnd && g_OrigWndProc) {
            SetWindowLongPtrA(g_GameHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_OrigWndProc));
            g_OrigWndProc = nullptr;
        }
        if (g_ImGuiReady) {
            ImGui_ImplDX11_Shutdown();
            ImGui_ImplWin32_Shutdown();
            ImGui::DestroyContext();
            g_ImGuiReady = false;
        }
        ReleaseRenderTarget();
        if (g_Context) { g_Context->Release(); g_Context = nullptr; }
        if (g_Device) { g_Device->Release();  g_Device = nullptr; }
        g_SwapChain = nullptr;
        g_CleanupDone = true;
    }

    HRESULT WINAPI hkPresent(IDXGISwapChain* pSwapChain, UINT SyncInterval, UINT Flags) {
        if (!oPresent) return E_FAIL;
        if (!pSwapChain) return E_POINTER;

        if (g_SwapChain && pSwapChain != g_SwapChain) {
            return oPresent(pSwapChain, SyncInterval, Flags);
        }

        if (g_UnloadRequested) {
            if (!g_CleanupDone) {
                LogEvent("Unload cleanup running inside hkPresent");
                LogFlush();
                CleanupRenderOnPresentThread();
            }
            return oPresent(pSwapChain, SyncInterval, Flags);
        }

        LONGLONG tPresentStart = LogQpcNow();
        FramePerfData perf{};
        perf.frameDtMs = g_PrevPresentQpc ? LogQpcMs(g_PrevPresentQpc) : 0.0;
        g_PrevPresentQpc = tPresentStart;

        if (!g_ImGuiReady) {
            HRESULT getDeviceHr = pSwapChain->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&g_Device));
            if (FAILED(getDeviceHr) || !g_Device) {
                return oPresent(pSwapChain, SyncInterval, Flags);
            }
            g_Device->GetImmediateContext(&g_Context);
            if (!g_Context) {
                g_Device->Release();
                g_Device = nullptr;
                LogEvent("DX11 initialization failed: no immediate context");
                return oPresent(pSwapChain, SyncInterval, Flags);
            }
            DXGI_SWAP_CHAIN_DESC desc{};
            if (FAILED(pSwapChain->GetDesc(&desc)) || !desc.OutputWindow) {
                g_Context->Release();
                g_Context = nullptr;
                g_Device->Release();
                g_Device = nullptr;
                LogEvent("DX11 initialization failed: invalid swap chain");
                return oPresent(pSwapChain, SyncInterval, Flags);
            }
            g_SwapChain = pSwapChain;
            g_GameHwnd = desc.OutputWindow;

            CreateRenderTarget();
            LogEventNow("hkPresent first frame: hwnd=%p rtv=%p buf=%ux%u", static_cast<void*>(g_GameHwnd), static_cast<void*>(g_RTV), desc.BufferDesc.Width, desc.BufferDesc.Height);

            ImGui::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
            ImGui::StyleColorsDark();

            ImGui_ImplWin32_Init(g_GameHwnd);
            LogEventNow("ImGui_ImplWin32_Init ok");
            InitMenuFonts();
            ImGui_ImplDX11_Init(g_Device, g_Context);
            LogEventNow("ImGui_ImplDX11_Init ok");

            g_OrigWndProc = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrA(g_GameHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(hkWndProc))
                );

            QueryPerformanceFrequency(&g_PerfFreq);
            QueryPerformanceCounter(&g_LastFrameTime);
            g_ImGuiReady = true;
            if (g_MenuOpen && oClipCursor) oClipCursor(nullptr);

            LoadConfigFile();
            LogEventNow("Calling InitChams...");
            InitChams();
            InitCamera();
            InitGlow();
            LogEventNow("ImGui & DX11 initialized (hwnd=0x%p)", static_cast<void*>(g_GameHwnd));
        }

        if (!g_RTV) CreateRenderTarget();
        if (!g_RTV) return oPresent(pSwapChain, SyncInterval, Flags);

        if (g_MenuOpen && oClipCursor) {
            oClipCursor(nullptr);
        }

        LARGE_INTEGER nowPerf{};
        QueryPerformanceCounter(&nowPerf);
        if (g_PerfFreq.QuadPart > 0) {
            float dt = static_cast<float>(nowPerf.QuadPart - g_LastFrameTime.QuadPart) /
                static_cast<float>(g_PerfFreq.QuadPart);
            g_DeltaTime = ClampFloat(dt, 0.001f, 0.05f);
        }
        g_LastFrameTime = nowPerf;

        for (;;) {
            QueuedMsg qm{};
            bool hasMsg = false;
            EnterCriticalSection(&g_QueueLock);
            if (g_MsgHead != g_MsgTail) {
                qm = g_MsgRing[g_MsgHead];
                g_MsgHead = (g_MsgHead + 1) & 255;
                hasMsg = true;
            }
            LeaveCriticalSection(&g_QueueLock);
            if (!hasMsg) break;
            ImGui_ImplWin32_WndProcHandler(g_GameHwnd, qm.msg, qm.wParam, qm.lParam);
        }

        InvalidatePageCache();
        if (g_Cfg.espChams) {
            InitChams();
            EnsureChamsMaterials();
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::GetIO().MouseDrawCursor = g_MenuOpen;
        ImGui::NewFrame();

        DXGI_SWAP_CHAIN_DESC scDesc{};
        pSwapChain->GetDesc(&scDesc);
        float screenW = static_cast<float>(scDesc.BufferDesc.Width);
        float screenH = static_cast<float>(scDesc.BufferDesc.Height);

        ULONGLONG nowMs = GetTickCount64();

        uintptr_t localPawn = 0;
        uintptr_t localVTable = 0;
        uintptr_t localScene = 0;
        Vec3      localOrigin{};
        int       localHp = 0;
        uint8_t   localTeam = 0;
        ViewMatrix vm{};
        bool hasVM = g_ClientBase && SafeRead(g_ClientBase + Offsets::dwViewMatrix, vm);

        if (g_ClientBase) {
            SafeRead(g_ClientBase + Offsets::dwLocalPlayerPawn, localPawn);
        }

        bool localValid = ValidatePawnBase(localPawn, 0, &localScene, &localOrigin);
        if (localValid) {
            SafeRead(localPawn, localVTable);
            SafeRead(localPawn + Offsets::m_iHealth, localHp);
            SafeRead(localPawn + Offsets::m_iTeamNum, localTeam);
        }

        if (!localValid) {
            if (g_LastLocalPawn != 0) {
                LogEvent("Left map / local pawn invalid");
            }
            g_LastLocalPawn = 0;
            g_MapDetectedTick = 0;
            g_AutoCalibPawn = 0;
            g_CachedPlayers.clear();
            g_LastBonesOk = 0;
            UpdateChamsTargets(0, 0);
        }
        else {
            if (localPawn != g_LastLocalPawn) {
                g_LastLocalPawn = localPawn;
                g_MapDetectedTick = nowMs;
                g_CachedPlayers.clear();
                LogEvent("New localPawn=0x%llX vtable=0x%llX hp=%d team=%u",
                    static_cast<unsigned long long>(localPawn),
                    static_cast<unsigned long long>(localVTable),
                    localHp,
                    static_cast<unsigned>(localTeam));
            }

            if ((nowMs - g_MapDetectedTick) >= 2500) {
                LONGLONG tCal = LogQpcNow();
                if (hasVM) {
                    if (g_CalibState == CALIB_IDLE && localHp > 0 && localPawn != g_AutoCalibPawn) {
                        float vp = 0.0f, vy = 0.0f;
                        ExtractCameraAnglesFromVM(vm, vp, vy);
                        if (fabsf(vp) >= 2.0f || fabsf(vy) >= 2.0f) {
                            g_AutoCalibPawn = localPawn;
                            StartViewAngleCalibration(vm);
                        }
                    }
                    if (g_CalibState == CALIB_WAIT_MOVE || g_CalibState == CALIB_TESTING) {
                        StepViewAngleCalibration(vm);
                    }
                }
                perf.calibMs = LogQpcMs(tCal);

                LONGLONG tCache = LogQpcNow();
                UpdateEntityCache(localPawn, localVTable);
                perf.cacheMs = LogQpcMs(tCache);

                LONGLONG tBones = LogQpcNow();
                int bonesOk = 0;
                for (auto& p : g_CachedPlayers) {
                    uintptr_t curScene = 0;
                    Vec3 curOrigin{};
                    if (!ValidatePawnBase(p.pawn, localVTable, &curScene, &curOrigin)) {
                        p.health = 0;
                        continue;
                    }
                    int hp = 0;
                    if (!SafeRead(p.pawn + Offsets::m_iHealth, hp) || hp < 1 || hp > 100) {
                        p.health = 0;
                        continue;
                    }
                    p.scene = curScene;
                    p.origin = curOrigin;
                    p.health = hp;
                    if (FindAndReadBones(curScene, curOrigin, p)) ++bonesOk;
                }
                g_LastBonesOk = bonesOk;
                perf.bonesMs = LogQpcMs(tBones);

                UpdateChamsTargets(localPawn, localTeam);

                if (hasVM) {
                    ImDrawList* bg = ImGui::GetBackgroundDrawList();

                    LONGLONG tEsp = LogQpcNow();
                    RenderESP(bg, vm, screenW, screenH, localOrigin);
                    perf.espMs = LogQpcMs(tEsp);

                    LONGLONG tAim = LogQpcNow();
                    RunAimbot(vm, screenW, screenH, localOrigin);
                    perf.aimMs = LogQpcMs(tAim);
                }
            }
        }

        LONGLONG tMenu = LogQpcNow();
        RenderMenu(vm, localPawn, localVTable, localHp);
        perf.menuMs = LogQpcMs(tMenu);

        LONGLONG tIg = LogQpcNow();
        ImGui::Render();

        ID3D11RenderTargetView* prevRTV = nullptr;
        ID3D11DepthStencilView* prevDSV = nullptr;
        g_Context->OMGetRenderTargets(1, &prevRTV, &prevDSV);
        g_Context->OMSetRenderTargets(1, &g_RTV, nullptr);

        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        g_Context->OMSetRenderTargets(1, &prevRTV, prevDSV);
        if (prevRTV) prevRTV->Release();
        if (prevDSV) prevDSV->Release();
        perf.imguiMs = LogQpcMs(tIg);

        perf.presentMs = LogQpcMs(tPresentStart);
        perf.playersCached = static_cast<int>(g_CachedPlayers.size());
        perf.bonesOk = g_LastBonesOk;
        perf.slotsScanned = g_LastSlotsScanned;
        perf.calibState = static_cast<int>(g_CalibState);
        perf.viewAngles = g_ViewAnglesAddr;
        perf.localHp = localHp;
        perf.menuOpen = g_MenuOpen;
        perf.trigEnabled = g_Cfg.trigEnabled;
        LogRecordFrame(perf);

        return oPresent(pSwapChain, SyncInterval, Flags);
    }

    void HookExport(HMODULE mod, const char* name, LPVOID detour, LPVOID* orig) {
        if (!mod) return;
        FARPROC proc = GetProcAddress(mod, name);
        if (proc) MH_CreateHook(reinterpret_cast<LPVOID>(proc), detour, orig);
    }
}

bool InstallHooks() {
    InitializeCriticalSection(&g_QueueLock);
    g_QueueInit = true;
    g_CleanupDone = false;

    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = g_SelfModule;
    wc.lpszClassName = "CS2DummyDX11Wnd";
    RegisterClassExA(&wc);

    HWND dummyHwnd = CreateWindowExA(0, wc.lpszClassName, "", WS_OVERLAPPEDWINDOW,
        0, 0, 100, 100, nullptr, nullptr, g_SelfModule, nullptr);

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 1;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = dummyHwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    IDXGISwapChain* dummySC = nullptr;
    ID3D11Device* dummyDev = nullptr;
    ID3D11DeviceContext* dummyCtx = nullptr;
    D3D_FEATURE_LEVEL    fl{};

    bool ok = false;
    if (SUCCEEDED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        nullptr, 0, D3D11_SDK_VERSION, &sd,
        &dummySC, &dummyDev, &fl, &dummyCtx))) {
        void** vtbl = *reinterpret_cast<void***>(dummySC);
        void* pPresent = vtbl[8];
        void* pResizeBuffers = vtbl[13];

        dummyCtx->Release();
        dummyDev->Release();
        dummySC->Release();

        if (MH_Initialize() == MH_OK) {
            MH_CreateHook(pPresent, reinterpret_cast<LPVOID>(hkPresent), reinterpret_cast<LPVOID*>(&oPresent));
            MH_CreateHook(pResizeBuffers, reinterpret_cast<LPVOID>(hkResizeBuffers), reinterpret_cast<LPVOID*>(&oResizeBuffers));

            HMODULE hUser32 = GetModuleHandleA("user32.dll");
            HookExport(hUser32, "ClipCursor", reinterpret_cast<LPVOID>(hkClipCursor), reinterpret_cast<LPVOID*>(&oClipCursor));
            HookExport(hUser32, "SetCursorPos", reinterpret_cast<LPVOID>(hkSetCursorPos), reinterpret_cast<LPVOID*>(&oSetCursorPos));
            HookExport(hUser32, "GetRawInputData", reinterpret_cast<LPVOID>(hkGetRawInputData), reinterpret_cast<LPVOID*>(&oGetRawInputData));
            HookExport(hUser32, "GetRawInputBuffer", reinterpret_cast<LPVOID>(hkGetRawInputBuffer), reinterpret_cast<LPVOID*>(&oGetRawInputBuffer));
            HookExport(hUser32, "GetAsyncKeyState", reinterpret_cast<LPVOID>(hkGetAsyncKeyState), reinterpret_cast<LPVOID*>(&oGetAsyncKeyState));

            ok = (MH_EnableHook(MH_ALL_HOOKS) == MH_OK);
        }
    }

    if (dummyHwnd) DestroyWindow(dummyHwnd);
    UnregisterClassA(wc.lpszClassName, g_SelfModule);
    LogEventNow("InstallHooks result=%d", ok ? 1 : 0);
    return ok;
}

bool IsHooksCleanupDone() {
    return g_CleanupDone || !g_ImGuiReady;
}

void UnloadHooks() {
    SaveConfigFile();
    ShutdownGlow();
    ShutdownCamera();
    ShutdownChamsBegin();
    MH_DisableHook(MH_ALL_HOOKS);
    Sleep(50);
    MH_Uninitialize();
    ShutdownChamsEnd();
    if (g_QueueInit) {
        DeleteCriticalSection(&g_QueueLock);
        g_QueueInit = false;
    }
    LogEvent("UnloadHooks finished");
}