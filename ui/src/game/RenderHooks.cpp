#include <F4SE/F4SE.h>
#include <RE/Fallout.h>

#include "game/RenderHooks.h"
#include "game/GameState.h"
#include "game/Host.h"
#include "client/D3D11State.h"
#include "perf/PerfHost.h"

#include <spdlog/spdlog.h>

#include <d3d11.h>
#include <dxgi.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <format>
#include <string>
#include <thread>

namespace fusionui::game::RenderHooks {
    namespace {
        using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
        using ResizeFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);

        PresentFn originalPresent{};
        ResizeFn originalResize{};
        ID3D11Device* device{};
        ID3D11DeviceContext* context{};
        HWND window{};
        ID3D11RenderTargetView* backbuffer{};
        UINT backbufferWidth{}, backbufferHeight{};
        IDXGISwapChain* backbufferChain{};
        bool foreground{true};
        auto lastFrame = std::chrono::steady_clock::now();
        std::atomic_uint gamePresents{}, otherPresents{};
        std::atomic_bool firstDrawLogged{};
        bool hooked{};
        std::chrono::steady_clock::time_point hookedAt{};

        IDXGISwapChain* GameChain(HWND* outWindow = nullptr) {
            auto* rendererWindow = RE::BSGraphics::GetCurrentRendererWindow();
            if (rendererWindow && rendererWindow->swapChain) {
                if (outWindow) *outWindow = reinterpret_cast<HWND>(rendererWindow->hwnd);
                return reinterpret_cast<IDXGISwapChain*>(rendererWindow->swapChain);
            }
            auto* renderer = RE::BSGraphics::GetRendererData();
            if (!renderer) return nullptr;
            if (outWindow) *outWindow = reinterpret_cast<HWND>(renderer->renderWindow[0].hwnd);
            return reinterpret_cast<IDXGISwapChain*>(renderer->renderWindow[0].swapChain);
        }

        std::string ModuleOf(const void* address) {
            HMODULE module{};
            char path[MAX_PATH]{};
            if (!address ||
                !::GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                      static_cast<LPCSTR>(address), &module) ||
                !::GetModuleFileNameA(module, path, MAX_PATH))
                return "an unknown module";
            const char* slash = std::strrchr(path, '\\');
            return slash ? slash + 1 : path;
        }

        // FusionUI cannot draw, and FusionHUD replaces FO4's own message box: only a Windows box is sure to be seen. Its own
        // thread, so the game keeps running behind it.
        void WarnPlayer(const std::string& text) {
            spdlog::warn("FusionUI: {}", text);
            std::thread([text] {
                ::MessageBoxA(nullptr, ("FusionUI cannot draw: " + text).c_str(), "FusionFramework",
                              MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
            }).detach();
        }

        // Chains whatever pointer is already in the slot (ENB, ReShade, Community Shaders) and returns it.
        template <class Fn>
        Fn SwapSlot(void** vtable, std::size_t slot, void* replacement) {
            DWORD old{};
            ::VirtualProtect(&vtable[slot], sizeof(void*), PAGE_EXECUTE_READWRITE, &old);
            auto* original = ::InterlockedExchangePointer(&vtable[slot], replacement);
            ::VirtualProtect(&vtable[slot], sizeof(void*), old, &old);
            return reinterpret_cast<Fn>(original);
        }

        void ReleaseBackbuffer() {
            if (backbuffer) backbuffer->Release();
            backbuffer = nullptr;
        }

        bool EnsureBackbuffer(IDXGISwapChain* chain) {
            if (backbuffer) return true;
            ID3D11Texture2D* texture{};
            if (FAILED(chain->GetBuffer(0, IID_PPV_ARGS(&texture))) || !texture) return false;
            D3D11_TEXTURE2D_DESC desc{};
            texture->GetDesc(&desc);
            backbufferWidth = desc.Width;
            backbufferHeight = desc.Height;
            device->CreateRenderTargetView(texture, nullptr, &backbuffer);
            texture->Release();
            return backbuffer != nullptr;
        }

        void BindBackbuffer() {
            context->OMSetRenderTargets(1, &backbuffer, nullptr);
        }

        HRESULT STDMETHODCALLTYPE HookedPresent(IDXGISwapChain* chain, UINT sync, UINT flags) {
            const bool fg = ::GetForegroundWindow() == window;
            if (fg != foreground) {
                foreground = fg;
                Host::Get().OnWindowFocus(fg);
            }
            const auto now = std::chrono::steady_clock::now();
            const float dt = std::chrono::duration<float>(now - lastFrame).count();
            lastFrame = now;
            perf::Host::Get().OnPresent(device, context);
            auto& host = Host::Get();
            const bool gameChain = chain == GameChain();
            if (gameChain) gamePresents.fetch_add(1, std::memory_order_relaxed);
            else if (otherPresents.fetch_add(1, std::memory_order_relaxed) == 0) {
                DXGI_SWAP_CHAIN_DESC desc{};
                chain->GetDesc(&desc);
                spdlog::warn("FusionUI: another swap chain ({}x{}) presents through the hook; FusionUI draws only on the game's",
                             desc.BufferDesc.Width, desc.BufferDesc.Height);
            }
            // Drawing into a second swap chain's buffer (another mod's window, an upscaler's) left the UI off screen.
            // shortcut: any chain is drawn on until the game's own presents once, so a proxy that hides it still shows the UI.
            const bool drawHere = gameChain || gamePresents.load(std::memory_order_relaxed) == 0;
            if (drawHere && chain != backbufferChain) {
                ReleaseBackbuffer();
                backbufferChain = chain;
            }
            if (drawHere && host.AnyOpen() && EnsureBackbuffer(chain)) {
                client::D3D11State saved(context);
                BindBackbuffer();
                const auto w = static_cast<float>(backbufferWidth), h = static_cast<float>(backbufferHeight);
                GameState::BeginDraw();
                host.RenderClients(false, device, context, w, h, dt, 0);
                // The modal draws in Present, last, with the FusionUI cursor on top of everything.
                host.RenderClients(true, device, context, w, h, dt, FUSIONUI_FRAME_DRAW_CURSOR);
                GameState::EndDraw();
                if (!firstDrawLogged.exchange(true))
                    spdlog::info("FusionUI: first frame drawn ({}x{}, {} swap chain)", backbufferWidth, backbufferHeight,
                                 gameChain ? "the game's" : "another");
            }
            const auto result = originalPresent(chain, sync, flags);
            if (result == DXGI_ERROR_DEVICE_REMOVED || result == DXGI_ERROR_DEVICE_RESET) {
                ReleaseBackbuffer();
                Host::Get().DeviceLost();
            }
            return result;
        }

        HRESULT STDMETHODCALLTYPE HookedResize(IDXGISwapChain* chain, UINT count, UINT width, UINT height, DXGI_FORMAT format,
                                               UINT flags) {
            ReleaseBackbuffer();
            return originalResize(chain, count, width, height, format, flags);
        }
    }

    void Install() {
        auto* renderer = RE::BSGraphics::GetRendererData();
        IDXGISwapChain* swapChain = GameChain(&window);
        if (renderer) {
            device = reinterpret_cast<ID3D11Device*>(renderer->device);
            context = reinterpret_cast<ID3D11DeviceContext*>(renderer->context);
        }
        if (!swapChain || !device || !context) {
            WarnPlayer("the game's renderer was not available when FusionUI started; FusionHUD keeps FO4's stock menus.");
            Host::Get().SetRenderAvailable(false);
            return;
        }
        auto** vtable = *reinterpret_cast<void***>(swapChain);
        originalPresent = SwapSlot<PresentFn>(vtable, 8, reinterpret_cast<void*>(&HookedPresent));
        originalResize = SwapSlot<ResizeFn>(vtable, 13, reinterpret_cast<void*>(&HookedResize));
        hooked = true;
        hookedAt = std::chrono::steady_clock::now();
        Host::Get().SetRenderAvailable(true);
        spdlog::info("FusionUI: Present/ResizeBuffers hooked (Present chains to {})", ModuleOf(reinterpret_cast<void*>(originalPresent)));
    }

    void CheckPresenting() {
        static bool reported{};
        if (reported || !hooked || gamePresents.load() || otherPresents.load() ||
            std::chrono::steady_clock::now() - hookedAt < std::chrono::seconds(10))
            return;
        reported = true;
        Host::Get().SetRenderAvailable(false);
        Host::Get().CloseFocusedModal("rendering stopped");
        auto* chain = GameChain();
        const void* owner = chain ? (*reinterpret_cast<void***>(chain))[8] : nullptr;
        WarnPlayer(std::format(
            "no frame reached FusionUI's Present hook in 10 s ({}). Another graphics mod (ENB, ReShade, "
            "a frame generator or upscaler, an overlay) replaced the swap chain or does not pass frames on. FusionHUD keeps FO4's "
            "stock menus. Please report it with FusionFramework.log and f4se.log.",
            owner == reinterpret_cast<const void*>(&HookedPresent) ? std::string("its Present slot is still FusionUI's") : "its Present slot now points into " + ModuleOf(owner)));
    }

    bool RendererReady() {
        const auto* renderer = RE::BSGraphics::GetRendererData();
        if (!renderer || !renderer->device || !renderer->context) return false;
        const auto* rendererWindow = RE::BSGraphics::GetCurrentRendererWindow();
        return (rendererWindow && rendererWindow->swapChain) || renderer->renderWindow[0].swapChain;
    }

    HWND Window() { return window; }
}
