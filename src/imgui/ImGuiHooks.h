#pragma once

// Installs the overlay renderer (DXGI Present hooks + ImGui on D3D11On12).
// Safe to call repeatedly until it returns true (e.g. while the game is still
// starting up and its window / graphics device do not exist yet).
//
// Must be called from a thread other than the game's render thread.
bool initImGuiHooks();

// Stops rendering and removes every hook installed by initImGuiHooks().
void shutdownImGuiHooks();
