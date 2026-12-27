// LMSS overlay renderer for the LeviLamina client port.
//
// Rendering approach based on MCBE-DLL-Menu by h-arvs
// (https://github.com/h-arvs/MCBE-DLL-Menu, CC BY 4.0), as was the original
// LMSS project. Changes for the LeviLamina port were made.
//
// The original project hooked the game's swapchain through kiero + safetyhook.
// This port keeps the exact same rendering strategy (Dear ImGui drawn through
// D3D11On12 on top of RenderDragon's D3D12 back buffer) but installs the DXGI
// hooks with LeviLamina's own memory-hook API, so no second hook library is
// needed inside LeviLamina.

#include <windows.h>

// windows.h pulls in the rpcndr.h small/middle/large macros which collide with
// identifiers used by the LeviLamina headers.
#undef small
#undef middle
#undef large

// LeviLamina's mc headers define stub D3D12 structs for its own metadata. When
// the real d3d12.h is needed as well, give the SDK's copies different names
// (same trick the BediEditor client mod uses) so both can coexist.
#define D3D12_FEATURE_DATA_D3D12_OPTIONS D3D12_FEATURE_DATA_D3D12_OPTIONS_LEGACY
#define D3D12_FEATURE_DATA_ARCHITECTURE  D3D12_FEATURE_DATA_ARCHITECTURE_LEGACY
#define D3D12_RAYTRACING_GEOMETRY_DESC   D3D12_RAYTRACING_GEOMETRY_DESC_LEGACY

#include <d3d11.h>
#include <d3d11on12.h>
#include <d3d12.h>
#include <dxgi1_5.h>

#undef D3D12_FEATURE_DATA_D3D12_OPTIONS
#undef D3D12_FEATURE_DATA_ARCHITECTURE
#undef D3D12_RAYTRACING_GEOMETRY_DESC
#undef small
#undef middle
#undef large

#include <winrt/base.h>

#include "ll/api/memory/Hook.h"

#include <imgui.h>
#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"

#include "imgui/ImGuiHooks.h"
#include "Global.h"
#include "api/Logger.h"
#include "gui/GUI.h"
#include "gui/HardwareInfo.h"

#include <atomic>
#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

// Declared by imgui_impl_win32.cpp; the header hides it behind #if 0.
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------

HWND g_window{};

bool              g_initialized = false; // hooks installed by this module
std::atomic<bool> g_active{false};       // renderer allowed to touch D3D/ImGui
std::atomic<int>  g_renderInFlight{0};

winrt::com_ptr<ID3D11Device>        g_d3d11Device{};
winrt::com_ptr<ID3D11On12Device>    g_d3d11on12Device{};
winrt::com_ptr<ID3D11DeviceContext> g_d3d11DeviceContext{};
winrt::com_ptr<ID3D12CommandQueue>  g_d3d12CommandQueue{};

struct BufferData {
    winrt::com_ptr<ID3D12Resource> native;
    winrt::com_ptr<ID3D11Resource> wrapped;
};
std::vector<BufferData> wrappedBuffers;

bool g_dx11BackendReady  = false;
bool g_win32BackendReady = false;
bool g_imguiReady        = false;

WNDPROC g_origWndProc     = nullptr;
bool    g_wndProcHooked   = false;

// Original D3D functions (filled by LeviLamina's hook API).
using PresentFn             = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using Present1Fn            = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, DXGI_PRESENT_PARAMETERS const*);
using ResizeBuffersFn       = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using ResizeBuffers1Fn      = HRESULT(STDMETHODCALLTYPE*)(
    IDXGISwapChain3*,
    UINT,
    UINT,
    UINT,
    DXGI_FORMAT,
    UINT,
    UINT const*,
    IUnknown* const*
);
using ExecuteCommandListsFn = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);

PresentFn             g_oPresent{};
Present1Fn            g_oPresent1{};
ResizeBuffersFn       g_oResizeBuffers{};
ResizeBuffers1Fn      g_oResizeBuffers1{};
ExecuteCommandListsFn g_oExecuteCommandLists{};

void* g_targetPresent             = nullptr;
void* g_targetPresent1            = nullptr;
void* g_targetResizeBuffers       = nullptr;
void* g_targetResizeBuffers1      = nullptr;
void* g_targetExecuteCommandLists = nullptr;

void* detourPresent             = nullptr;
void* detourPresent1            = nullptr;
void* detourResizeBuffers       = nullptr;
void* detourResizeBuffers1      = nullptr;
void* detourExecuteCommandLists = nullptr;

// ---------------------------------------------------------------------------
// Window lookup
// ---------------------------------------------------------------------------

struct WindowSearch {
    DWORD pid      = 0;
    HWND  best     = nullptr;
    int   bestScore = -1;
};

BOOL CALLBACK enumWindowProc(HWND hwnd, LPARAM lparam) {
    auto* search = reinterpret_cast<WindowSearch*>(lparam);

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != search->pid || !IsWindowVisible(hwnd)) {
        return TRUE;
    }

    wchar_t cls[64]{};
    wchar_t title[128]{};
    GetClassNameW(hwnd, cls, 64);
    GetWindowTextW(hwnd, title, 128);

    int score = 0;
    if (std::wcscmp(cls, L"Bedrock") == 0) score += 10;
    if (std::wcscmp(cls, L"Minecraft") == 0) score += 5;
    if (title[0] != L'\0') score += 1;
    if (std::wcsstr(title, L"Minecraft") != nullptr) score += 5;

    if (score > search->bestScore) {
        search->bestScore = score;
        search->best      = hwnd;
    }
    return TRUE;
}

HWND findGameWindow() {
    // Regular Bedrock client.
    if (HWND hwnd = FindWindowW(L"Bedrock", L"Minecraft")) return hwnd;
    if (HWND hwnd = FindWindowW(L"Bedrock", nullptr)) return hwnd;
    if (HWND hwnd = FindWindowW(L"Minecraft", nullptr)) return hwnd;

    // LeviLauncher / GDK builds may use different class names; fall back to
    // the best visible top-level window owned by this process.
    WindowSearch search{GetCurrentProcessId(), nullptr, -1};
    EnumWindows(&enumWindowProc, reinterpret_cast<LPARAM>(&search));
    return search.best;
}

// ---------------------------------------------------------------------------
// ImGui / D3D helpers
// ---------------------------------------------------------------------------

void resetD3DState() {
    if (g_dx11BackendReady) {
        ImGui_ImplDX11_Shutdown();
        g_dx11BackendReady = false;
    }
    if (g_win32BackendReady) {
        ImGui_ImplWin32_Shutdown();
        g_win32BackendReady = false;
    }
    if (ImGui::GetCurrentContext()) {
        ImGui::DestroyContext();
    }
    g_imguiReady = false;

    wrappedBuffers.clear();
    g_d3d11DeviceContext = nullptr;
    g_d3d11on12Device    = nullptr;
    g_d3d11Device        = nullptr;
}

bool initializeImGuiBackends() {
    initializeImGui(false);

    g_dx11BackendReady = ImGui_ImplDX11_Init(g_d3d11Device.get(), g_d3d11DeviceContext.get());
    if (!g_dx11BackendReady) {
        Logger::log("Failed to initialize ImGui DX11 backend");
        resetD3DState();
        return false;
    }

    g_win32BackendReady = ImGui_ImplWin32_Init(g_window);
    if (!g_win32BackendReady) {
        Logger::log("Failed to initialize ImGui Win32 backend");
        resetD3DState();
        return false;
    }

    g_imguiReady = true;
    Logger::log("Initialized ImGui");
    return true;
}

// Creates the D3D11 device (or D3D11On12 device) and the ImGui backends on the
// first successfully presented frame. Returns without doing anything when the
// command queue has not been captured yet; the next frame retries.
void initDeviceIfNeeded(IDXGISwapChain3* pSwapChain) {
    if (g_d3d11Device) {
        return;
    }

    winrt::com_ptr<ID3D12Device> d3d12Device{};
    if (SUCCEEDED(pSwapChain->GetDevice(IID_PPV_ARGS(d3d12Device.put())))) {
        setGraphicsApi(GraphicsApi::D3D12);
        LUID const luid = d3d12Device->GetAdapterLuid();
        setCurrentAdapterLuid(luid);

        UINT const deviceFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;

        auto commandQueue = g_d3d12CommandQueue.get();
        if (!commandQueue) {
            // The ExecuteCommandLists hook has not seen a DIRECT queue yet.
            return;
        }

        // The swap chain device and the captured command queue must belong to
        // the same D3D12 device, otherwise D3D11On12CreateDevice fails.
        winrt::com_ptr<ID3D12Device> queueDevice{};
        if (SUCCEEDED(commandQueue->GetDevice(IID_PPV_ARGS(queueDevice.put())))) {
            d3d12Device = queueDevice;
        }

        HRESULT hr = D3D11On12CreateDevice(
            d3d12Device.get(),
            deviceFlags,
            nullptr,
            0,
            reinterpret_cast<IUnknown* const*>(&commandQueue),
            1,
            0,
            g_d3d11Device.put(),
            g_d3d11DeviceContext.put(),
            nullptr
        );
        if (FAILED(hr)) {
            Logger::log("D3D11On12CreateDevice failed: 0x%08X", static_cast<unsigned int>(hr));
            return;
        }

        g_d3d11on12Device = g_d3d11Device.as<ID3D11On12Device>();
        Logger::log("Initialized d3d11on12");
    } else if (SUCCEEDED(pSwapChain->GetDevice(IID_PPV_ARGS(g_d3d11Device.put())))) {
        setGraphicsApi(GraphicsApi::D3D11);
        g_d3d11Device->GetImmediateContext(g_d3d11DeviceContext.put());

        IDXGIDevice* dxgiDevice = nullptr;
        if (SUCCEEDED(g_d3d11Device->QueryInterface(IID_PPV_ARGS(&dxgiDevice)))) {
            IDXGIAdapter* adapter = nullptr;
            if (SUCCEEDED(dxgiDevice->GetAdapter(&adapter))) {
                DXGI_ADAPTER_DESC desc = {};
                adapter->GetDesc(&desc);
                setCurrentAdapterLuid(desc.AdapterLuid);
                adapter->Release();
            }
            dxgiDevice->Release();
        }

        Logger::log("Present: D3D11 device acquired");
    } else {
        Logger::log("Present: GetDevice failed (neither D3D12 nor D3D11)");
        setGraphicsApi(GraphicsApi::Unknown);
        return;
    }

    initializeImGuiBackends();
}

void renderImGui(IDXGISwapChain* rawSwapChain) {
    if (!g_active.load(std::memory_order_acquire)) {
        return;
    }

    g_renderInFlight.fetch_add(1, std::memory_order_acq_rel);
    struct InFlightGuard {
        ~InFlightGuard() { g_renderInFlight.fetch_sub(1, std::memory_order_acq_rel); }
    } guard;

    if (!g_active.load(std::memory_order_acquire)) {
        return;
    }

    winrt::com_ptr<IDXGISwapChain3> pSwapChain{};
    winrt::com_ptr<ID3D11Resource>  backBuffer{};
    bool                            wrappedResourceAcquired = false;

    try {
        winrt::check_hresult(rawSwapChain->QueryInterface(IID_PPV_ARGS(pSwapChain.put())));

        initDeviceIfNeeded(pSwapChain.get());
        if (!g_imguiReady) {
            return;
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();

        updateImGui();

        ImGui::Render();

        if (g_d3d11on12Device) {
            DXGI_SWAP_CHAIN_DESC desc;
            winrt::check_hresult(pSwapChain->GetDesc(&desc));
            UINT const buffer_count = desc.BufferCount;

            if (buffer_count != wrappedBuffers.size()) {
                wrappedBuffers.clear();
                wrappedBuffers.resize(buffer_count);
                for (UINT i = 0; i < buffer_count; i++) {
                    auto& bufferData = wrappedBuffers.at(i);

                    winrt::check_hresult(pSwapChain->GetBuffer(i, IID_PPV_ARGS(bufferData.native.put())));

                    D3D11_RESOURCE_FLAGS resourceFlags{};
                    resourceFlags.BindFlags = D3D11_BIND_RENDER_TARGET;
                    winrt::check_hresult(g_d3d11on12Device->CreateWrappedResource(
                        bufferData.native.get(),
                        &resourceFlags,
                        D3D12_RESOURCE_STATE_RENDER_TARGET,
                        D3D12_RESOURCE_STATE_PRESENT,
                        IID_PPV_ARGS(bufferData.wrapped.put())
                    ));
                }
                Logger::log("Wrapped resources");
            }

            backBuffer.copy_from(wrappedBuffers[pSwapChain->GetCurrentBackBufferIndex()].wrapped.get());
            auto backBufferPtr = backBuffer.get();
            g_d3d11on12Device->AcquireWrappedResources(&backBufferPtr, 1);
            wrappedResourceAcquired = true;
        } else {
            winrt::check_hresult(pSwapChain->GetBuffer(0, IID_PPV_ARGS(backBuffer.put())));
        }

        winrt::com_ptr<ID3D11RenderTargetView> renderTargetView{};
        winrt::check_hresult(g_d3d11Device->CreateRenderTargetView(
            backBuffer.get(),
            nullptr,
            renderTargetView.put()
        ));

        auto rtv = renderTargetView.get();
        g_d3d11DeviceContext->OMSetRenderTargets(1, &rtv, nullptr);

        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        if (g_d3d11on12Device) {
            auto backBufferPtr = backBuffer.get();
            g_d3d11on12Device->ReleaseWrappedResources(&backBufferPtr, 1);
            wrappedResourceAcquired = false;
        }

        g_d3d11DeviceContext->Flush();
    } catch (winrt::hresult_error const& e) {
        Logger::log("D3D error in present hook: 0x%08X", static_cast<unsigned int>(e.code()));
        if (wrappedResourceAcquired && g_d3d11on12Device && backBuffer) {
            auto backBufferPtr = backBuffer.get();
            g_d3d11on12Device->ReleaseWrappedResources(&backBufferPtr, 1);
            if (g_d3d11DeviceContext) {
                g_d3d11DeviceContext->Flush();
            }
        }
        resetD3DState();
    }
}

// ---------------------------------------------------------------------------
// D3D detours
// ---------------------------------------------------------------------------

HRESULT STDMETHODCALLTYPE presentHook(IDXGISwapChain* pSwapChain, UINT syncInterval, UINT flags) {
    renderImGui(pSwapChain);
    return g_oPresent(pSwapChain, syncInterval, flags);
}

HRESULT STDMETHODCALLTYPE present1Hook(
    IDXGISwapChain1*               pSwapChain,
    UINT                           syncInterval,
    UINT                           presentFlags,
    DXGI_PRESENT_PARAMETERS const* pPresentParameters
) {
    renderImGui(pSwapChain);
    return g_oPresent1(pSwapChain, syncInterval, presentFlags, pPresentParameters);
}

void STDMETHODCALLTYPE executeCommandListsHook(
    ID3D12CommandQueue*       queue,
    UINT                      numCommandLists,
    ID3D12CommandList* const* ppCommandLists
) {
    if (!g_d3d12CommandQueue && queue) {
        D3D12_COMMAND_QUEUE_DESC desc = queue->GetDesc();
        // D3D11On12CreateDevice only accepts a DIRECT queue.
        if (desc.Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
            g_d3d12CommandQueue.copy_from(queue);
            Logger::log("Got Command Queue (DIRECT)");
        }
    }

    g_oExecuteCommandLists(queue, numCommandLists, ppCommandLists);
}

void prepareForResize() {
    if (g_d3d11DeviceContext) {
        if (g_d3d11on12Device) {
            wrappedBuffers.clear();
        }
        g_d3d11DeviceContext->Flush();
    }
}

HRESULT STDMETHODCALLTYPE resizeBuffersHook(
    IDXGISwapChain* swapChain,
    UINT            bufferCount,
    UINT            width,
    UINT            height,
    DXGI_FORMAT     newFormat,
    UINT            swapChainFlags
) {
    prepareForResize();
    return g_oResizeBuffers(swapChain, bufferCount, width, height, newFormat, swapChainFlags);
}

HRESULT STDMETHODCALLTYPE resizeBuffers1Hook(
    IDXGISwapChain3* swapChain,
    UINT             bufferCount,
    UINT             width,
    UINT             height,
    DXGI_FORMAT      newFormat,
    UINT             swapChainFlags,
    UINT const*      pCreationNodeMask,
    IUnknown* const* ppPresentQueue
) {
    prepareForResize();
    return g_oResizeBuffers1(
        swapChain,
        bufferCount,
        width,
        height,
        newFormat,
        swapChainFlags,
        pCreationNodeMask,
        ppPresentQueue
    );
}

// ---------------------------------------------------------------------------
// Window procedure subclass
// ---------------------------------------------------------------------------

LRESULT CALLBACK wndProcHook(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (g_active.load(std::memory_order_acquire) && ImGui::GetCurrentContext()) {
        if (ImGui_ImplWin32_WndProcHandler(hWnd, uMsg, wParam, lParam)) {
            return 1;
        }
    }

    if (g_origWndProc) {
        return CallWindowProcW(g_origWndProc, hWnd, uMsg, wParam, lParam);
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

void installWndProcHook() {
    if (!g_window || g_wndProcHooked) {
        return;
    }
    SetLastError(0);
    LONG_PTR const old = SetWindowLongPtrW(g_window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&wndProcHook));
    if (old != 0 || GetLastError() == 0) {
        g_origWndProc   = reinterpret_cast<WNDPROC>(old);
        g_wndProcHooked = true;
        Logger::log("Hooked WndProc");
    } else {
        Logger::log("Failed to hook WndProc (error %lu)", GetLastError());
    }
}

void removeWndProcHook() {
    if (g_window && g_wndProcHooked) {
        // Only restore when our hook is still on top, so a later mod's hook is
        // never removed by mistake.
        if (GetWindowLongPtrW(g_window, GWLP_WNDPROC) == reinterpret_cast<LONG_PTR>(&wndProcHook)) {
            SetWindowLongPtrW(g_window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_origWndProc));
        }
        g_wndProcHooked = false;
        g_origWndProc   = nullptr;
    }
}

// ---------------------------------------------------------------------------
// Hook installation / removal
// ---------------------------------------------------------------------------

void unhookAll() {
    auto remove = [](void*& target, void*& detour) {
        if (target && detour) {
            ll::memory::unhook(target, detour);
        }
        target = nullptr;
        detour = nullptr;
    };

    remove(g_targetPresent, detourPresent);
    remove(g_targetPresent1, detourPresent1);
    remove(g_targetResizeBuffers, detourResizeBuffers);
    remove(g_targetResizeBuffers1, detourResizeBuffers1);
    remove(g_targetExecuteCommandLists, detourExecuteCommandLists);
}

constexpr wchar_t const* kDummyWindowClass = L"LMSS_DummyOverlayProbe";

// A hidden throw-away window for the dummy D3D11 swap chain. Keeping the probe
// away from the game's own window means hook discovery can never interfere
// with RenderDragon's swap chain.
HWND createDummyWindow() {
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = DefWindowProcW;
    wc.hInstance     = Global::hModule;
    wc.lpszClassName = kDummyWindowClass;

    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        Logger::log("RegisterClassExW failed: %lu", GetLastError());
        return nullptr;
    }

    HWND const hwnd = CreateWindowExW(
        0,
        kDummyWindowClass,
        L"LMSS probe",
        WS_OVERLAPPEDWINDOW,
        0,
        0,
        1,
        1,
        nullptr,
        nullptr,
        Global::hModule,
        nullptr
    );
    if (!hwnd) {
        Logger::log("CreateWindowExW failed: %lu", GetLastError());
    }
    return hwnd;
}

void destroyDummyWindow(HWND hwnd) {
    if (hwnd) {
        DestroyWindow(hwnd);
    }
    UnregisterClassW(kDummyWindowClass, Global::hModule);
}

} // namespace

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

bool initImGuiHooks() {
    if (g_initialized) {
        return true;
    }

    HWND const hwnd = findGameWindow();
    if (!hwnd) {
        return false;
    }
    g_window = hwnd;
    Logger::log("Game window: %p", static_cast<void*>(hwnd));

    installWndProcHook();

    // Discover the shared DXGI / D3D12 entry points through throw-away objects.
    // Every swap chain created by dxgi.dll shares the same Present / Resize
    // implementations, and every D3D12 command queue shares ExecuteCommandLists.
    PresentFn        presentPtr        = nullptr;
    Present1Fn       present1Ptr       = nullptr;
    ResizeBuffersFn  resizePtr         = nullptr;
    ResizeBuffers1Fn resize1Ptr        = nullptr;

    {
        HWND const dummyHwnd = createDummyWindow();

        DXGI_SWAP_CHAIN_DESC sd{};
        sd.BufferCount                        = 1;
        sd.BufferDesc.Format                  = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.BufferUsage                        = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.OutputWindow                       = dummyHwnd ? dummyHwnd : g_window;
        sd.SampleDesc.Count                   = 1;
        sd.Windowed                           = TRUE;
        sd.SwapEffect                         = DXGI_SWAP_EFFECT_DISCARD;

        D3D_FEATURE_LEVEL    featureLevel   = D3D_FEATURE_LEVEL_11_0;
        ID3D11Device*        dummyDevice    = nullptr;
        ID3D11DeviceContext* dummyContext   = nullptr;
        IDXGISwapChain*      dummySwapChain = nullptr;

        HRESULT const hr = D3D11CreateDeviceAndSwapChain(
            nullptr,
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,
            0,
            &featureLevel,
            1,
            D3D11_SDK_VERSION,
            &sd,
            &dummySwapChain,
            &dummyDevice,
            nullptr,
            &dummyContext
        );
        if (FAILED(hr) || !dummySwapChain) {
            Logger::log("D3D11CreateDeviceAndSwapChain failed: 0x%08X", static_cast<unsigned int>(hr));
            destroyDummyWindow(dummyHwnd);
            removeWndProcHook();
            return false;
        }

        void** const vtable = *reinterpret_cast<void***>(dummySwapChain);
        presentPtr          = reinterpret_cast<PresentFn>(vtable[8]);
        resizePtr           = reinterpret_cast<ResizeBuffersFn>(vtable[13]);
        present1Ptr         = reinterpret_cast<Present1Fn>(vtable[22]);

        // IDXGISwapChain3::ResizeBuffers1 is vtable slot 39.
        winrt::com_ptr<IDXGISwapChain3> swapChain3{};
        if (SUCCEEDED(dummySwapChain->QueryInterface(IID_PPV_ARGS(swapChain3.put())))) {
            void** const vtable3 = *reinterpret_cast<void***>(swapChain3.get());
            resize1Ptr           = reinterpret_cast<ResizeBuffers1Fn>(vtable3[39]);
        }

        dummySwapChain->Release();
        dummyDevice->Release();
        dummyContext->Release();
        destroyDummyWindow(dummyHwnd);
    }

    {
        winrt::com_ptr<ID3D12Device> dummyDevice{};
        if (SUCCEEDED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(dummyDevice.put())))) {
            D3D12_COMMAND_QUEUE_DESC queueDesc{};
            queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
            winrt::com_ptr<ID3D12CommandQueue> dummyQueue{};
            if (SUCCEEDED(dummyDevice->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(dummyQueue.put())))) {
                void** const vtable12         = *reinterpret_cast<void***>(dummyQueue.get());
                g_targetExecuteCommandLists   = vtable12[10];
                detourExecuteCommandLists     = reinterpret_cast<void*>(&executeCommandListsHook);
                int const result              = ll::memory::hook(
                    g_targetExecuteCommandLists,
                    detourExecuteCommandLists,
                    reinterpret_cast<ll::memory::FuncPtr*>(&g_oExecuteCommandLists),
                    ll::memory::HookPriority::Normal
                );
                if (result != 0) {
                    Logger::log("Failed to hook ExecuteCommandLists (code %d)", result);
                    g_targetExecuteCommandLists = nullptr;
                    detourExecuteCommandLists   = nullptr;
                } else {
                    Logger::log("Hooked ExecuteCommandLists");
                }
            }
        }
    }

    if (!presentPtr) {
        Logger::log("Present address not found");
        removeWndProcHook();
        return false;
    }

    g_targetPresent = reinterpret_cast<void*>(presentPtr);
    detourPresent   = reinterpret_cast<void*>(&presentHook);
    if (ll::memory::hook(
            g_targetPresent,
            detourPresent,
            reinterpret_cast<ll::memory::FuncPtr*>(&g_oPresent),
            ll::memory::HookPriority::Normal
        ) != 0) {
        Logger::log("Failed to hook Present");
        g_targetPresent = nullptr;
        detourPresent   = nullptr;
        unhookAll();
        removeWndProcHook();
        return false;
    }
    Logger::log("Hooked Present");

    if (present1Ptr) {
        g_targetPresent1 = reinterpret_cast<void*>(present1Ptr);
        detourPresent1   = reinterpret_cast<void*>(&present1Hook);
        if (ll::memory::hook(
                g_targetPresent1,
                detourPresent1,
                reinterpret_cast<ll::memory::FuncPtr*>(&g_oPresent1),
                ll::memory::HookPriority::Normal
            ) != 0) {
            Logger::log("Failed to hook Present1");
            g_targetPresent1 = nullptr;
            detourPresent1   = nullptr;
        } else {
            Logger::log("Hooked Present1");
        }
    }

    if (resizePtr) {
        g_targetResizeBuffers = reinterpret_cast<void*>(resizePtr);
        detourResizeBuffers   = reinterpret_cast<void*>(&resizeBuffersHook);
        if (ll::memory::hook(
                g_targetResizeBuffers,
                detourResizeBuffers,
                reinterpret_cast<ll::memory::FuncPtr*>(&g_oResizeBuffers),
                ll::memory::HookPriority::Normal
            ) != 0) {
            Logger::log("Failed to hook ResizeBuffers");
            g_targetResizeBuffers = nullptr;
            detourResizeBuffers   = nullptr;
        } else {
            Logger::log("Hooked ResizeBuffers");
        }
    }

    if (resize1Ptr) {
        g_targetResizeBuffers1 = reinterpret_cast<void*>(resize1Ptr);
        detourResizeBuffers1   = reinterpret_cast<void*>(&resizeBuffers1Hook);
        if (ll::memory::hook(
                g_targetResizeBuffers1,
                detourResizeBuffers1,
                reinterpret_cast<ll::memory::FuncPtr*>(&g_oResizeBuffers1),
                ll::memory::HookPriority::Normal
            ) != 0) {
            Logger::log("Failed to hook ResizeBuffers1");
            g_targetResizeBuffers1 = nullptr;
            detourResizeBuffers1   = nullptr;
        } else {
            Logger::log("Hooked ResizeBuffers1");
        }
    }

    g_initialized = true;
    g_active.store(true, std::memory_order_release);
    Logger::log("Overlay hooks installed");
    return true;
}

void shutdownImGuiHooks() {
    if (!g_initialized) {
        return;
    }

    g_active.store(false, std::memory_order_release);

    // Let an in-flight frame leave our code before restoring the targets.
    for (int i = 0; i < 200 && g_renderInFlight.load(std::memory_order_acquire) > 0; ++i) {
        Sleep(10);
    }

    removeWndProcHook();
    unhookAll();
    resetD3DState();
    g_window      = nullptr;
    g_initialized = false;

    Logger::log("Overlay hooks removed");
}
