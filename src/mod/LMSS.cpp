#include "mod/LMSS.h"

#include "Global.h"
#include "Version.h"
#include "api/Logger.h"
#include "gui/GUI.h"
#include "gui/Options.h"
#include "imgui/ImGuiHooks.h"

#include "ll/api/event/EventBus.h"
#include "ll/api/event/input/MouseInputEvent.h"
#include "ll/api/event/render/UIRenderEvent.h"
#include "ll/api/mod/RegisterHelper.h"

#include <imgui.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <string>

namespace lmss {

namespace {

std::atomic<bool> g_acceptRenderEvents{false};
std::atomic<bool> g_hooksReady{false};
ll::event::ListenerPtr g_mouseListener;
ll::event::ListenerPtr g_renderListener;

} // namespace

LMSS& LMSS::getInstance() {
    static LMSS instance;
    return instance;
}

bool LMSS::load() {
    Global::hModule   = reinterpret_cast<HMODULE>(getSelf().getHandle());
    Global::configDir = getSelf().getConfigDir();
    Global::dataDir   = getSelf().getDataDir();

    std::error_code ec;
    std::filesystem::create_directories(Global::configDir, ec);
    std::filesystem::create_directories(Global::dataDir, ec);

    // Forward the old printf-style logger to LeviLamina's mod logger.
    Logger::setSink([&logger = getSelf().getLogger()](std::string const& message) {
        logger.info("{}", message);
    });

    Logger::log("LMSS %s (LeviLamina client port) loading", LMSS_VERSION);
    Logger::log("Config: %s", Global::GetConfigPath().c_str());

    brd::Options::init();
    brd::Options::load();

    return true;
}

bool LMSS::enable() {
    // Re-install the sink in case the mod was disabled and enabled again.
    Logger::setSink([&logger = getSelf().getLogger()](std::string const& message) {
        logger.info("{}", message);
    });

    g_acceptRenderEvents.store(true, std::memory_order_release);

    // The overlay uses the original present-hook renderer, but unlike the old
    // injected DLL it does NOT spawn a waiting thread. Instead, initialize on
    // the first UI render event: by then the window and graphics device exist,
    // and everything happens on the game's own thread. That also means there is
    // no LMSS thread left behind to keep the game alive after it exits.
    g_renderListener = ll::event::EventBus::getInstance().emplaceListener<ll::event::AfterUIRenderEvent>(
        [](ll::event::AfterUIRenderEvent&) {
            if (!g_acceptRenderEvents.load(std::memory_order_acquire) || g_hooksReady.load(std::memory_order_acquire)) {
                return;
            }

            // If the first attempt fails (e.g. the window is not ready yet),
            // retry at a modest rate instead of burning frames.
            static auto lastAttempt = std::chrono::steady_clock::time_point{};
            auto const now        = std::chrono::steady_clock::now();
            if (now - lastAttempt < std::chrono::milliseconds(250)) {
                return;
            }
            lastAttempt = now;

            if (initImGuiHooks()) {
                g_hooksReady.store(true, std::memory_order_release);
                Logger::log("Overlay renderer installed");
            }
        }
    );

    // While ImGui wants the mouse, keep the click/wheel away from the game.
    // This replaces the old byte-signature hook on the game's mouse handler.
    g_mouseListener = ll::event::EventBus::getInstance().emplaceListener<ll::event::input::MouseInputEvent>(
        [](ll::event::input::MouseInputEvent& event) {
            if (ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse) {
                event.cancel();
            }
        }
    );

    getSelf().getLogger().info("LMSS enabled.");
    return true;
}

bool LMSS::disable() {
    g_acceptRenderEvents.store(false, std::memory_order_release);

    auto& bus = ll::event::EventBus::getInstance();
    if (g_renderListener) {
        bus.removeListener<ll::event::AfterUIRenderEvent>(g_renderListener);
        g_renderListener = nullptr;
    }

    if (g_mouseListener) {
        bus.removeListener<ll::event::input::MouseInputEvent>(g_mouseListener);
        g_mouseListener = nullptr;
    }

    shutdownImGuiHooks();
    g_hooksReady.store(false, std::memory_order_release);

    brd::Options::save();

    Logger::log("LMSS disabled.");
    Logger::setSink({});
    return true;
}

bool LMSS::unload() {
    return true;
}

} // namespace lmss

LL_REGISTER_MOD(lmss::LMSS, lmss::LMSS::getInstance());
