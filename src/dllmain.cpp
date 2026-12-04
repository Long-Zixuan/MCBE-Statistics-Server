#include <windows.h>

#include "gui/Options.h"
#include "imgui/ImGuiHooks.h"

#include <cstdio>
#include <thread>

#include "Global.h"
#include "Version.h"
#include "MinHook.h"
#include "gui/GameData.h"
#include "api/Logger.h"

void init() 
{
	std::filesystem::remove(Global::GetBRDRaomingPath() + "\\logs.txt");
	Logger::log("FPS %s", BetterRDVersion);
	brd::Options::init();
	brd::Options::load();

	MH_Initialize();
	initGameHooks();

	// Wait for the game to load its graphics API (D3D12 for RenderDragon).
	// The mod can be loaded before the renderer initializes, so we poll.
	for (int i = 0; i < 120; ++i) 
	{
		if (GetModuleHandleA("d3d12.dll") || GetModuleHandleA("d3d11.dll")) {
			break;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(500));
	}
	Logger::log("Graphics API ready");

	initImGuiHooks();
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call,
					  LPVOID lpReserved) {
	switch (ul_reason_for_call) {
	case DLL_PROCESS_ATTACH: {
		Global::hModule = hModule;
		DisableThreadLibraryCalls(hModule);
		CreateThread(nullptr, 0, (LPTHREAD_START_ROUTINE)init, nullptr, 0, nullptr);
		break;
	}
	case DLL_THREAD_ATTACH:
	case DLL_THREAD_DETACH:
		break;
	case DLL_PROCESS_DETACH:
		break;
	}
	return TRUE;
}
//LoongLy Software  2026/12/04
//LZX-2026-12-04-001