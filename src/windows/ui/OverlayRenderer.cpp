// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include "i18n/Translator.h"
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_dx12.h>
#include <imgui_impl_win32.h>

#include "OverlayRenderer.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace ew::win::ui {
namespace {

using Microsoft::WRL::ComPtr;

enum class GraphicsApi { None, DX11, DX12 };

struct FrameContext12 {
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12Resource>         backBuffer;
    D3D12_CPU_DESCRIPTOR_HANDLE    rtvHandle{};
};

std::mutex       gRenderGate;
OverlayCallbacks gCallbacks;
std::atomic<bool> gInstalled{false};
std::atomic<bool> gShuttingDown{false};
std::atomic<bool> gOverlayVisible{false};
std::atomic<bool> gWantCaptureMouse{false};
std::atomic<bool> gWantCaptureKeyboard{false};

// Hook targets & originals
void* gPresentTarget{nullptr};
void* gPresentOriginal{nullptr};
void* gResizeTarget{nullptr};
void* gResizeOriginal{nullptr};
void* gExecTarget{nullptr};
void* gExecOriginal{nullptr};

// Window & ImGui state
HWND        gHwnd{nullptr};
WNDPROC     gOrigWndProc{nullptr};
GraphicsApi gApi{GraphicsApi::None};
bool        gImGuiReady{false};
ImGuiStyle  gBaseStyle{};
float       gCurrentScale{0.0f};
float       gBackBufferW{0.0f};
float       gBackBufferH{0.0f};

// DX11 state
ComPtr<ID3D11Device>           gD3D11Device;
ComPtr<ID3D11DeviceContext>    gD3D11Context;
ComPtr<ID3D11RenderTargetView> gD3D11Rtv;

// DX12 state
ComPtr<ID3D12Device>              gD3D12Device;
ID3D12CommandQueue*               gD3D12Queue{nullptr};
ComPtr<ID3D12DescriptorHeap>      gD3D12RtvHeap;
ComPtr<ID3D12DescriptorHeap>      gD3D12SrvHeap;
ComPtr<ID3D12GraphicsCommandList> gD3D12CmdList;
std::vector<FrameContext12>       gFrames12;
UINT                              gSrvIncrement{0};
UINT                              gSrvNextSlot{0};
std::vector<UINT>                 gSrvFreeSlots;
constexpr UINT                    kSrvHeapSize = 64;

void logMsg(int level, const char* text) {
    if (gCallbacks.onLog) {
        gCallbacks.onLog(level, text);
    }
}

void allocSrv12(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE* outCpu, D3D12_GPU_DESCRIPTOR_HANDLE* outGpu) {
    UINT idx = 0;
    if (!gSrvFreeSlots.empty()) {
        idx = gSrvFreeSlots.back();
        gSrvFreeSlots.pop_back();
    } else if (gSrvNextSlot < kSrvHeapSize) {
        idx = gSrvNextSlot++;
    } else {
        idx = kSrvHeapSize - 1;
    }
    auto cpuStart = gD3D12SrvHeap->GetCPUDescriptorHandleForHeapStart();
    auto gpuStart = gD3D12SrvHeap->GetGPUDescriptorHandleForHeapStart();
    outCpu->ptr   = cpuStart.ptr + static_cast<SIZE_T>(idx) * gSrvIncrement;
    outGpu->ptr   = gpuStart.ptr + static_cast<UINT64>(idx) * gSrvIncrement;
}

void freeSrv12(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE) {
    if (!gD3D12SrvHeap || gSrvIncrement == 0) return;
    auto cpuStart = gD3D12SrvHeap->GetCPUDescriptorHandleForHeapStart();
    if (cpu.ptr >= cpuStart.ptr) {
        UINT idx = static_cast<UINT>((cpu.ptr - cpuStart.ptr) / gSrvIncrement);
        if (idx < kSrvHeapSize) {
            gSrvFreeSlots.push_back(idx);
        }
    }
}

float computeUiScale(HWND hwnd) {
    float dpiScale = hwnd ? ImGui_ImplWin32_GetDpiScaleForHwnd(hwnd) : 1.0f;
    if (dpiScale < 1.0f) dpiScale = 1.0f;

    float w = gBackBufferW;
    float h = gBackBufferH;
    if ((w <= 0.0f || h <= 0.0f) && hwnd) {
        RECT rc{};
        if (GetClientRect(hwnd, &rc)) {
            w = static_cast<float>(rc.right - rc.left);
            h = static_cast<float>(rc.bottom - rc.top);
        }
    }
    // Industry-standard Reference Resolution (1920x1080) Shortest-Side Rule:
    // keeps identical visual proportion across 1080p, 2K, 4K, and ultrawide monitors.
    float viewportScale = 1.0f;
    if (w > 0.0f && h > 0.0f) {
        viewportScale = std::min(w / 1920.0f, h / 1080.0f);
    }
    const float raw       = std::clamp(std::max(dpiScale, viewportScale), 1.0f, 3.0f);
    const float quantized = std::round(raw * 4.0f) * 0.25f;
    return std::clamp(quantized, 1.0f, 3.0f);
}

void syncDpiScale(HWND hwnd) {
    const float targetScale = computeUiScale(hwnd);
    if (std::fabs(targetScale - gCurrentScale) < 0.01f) {
        return;
    }
    ImGuiStyle& style   = ImGui::GetStyle();
    style               = gBaseStyle;
    style.ScaleAllSizes(targetScale);
    style.FontScaleDpi  = targetScale;
    gCurrentScale       = targetScale;
}

LRESULT CALLBACK overlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (gImGuiReady && !gShuttingDown.load(std::memory_order_acquire) &&
        gOverlayVisible.load(std::memory_order_acquire)) {
        ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam);
        const bool isMouseUp =
            msg == WM_LBUTTONUP || msg == WM_RBUTTONUP || msg == WM_MBUTTONUP || msg == WM_XBUTTONUP;
        const bool isPointerMsg = (msg >= 0x0245 && msg <= 0x0257);  // WM_POINTERUPDATE..WM_POINTERWHEEL
        const bool isMouseMsg =
            ((msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || msg == WM_SETCURSOR ||
             msg == WM_INPUT || isPointerMsg) && !isMouseUp;
        const bool isKeyMsg =
            (msg >= WM_KEYFIRST && msg <= WM_KEYLAST) || msg == WM_CHAR;
        if (isMouseMsg && gWantCaptureMouse.load(std::memory_order_relaxed)) {
            return TRUE;
        }
        if (isKeyMsg && gWantCaptureKeyboard.load(std::memory_order_relaxed)) {
            return TRUE;
        }
    }
    return CallWindowProcW(gOrigWndProc, hwnd, msg, wParam, lParam);
}

void applyStyleAndFonts() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style         = ImGui::GetStyle();
    style.WindowRounding      = 10.0f;
    style.FrameRounding       = 6.0f;
    style.GrabRounding        = 5.0f;
    style.TabRounding         = 6.0f;
    style.WindowBorderSize    = 1.0f;
    style.FrameBorderSize     = 1.0f;
    style.WindowPadding       = ImVec2(20.0f, 16.0f);
    style.FramePadding        = ImVec2(14.0f, 9.0f);
    style.ItemSpacing         = ImVec2(12.0f, 10.0f);

    auto& colors                     = style.Colors;
    colors[ImGuiCol_WindowBg]        = ImVec4(0.11f, 0.12f, 0.14f, 0.94f);
    colors[ImGuiCol_TitleBg]         = ImVec4(0.08f, 0.09f, 0.11f, 0.96f);
    colors[ImGuiCol_TitleBgActive]   = ImVec4(0.10f, 0.12f, 0.15f, 0.98f);
    colors[ImGuiCol_Border]          = ImVec4(0.28f, 0.31f, 0.36f, 0.70f);
    colors[ImGuiCol_Button]          = ImVec4(0.20f, 0.23f, 0.28f, 1.00f);
    colors[ImGuiCol_ButtonHovered]   = ImVec4(0.26f, 0.32f, 0.40f, 1.00f);
    colors[ImGuiCol_ButtonActive]    = ImVec4(0.18f, 0.46f, 0.76f, 1.00f);
    colors[ImGuiCol_Tab]             = ImVec4(0.14f, 0.16f, 0.19f, 1.00f);
    colors[ImGuiCol_TabHovered]      = ImVec4(0.24f, 0.45f, 0.70f, 0.85f);
    colors[ImGuiCol_TabSelected]     = ImVec4(0.20f, 0.48f, 0.78f, 1.00f);
    colors[ImGuiCol_CheckMark]       = ImVec4(0.32f, 0.75f, 0.48f, 1.00f);
    colors[ImGuiCol_PlotHistogram]   = ImVec4(0.25f, 0.58f, 0.92f, 1.00f);

    ImGuiIO& io    = ImGui::GetIO();
    io.IniFilename = nullptr;  // Do not write imgui.ini into game directory.

    gBaseStyle    = style;
    gCurrentScale = 0.0f;

    static ImVector<ImWchar> glyphs;
    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(io.Fonts->GetGlyphRangesDefault());
    builder.AddText("\xE2\x97\x8F\xE2\x86\x91");  // ● ↑
    ew::i18n::visit([](const char*, const char* value, void* context) {
        static_cast<ImFontGlyphRangesBuilder*>(context)->AddText(value);
    }, &builder, true);
    builder.BuildRanges(&glyphs);
    const char* fontCandidates[] = {
        "C:\\Windows\\Fonts\\msyh.ttc",
        "C:\\Windows\\Fonts\\msyh.ttf",
        "C:\\Windows\\Fonts\\simhei.ttf",
    };
    constexpr float kBaseFontSize = 32.0f;
    bool primaryLoaded = false;
    for (const char* path : fontCandidates) {
        if (std::filesystem::is_regular_file(path)) {
            if (io.Fonts->AddFontFromFileTTF(path, kBaseFontSize, nullptr, glyphs.Data)) {
                primaryLoaded = true;
                break;
            }
        }
    }
    if (primaryLoaded) {
        // Merge fallback fonts for Japanese kana and Cyrillic if present on Windows.
        const char* fallbackFonts[] = {
            "C:\\Windows\\Fonts\\meiryo.ttc",
            "C:\\Windows\\Fonts\\segoeui.ttf",
        };
        for (const char* path : fallbackFonts) {
            if (std::filesystem::is_regular_file(path)) {
                ImFontConfig cfg;
                cfg.MergeMode = true;
                io.Fonts->AddFontFromFileTTF(path, kBaseFontSize, &cfg, glyphs.Data);
            }
        }
        return;
    }
    io.Fonts->AddFontDefault();
}

void releaseRenderTargets11() { gD3D11Rtv.Reset(); }

void createRenderTargets11(IDXGISwapChain* swapChain) {
    ComPtr<ID3D11Texture2D> backBuffer;
    if (SUCCEEDED(swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer))) && backBuffer) {
        D3D11_TEXTURE2D_DESC td{};
        backBuffer->GetDesc(&td);
        gBackBufferW = static_cast<float>(td.Width);
        gBackBufferH = static_cast<float>(td.Height);
        gD3D11Device->CreateRenderTargetView(backBuffer.Get(), nullptr, &gD3D11Rtv);
    }
}

void releaseRenderTargets12() {
    for (auto& f : gFrames12) {
        f.backBuffer.Reset();
    }
    gFrames12.clear();
    gD3D12RtvHeap.Reset();
}

bool createRenderTargets12(IDXGISwapChain* swapChain) {
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(swapChain->GetDesc(&desc)) || desc.BufferCount == 0) return false;
    gBackBufferW = static_cast<float>(desc.BufferDesc.Width);
    gBackBufferH = static_cast<float>(desc.BufferDesc.Height);

    D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{};
    rtvDesc.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvDesc.NumDescriptors = desc.BufferCount;
    rtvDesc.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    if (FAILED(gD3D12Device->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(&gD3D12RtvHeap)))) {
        return false;
    }

    const UINT rtvStep = gD3D12Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    auto       rtvCpu  = gD3D12RtvHeap->GetCPUDescriptorHandleForHeapStart();

    gFrames12.resize(desc.BufferCount);
    for (UINT i = 0; i < desc.BufferCount; ++i) {
        if (FAILED(gD3D12Device->CreateCommandAllocator(
                D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&gFrames12[i].allocator)))) {
            releaseRenderTargets12();
            return false;
        }
        if (FAILED(swapChain->GetBuffer(i, IID_PPV_ARGS(&gFrames12[i].backBuffer)))) {
            releaseRenderTargets12();
            return false;
        }
        gFrames12[i].rtvHandle = rtvCpu;
        gD3D12Device->CreateRenderTargetView(gFrames12[i].backBuffer.Get(), nullptr, rtvCpu);
        rtvCpu.ptr += rtvStep;
    }
    return true;
}

bool initBackend(IDXGISwapChain* swapChain) {
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(swapChain->GetDesc(&desc)) || !desc.OutputWindow) return false;

    // Try DX12 first (default on MC Bedrock 1.26 Windows)
    ComPtr<ID3D12Device> dev12;
    if (SUCCEEDED(swapChain->GetDevice(IID_PPV_ARGS(&dev12))) && dev12) {
        if (!gD3D12Queue) {
            return false;  // Wait until ExecuteCommandLists captures the direct queue.
        }
        gD3D12Device = dev12;
        if (!createRenderTargets12(swapChain)) return false;

        D3D12_DESCRIPTOR_HEAP_DESC srvDesc{};
        srvDesc.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        srvDesc.NumDescriptors = kSrvHeapSize;
        srvDesc.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (FAILED(gD3D12Device->CreateDescriptorHeap(&srvDesc, IID_PPV_ARGS(&gD3D12SrvHeap)))) {
            releaseRenderTargets12();
            return false;
        }
        gSrvIncrement = gD3D12Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        gSrvNextSlot  = 0;
        gSrvFreeSlots.clear();

        if (FAILED(gD3D12Device->CreateCommandList(
                0, D3D12_COMMAND_LIST_TYPE_DIRECT, gFrames12[0].allocator.Get(), nullptr, IID_PPV_ARGS(&gD3D12CmdList)))) {
            gD3D12SrvHeap.Reset();
            releaseRenderTargets12();
            return false;
        }
        gD3D12CmdList->Close();

        gHwnd        = desc.OutputWindow;
        gOrigWndProc = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(gHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&overlayWndProc)));

        ImGui::CreateContext();
        applyStyleAndFonts();
        ImGui_ImplWin32_Init(gHwnd);

        ImGui_ImplDX12_InitInfo initInfo{};
        initInfo.Device            = gD3D12Device.Get();
        initInfo.CommandQueue      = gD3D12Queue;
        initInfo.NumFramesInFlight = static_cast<int>(gFrames12.size());
        initInfo.RTVFormat         = desc.BufferDesc.Format;
        initInfo.DSVFormat         = DXGI_FORMAT_UNKNOWN;
        initInfo.SrvDescriptorHeap = gD3D12SrvHeap.Get();
        initInfo.SrvDescriptorAllocFn = &allocSrv12;
        initInfo.SrvDescriptorFreeFn  = &freeSrv12;
        if (!ImGui_ImplDX12_Init(&initInfo)) {
            ImGui_ImplWin32_Shutdown();
            ImGui::DestroyContext();
            SetWindowLongPtrW(gHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(gOrigWndProc));
            gOrigWndProc = nullptr;
            gD3D12CmdList.Reset();
            gD3D12SrvHeap.Reset();
            releaseRenderTargets12();
            return false;
        }

        gApi        = GraphicsApi::DX12;
        gImGuiReady = true;
        logMsg(4, "ImGui overlay initialized (DX12)");
        return true;
    }

    // Fallback: DX11
    ComPtr<ID3D11Device> dev11;
    if (SUCCEEDED(swapChain->GetDevice(IID_PPV_ARGS(&dev11))) && dev11) {
        gD3D11Device = dev11;
        gD3D11Device->GetImmediateContext(&gD3D11Context);
        createRenderTargets11(swapChain);
        if (!gD3D11Rtv) return false;

        gHwnd        = desc.OutputWindow;
        gOrigWndProc = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(gHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&overlayWndProc)));

        ImGui::CreateContext();
        applyStyleAndFonts();
        ImGui_ImplWin32_Init(gHwnd);
        ImGui_ImplDX11_Init(gD3D11Device.Get(), gD3D11Context.Get());

        gApi        = GraphicsApi::DX11;
        gImGuiReady = true;
        logMsg(4, "ImGui overlay initialized (DX11)");
        return true;
    }

    return false;
}

void shutdownBackend() {
    if (gImGuiReady) {
        if (gApi == GraphicsApi::DX12) {
            ImGui_ImplDX12_Shutdown();
        } else if (gApi == GraphicsApi::DX11) {
            ImGui_ImplDX11_Shutdown();
        }
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        gImGuiReady = false;
    }
    if (gHwnd && gOrigWndProc) {
        SetWindowLongPtrW(gHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(gOrigWndProc));
        gOrigWndProc = nullptr;
        gHwnd        = nullptr;
    }
    releaseRenderTargets11();
    gD3D11Context.Reset();
    gD3D11Device.Reset();

    gD3D12CmdList.Reset();
    gD3D12SrvHeap.Reset();
    gSrvFreeSlots.clear();
    gSrvNextSlot  = 0;
    gCurrentScale = 0.0f;
    releaseRenderTargets12();
    gD3D12Device.Reset();
    gD3D12Queue = nullptr;
    gApi        = GraphicsApi::None;
    gWantCaptureMouse.store(false, std::memory_order_relaxed);
    gWantCaptureKeyboard.store(false, std::memory_order_relaxed);
}

void STDMETHODCALLTYPE detourExecuteCommandLists(
    ID3D12CommandQueue*        queue,
    UINT                       numCommandLists,
    ID3D12CommandList* const*  ppCommandLists
) {
    if (!gD3D12Queue && queue && queue->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
        gD3D12Queue = queue;
    }
    reinterpret_cast<decltype(&detourExecuteCommandLists)>(gExecOriginal)(queue, numCommandLists, ppCommandLists);
}

HRESULT STDMETHODCALLTYPE detourResizeBuffers(
    IDXGISwapChain* swapChain,
    UINT            bufferCount,
    UINT            width,
    UINT            height,
    DXGI_FORMAT     newFormat,
    UINT            swapChainFlags
) {
    {
        std::lock_guard lock(gRenderGate);
        if (gImGuiReady) {
            if (gApi == GraphicsApi::DX11) {
                releaseRenderTargets11();
            } else if (gApi == GraphicsApi::DX12) {
                releaseRenderTargets12();
            }
        }
    }
    return reinterpret_cast<decltype(&detourResizeBuffers)>(gResizeOriginal)(
        swapChain, bufferCount, width, height, newFormat, swapChainFlags);
}

HRESULT STDMETHODCALLTYPE detourPresent(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags) {
    auto orig = reinterpret_cast<decltype(&detourPresent)>(gPresentOriginal);
    if (gShuttingDown.load(std::memory_order_acquire)) {
        return orig(swapChain, syncInterval, flags);
    }

    const bool visible = gCallbacks.shouldRender && gCallbacks.shouldRender();
    gOverlayVisible.store(visible, std::memory_order_release);
    if (!visible) {
        gWantCaptureMouse.store(false, std::memory_order_relaxed);
        gWantCaptureKeyboard.store(false, std::memory_order_relaxed);
        return orig(swapChain, syncInterval, flags);
    }

    std::lock_guard lock(gRenderGate);
    if (!gImGuiReady && !initBackend(swapChain)) {
        return orig(swapChain, syncInterval, flags);
    }

    if (gApi == GraphicsApi::DX11) {
        if (!gD3D11Rtv) {
            createRenderTargets11(swapChain);
            if (!gD3D11Rtv) return orig(swapChain, syncInterval, flags);
        }
        syncDpiScale(gHwnd);
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        if (gCallbacks.onRender) gCallbacks.onRender();
        ImGui::Render();

        ImGuiIO& io = ImGui::GetIO();
        gWantCaptureMouse.store(io.WantCaptureMouse, std::memory_order_relaxed);
        gWantCaptureKeyboard.store(io.WantCaptureKeyboard, std::memory_order_relaxed);

        ID3D11RenderTargetView* rtv = gD3D11Rtv.Get();
        gD3D11Context->OMSetRenderTargets(1, &rtv, nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    } else if (gApi == GraphicsApi::DX12 && gD3D12Queue) {
        if (gFrames12.empty() && !createRenderTargets12(swapChain)) {
            return orig(swapChain, syncInterval, flags);
        }
        ComPtr<IDXGISwapChain3> sc3;
        if (FAILED(swapChain->QueryInterface(IID_PPV_ARGS(&sc3))) || !sc3) {
            return orig(swapChain, syncInterval, flags);
        }
        const UINT backIdx = sc3->GetCurrentBackBufferIndex();
        if (backIdx >= gFrames12.size()) {
            return orig(swapChain, syncInterval, flags);
        }

        syncDpiScale(gHwnd);
        ImGui_ImplDX12_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        if (gCallbacks.onRender) gCallbacks.onRender();
        ImGui::Render();

        ImGuiIO& io = ImGui::GetIO();
        gWantCaptureMouse.store(io.WantCaptureMouse, std::memory_order_relaxed);
        gWantCaptureKeyboard.store(io.WantCaptureKeyboard, std::memory_order_relaxed);

        auto& frame = gFrames12[backIdx];
        frame.allocator->Reset();
        gD3D12CmdList->Reset(frame.allocator.Get(), nullptr);

        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource   = frame.backBuffer.Get();
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
        barrier.Transition.StateAfter  = D3D12_RESOURCE_STATE_RENDER_TARGET;
        gD3D12CmdList->ResourceBarrier(1, &barrier);

        gD3D12CmdList->OMSetRenderTargets(1, &frame.rtvHandle, FALSE, nullptr);
        ID3D12DescriptorHeap* heaps[] = {gD3D12SrvHeap.Get()};
        gD3D12CmdList->SetDescriptorHeaps(1, heaps);
        ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), gD3D12CmdList.Get());

        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        barrier.Transition.StateAfter  = D3D12_RESOURCE_STATE_PRESENT;
        gD3D12CmdList->ResourceBarrier(1, &barrier);
        gD3D12CmdList->Close();

        ID3D12CommandList* cmdLists[] = {gD3D12CmdList.Get()};
        reinterpret_cast<decltype(&detourExecuteCommandLists)>(gExecOriginal)(gD3D12Queue, 1, cmdLists);
    }

    return orig(swapChain, syncInterval, flags);
}

bool resolveDxgiVtables(void*& outPresent, void*& outResize, void*& outExec12) {
    outPresent = nullptr;
    outResize  = nullptr;
    outExec12  = nullptr;

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = DefWindowProcW;
    wc.hInstance     = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"EWOverlayDummyWndClass";
    RegisterClassExW(&wc);

    HWND dummy = CreateWindowExW(
        0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);
    if (!dummy) {
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return false;
    }

    auto cleanupWnd = [&]() {
        DestroyWindow(dummy);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
    };

    // Try DX12 dummy creation first to get Present, ResizeBuffers, AND ExecuteCommandLists
    ComPtr<IDXGIFactory4> factory;
    ComPtr<ID3D12Device>  dev12;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev12)))) {
        D3D12_COMMAND_QUEUE_DESC qdesc{};
        qdesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        ComPtr<ID3D12CommandQueue> queue;
        if (SUCCEEDED(dev12->CreateCommandQueue(&qdesc, IID_PPV_ARGS(&queue)))) {
            DXGI_SWAP_CHAIN_DESC1 scDesc{};
            scDesc.BufferCount      = 2;
            scDesc.Width            = 100;
            scDesc.Height           = 100;
            scDesc.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
            scDesc.BufferUsage      = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            scDesc.SwapEffect       = DXGI_SWAP_EFFECT_FLIP_DISCARD;
            scDesc.SampleDesc.Count = 1;

            ComPtr<IDXGISwapChain1> sc1;
            if (SUCCEEDED(factory->CreateSwapChainForHwnd(queue.Get(), dummy, &scDesc, nullptr, nullptr, &sc1))) {
                void** scVt = *reinterpret_cast<void***>(sc1.Get());
                void** qVt  = *reinterpret_cast<void***>(queue.Get());
                outPresent  = scVt[8];
                outResize   = scVt[13];
                outExec12   = qVt[10];
                cleanupWnd();
                return true;
            }
        }
    }

    // Fallback: DX11 dummy swapchain
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount       = 1;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage       = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow      = dummy;
    sd.SampleDesc.Count  = 1;
    sd.Windowed          = TRUE;
    sd.SwapEffect        = DXGI_SWAP_EFFECT_DISCARD;

    ComPtr<IDXGISwapChain>      sc;
    ComPtr<ID3D11Device>        dev11;
    ComPtr<ID3D11DeviceContext> ctx11;
    D3D_FEATURE_LEVEL           fl{};
    if (SUCCEEDED(D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &sd, &sc, &dev11, &fl, &ctx11))) {
        void** scVt = *reinterpret_cast<void***>(sc.Get());
        outPresent  = scVt[8];
        outResize   = scVt[13];
        cleanupWnd();
        return true;
    }

    cleanupWnd();
    return false;
}

}  // namespace

bool OverlayRenderer::install(OverlayCallbacks callbacks) {
    std::lock_guard lock(gRenderGate);
    if (gInstalled.load(std::memory_order_acquire)) return true;

    gCallbacks    = std::move(callbacks);
    gShuttingDown = false;

    void* presentFn = nullptr;
    void* resizeFn  = nullptr;
    void* execFn    = nullptr;
    if (!resolveDxgiVtables(presentFn, resizeFn, execFn) || !presentFn || !resizeFn) {
        logMsg(5, "Failed to resolve DXGI vtables; Main Menu overlay disabled");
        return false;
    }

    if (!gCallbacks.hookFn || !gCallbacks.unhookFn) {
        logMsg(5, "OverlayRenderer missing hook/unhook callbacks");
        return false;
    }

    if (execFn) {
        if (gCallbacks.hookFn(execFn, reinterpret_cast<void*>(&detourExecuteCommandLists), &gExecOriginal)) {
            gExecTarget = execFn;
        }
    }
    if (!gCallbacks.hookFn(resizeFn, reinterpret_cast<void*>(&detourResizeBuffers), &gResizeOriginal)) {
        if (gExecTarget) {
            gCallbacks.unhookFn(gExecTarget, reinterpret_cast<void*>(&detourExecuteCommandLists));
            gExecTarget = nullptr;
        }
        logMsg(5, "Failed to hook IDXGISwapChain::ResizeBuffers");
        return false;
    }
    gResizeTarget = resizeFn;

    if (!gCallbacks.hookFn(presentFn, reinterpret_cast<void*>(&detourPresent), &gPresentOriginal)) {
        gCallbacks.unhookFn(gResizeTarget, reinterpret_cast<void*>(&detourResizeBuffers));
        gResizeTarget = nullptr;
        if (gExecTarget) {
            gCallbacks.unhookFn(gExecTarget, reinterpret_cast<void*>(&detourExecuteCommandLists));
            gExecTarget = nullptr;
        }
        logMsg(5, "Failed to hook IDXGISwapChain::Present");
        return false;
    }
    gPresentTarget = presentFn;
    gInstalled.store(true, std::memory_order_release);
    logMsg(4, "DXGI Present overlay hooks installed");
    return true;
}

void OverlayRenderer::uninstall() {
    gShuttingDown.store(true, std::memory_order_release);
    std::lock_guard lock(gRenderGate);
    if (!gInstalled.load(std::memory_order_acquire)) return;

    if (gPresentTarget && gCallbacks.unhookFn) {
        gCallbacks.unhookFn(gPresentTarget, reinterpret_cast<void*>(&detourPresent));
        gPresentTarget   = nullptr;
        gPresentOriginal = nullptr;
    }
    if (gResizeTarget && gCallbacks.unhookFn) {
        gCallbacks.unhookFn(gResizeTarget, reinterpret_cast<void*>(&detourResizeBuffers));
        gResizeTarget   = nullptr;
        gResizeOriginal = nullptr;
    }
    if (gExecTarget && gCallbacks.unhookFn) {
        gCallbacks.unhookFn(gExecTarget, reinterpret_cast<void*>(&detourExecuteCommandLists));
        gExecTarget   = nullptr;
        gExecOriginal = nullptr;
    }
    shutdownBackend();
    gCallbacks = {};
    gInstalled.store(false, std::memory_order_release);
    gOverlayVisible.store(false, std::memory_order_release);
    gWantCaptureMouse.store(false, std::memory_order_relaxed);
    gWantCaptureKeyboard.store(false, std::memory_order_relaxed);
}

bool OverlayRenderer::wantsCaptureMouse() {
    return gInstalled.load(std::memory_order_acquire) &&
           !gShuttingDown.load(std::memory_order_acquire) &&
           gOverlayVisible.load(std::memory_order_acquire) &&
           gWantCaptureMouse.load(std::memory_order_relaxed);
}

bool OverlayRenderer::wantsCaptureKeyboard() {
    return gInstalled.load(std::memory_order_acquire) &&
           !gShuttingDown.load(std::memory_order_acquire) &&
           gOverlayVisible.load(std::memory_order_acquire) &&
           gWantCaptureKeyboard.load(std::memory_order_relaxed);
}

}  // namespace ew::win::ui
