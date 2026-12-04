// This code is based on MCBE-DLL-Menu by h-arvs
// Source: https://github.com/h-arvs/MCBE-DLL-Menu
// Licensed under CC BY 4.0: https://creativecommons.org/licenses/by/4.0/
// Changes were made.

#include <windows.h>
#include <wrl/client.h>

#include "MinHook.h"
#include "api/memory/HookAPI.hpp"
#include "kiero.hpp"
#include <winrt/base.h>
#include <safetyhook.hpp>
using Microsoft::WRL::ComPtr;

#include <atomic>
#include <cstdio>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_5.h>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "backends/imgui_impl_dx12.h"
#include "backends/imgui_impl_win32.h"
#include <imgui_impl_dx11.h>

#include "ImGuiHooks.h"
#include "gui/GUI.h"
#include "gui/HardwareInfo.h"
#include <d3d11on12.h>

HWND window{};
bool uninject = false;

winrt::com_ptr<ID3D11Device> g_d3d11Device{};
winrt::com_ptr<ID3D11On12Device> g_d3d11on12Device{};
winrt::com_ptr<ID3D11DeviceContext> g_d3d11DeviceContext{};
winrt::com_ptr<ID3D12CommandQueue> g_d3d12CommandQueue{};

struct BufferData {
    winrt::com_ptr<ID3D12Resource> native;
    winrt::com_ptr<ID3D11Resource> wrapped;
};

static std::vector<BufferData> wrappedBuffers;

safetyhook::InlineHook presentHookImpl{};
safetyhook::InlineHook present1HookImpl{};

void resetD3DState() {
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    wrappedBuffers.clear();
    g_d3d11DeviceContext = nullptr;
    g_d3d11on12Device = nullptr;
    g_d3d11Device = nullptr;
}

void renderImGui(IDXGISwapChain3 *pSwapChain) {
    if (!g_d3d11Device) {
        winrt::com_ptr<ID3D12Device> d3d12Device{};
        if (SUCCEEDED(pSwapChain->GetDevice(IID_PPV_ARGS(d3d12Device.put())))) {
            LUID luid = d3d12Device->GetAdapterLuid();
            setCurrentAdapterLuid(luid);

            UINT deviceFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;

            auto commandQueue = g_d3d12CommandQueue.get();

            if (!commandQueue) {
                return;
            }

            // The swap chain device and the captured command queue must belong
            // to the same D3D12 device, otherwise D3D11On12CreateDevice fails.
            winrt::com_ptr<ID3D12Device> queueDevice{};
            if (SUCCEEDED(commandQueue->GetDevice(IID_PPV_ARGS(queueDevice.put())))) {
                d3d12Device = queueDevice;
            }

            Logger::log("D3D11On12CreateDevice: device=%p queue=%p", d3d12Device.get(), commandQueue);

            HRESULT hr = D3D11On12CreateDevice(d3d12Device.get(), deviceFlags, nullptr, 0,
                                               reinterpret_cast<IUnknown *const *>(&commandQueue), 1, 0,
                                               g_d3d11Device.put(), g_d3d11DeviceContext.put(), nullptr);
            if (FAILED(hr)) {
                Logger::log("D3D11On12CreateDevice failed: 0x%08X", static_cast<unsigned int>(hr));
                return;
            }

            g_d3d11on12Device = g_d3d11Device.as<ID3D11On12Device>();

            Logger::log("Initialized d3d11on12");
        } else if (SUCCEEDED(pSwapChain->GetDevice(IID_PPV_ARGS(g_d3d11Device.put())))) {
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
            return;
        }

        initializeImGui(false);
        if (!ImGui_ImplDX11_Init(g_d3d11Device.get(), g_d3d11DeviceContext.get()) || !ImGui_ImplWin32_Init(window)) {
            Logger::log("Failed to initialize ImGui backends");
            return;
        }
        Logger::log("Initialized ImGui");
    }

    winrt::com_ptr<ID3D11Resource> backBuffer{};
    bool wrappedResourceAcquired = false;

    try {
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();

        updateImGui();

        ImGui::Render();

        if (g_d3d11on12Device) {
            DXGI_SWAP_CHAIN_DESC desc;
            winrt::check_hresult(pSwapChain->GetDesc(&desc));
            UINT buffer_count = desc.BufferCount;
            if (buffer_count != wrappedBuffers.size()) {
                wrappedBuffers.clear();
                wrappedBuffers.resize(buffer_count);
                for (UINT i = 0; i < buffer_count; i++) {
                    auto &bufferData = wrappedBuffers.at(i);

                    winrt::check_hresult(pSwapChain->GetBuffer(i, IID_PPV_ARGS(bufferData.native.put())));

                    D3D11_RESOURCE_FLAGS resourceFlags{};
                    resourceFlags.BindFlags = D3D11_BIND_RENDER_TARGET;
                    winrt::check_hresult(g_d3d11on12Device->CreateWrappedResource(
                            bufferData.native.get(), &resourceFlags, D3D12_RESOURCE_STATE_RENDER_TARGET,
                            D3D12_RESOURCE_STATE_PRESENT, IID_PPV_ARGS(bufferData.wrapped.put())));
                }
                Logger::log("Wrapped resources");
            }

            backBuffer.copy_from(wrappedBuffers[pSwapChain->GetCurrentBackBufferIndex()].wrapped.get());
            auto backBufferPtr = backBuffer.get();
            g_d3d11on12Device->AcquireWrappedResources(&backBufferPtr, 1);
            wrappedResourceAcquired = true;
        } else {
            pSwapChain->GetBuffer(0, IID_PPV_ARGS(backBuffer.put()));
        }

        winrt::com_ptr<ID3D11RenderTargetView> g_mainRenderTargetView{};
        winrt::check_hresult(
                g_d3d11Device->CreateRenderTargetView(backBuffer.get(), nullptr, g_mainRenderTargetView.put()));

        auto renderTargetView = g_mainRenderTargetView.get();
        g_d3d11DeviceContext->OMSetRenderTargets(1, &renderTargetView, nullptr);

        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        if (g_d3d11on12Device) {
            auto backBufferPtr = backBuffer.get();
            g_d3d11on12Device->ReleaseWrappedResources(&backBufferPtr, 1);
            wrappedResourceAcquired = false;
        }

        g_d3d11DeviceContext->Flush();
    } catch (const winrt::hresult_error &e) {
        Logger::log("D3D error in presentHook: 0x%08X", static_cast<unsigned int>(e.code()));
        if (wrappedResourceAcquired && g_d3d11on12Device && backBuffer) {
            auto backBufferPtr = backBuffer.get();
            g_d3d11on12Device->ReleaseWrappedResources(&backBufferPtr, 1);
            g_d3d11DeviceContext->Flush();
        }
        resetD3DState();
    }
}

HRESULT presentHook(IDXGISwapChain3 *pSwapChain, UINT SyncInterval, UINT Flags) {
    renderImGui(pSwapChain);
    return presentHookImpl.call<HRESULT>(pSwapChain, SyncInterval, Flags);
}

HRESULT present1Hook(IDXGISwapChain3 *pSwapChain, UINT SyncInterval, UINT PresentFlags, const DXGI_PRESENT_PARAMETERS *pPresentParameters) {
    renderImGui(pSwapChain);
    return present1HookImpl.call<HRESULT>(pSwapChain, SyncInterval, PresentFlags, pPresentParameters);
}

safetyhook::InlineHook executeCommandListsHookImpl{};

void executeCommandListsHook(ID3D12CommandQueue *queue, UINT NumCommandLists,
                             ID3D12CommandList *const *ppCommandLists) {

    if (!g_d3d12CommandQueue && queue) {
        D3D12_COMMAND_QUEUE_DESC desc = queue->GetDesc();
        Logger::log("ExecuteCommandLists queue=%p type=%d", queue, static_cast<int>(desc.Type));
        // D3D11On12CreateDevice only accepts a DIRECT queue.
        if (desc.Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
            g_d3d12CommandQueue.copy_from(queue);
            Logger::log("Got Command Queue (DIRECT)");
        }
    }

    return executeCommandListsHookImpl.call<void>(queue, NumCommandLists, ppCommandLists);
};

safetyhook::InlineHook resizeBuffers1HookImpl{};
HRESULT resizeBuffers1Hook(IDXGISwapChain *swapChain, UINT bufferCount, UINT width, UINT height, DXGI_FORMAT newFormat,
                           UINT swapChainFlags, const UINT *pCreationNodeMask, IUnknown *ppPresentQueue) {

    if (g_d3d11DeviceContext) {
        if (g_d3d11on12Device) {
            wrappedBuffers.resize(0);
        }

        g_d3d11DeviceContext->Flush();
    }

    return resizeBuffers1HookImpl.call<HRESULT>(swapChain, bufferCount, width, height, newFormat, swapChainFlags,
                                                pCreationNodeMask, ppPresentQueue);
}

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

LONG_PTR wndProcO;
LRESULT wndProcHook(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {

    if (ImGui_ImplWin32_WndProcHandler(hWnd, uMsg, wParam, lParam))
        return true;

    return CallWindowProc(reinterpret_cast<WNDPROC>(wndProcO), hWnd, uMsg, wParam, lParam);
};

DeclareHook(Mouse,void, void *a1, void *a2, void *a3, void *a4) {
  if (ImGui::GetCurrentContext()) {
    ImGuiIO &io = ImGui::GetIO();
    if (io.WantCaptureMouse) {
      return;
    }
  }
  return original(a1, a2, a3, a4);
}

void initImGuiHooks() {
    window = FindWindowA("Bedrock", "Minecraft");

    if (!window) {
        Logger::log("Failed to get window");
    }

    wndProcO = SetWindowLongPtrA(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&wndProcHook));
    Logger::log("Hooked WndProc");

    if (kiero::init(kiero::RenderType::Auto) == kiero::Status::Success) {
        auto renderType = kiero::getRenderType();

        if (renderType == kiero::RenderType::D3D12) {
            Logger::log("D3D12 Detected");

            executeCommandListsHookImpl = safetyhook::create_inline(
                    kiero::getMethod<&ID3D12CommandQueue::ExecuteCommandLists>(), &executeCommandListsHook);

            Logger::log("Hooked executeCommandLists");

            resizeBuffers1HookImpl = safetyhook::create_inline(kiero::getMethod<&IDXGISwapChain3::ResizeBuffers1>(),
                                                               &resizeBuffers1Hook);
            Logger::log("Hooked resizeBuffers1");
        } else {
            Logger::log("D3D11 Detected");
        }

        auto presentAddr = reinterpret_cast<void*>(kiero::getMethod<&IDXGISwapChain::Present>());
        auto present1Addr = reinterpret_cast<void*>(kiero::getMethod<&IDXGISwapChain1::Present1>());
        Logger::log("Present: %p  Present1: %p", presentAddr, present1Addr);

        if (presentAddr) {
            presentHookImpl = safetyhook::create_inline(presentAddr, &presentHook);
            Logger::log("Hooked present");
        }
        if (present1Addr) {
            present1HookImpl = safetyhook::create_inline(present1Addr, &present1Hook);
            Logger::log("Hooked present1");
        }
    } else {
        Logger::log("Failed to initialize Kiero");
    }

    TrySigHook(Mouse,
        // 1.26.30
        "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC ? ? ? ? 48 8D AC 24 ? ? ? ? 44 0F 29 BD ? ? ? ? 44 0F 29 B5 ? ? ? ? 44 0F 29 AD ? ? ? ? 44 0F 29 A5 ? ? ? ? 44 0F 29 9D ? ? ? ? 44 0F 29 95 ? ? ? ? 44 0F 29 8D ? ? ? ? 44 0F 29 85 ? ? ? ? 0F 29 BD ? ? ? ? 0F 29 B5 ? ? ? ? 48 C7 85 ? ? ? ? ? ? ? ? 48 89 CE 8B 05",
        // 1.26.20
        "55 41 57 41 56 41 55 41 54 56 57 53 48 83 EC ? 48 8D 6C 24 ? 48 C7 45 ? ? ? ? ? 44 89 CE 4C 89 C3 49 89 D6",
        // 1.26.10
        "4C 8B DC 53 55 56 57 41 54 41 56 41 57 48 81 EC ? ? ? ? 45 0F B7 E1",
        // 1.21.130
        "4C 8B ? 49 89 ? ? 49 89 ? ? 56 57 41 ? 48 81 EC ? ? ? ? 41 0F ? ? 45 0F"
    );
}