#include "mod/LMSS.h"

#include "Global.h"
#include "Version.h"
#include "api/Logger.h"
#include "gui/GUI.h"
#include "gui/Options.h"
#include "imgui/ImGuiHooks.h"

#include "ll/api/event/EventBus.h"
#include "ll/api/event/input/MouseInputEvent.h"
#include "ll/api/mod/RegisterHelper.h"

#include <imgui.h>
#include <windows.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <string>
#include <thread>

namespace lmss {

namespace {

std::thread g_initThread;
std::atomic<bool> g_running{false};
ll::event::ListenerPtr g_mouseListener;

// The overlay uses the original present-hook renderer. LeviLamina can enable a
// mod before the game has created its window / graphics device, so wait in the
// background (like the original DLL's init thread did) and install the hooks
// once both exist.
void graphicsInitThread() {
    for (int i = 0; i < 240 && g_running.load(); ++i) {
        bool const graphicsLoaded = GetModuleHandleA("d3d12.dll") || GetModuleHandleA("d3d11.dll");
        if (graphicsLoaded && initImGuiHooks()) {
            Logger::log("Overlay renderer installed");
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    if (g_running.load()) {
        Logger::log("Overlay renderer was not installed (game window or graphics API not ready)");
    }
}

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

    g_running.store(true);

    if (!g_initThread.joinable()) {
        g_initThread = std::thread(graphicsInitThread);
    }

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
    g_running.store(false);
    if (g_initThread.joinable()) {
        g_initThread.join();
    }

    if (g_mouseListener) {
        ll::event::EventBus::getInstance().removeListener<ll::event::input::MouseInputEvent>(g_mouseListener);
        g_mouseListener = nullptr;
    }

    shutdownImGuiHooks();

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
