#include "GameData.h"

// Reads local player data (position / rotation / pointed block).
//
// STATUS: not available. Minecraft Bedrock exposes no public API for this and
// every publicly available reference offset/signature set was checked against
// this build and does not match:
//   - Flarial 1.26.X signatures: no match
//   - BedrockTools 1.26.6X (Android ARM64): wrong platform
//   - AshesQOL 1.26.63: the LocalPlayer vtable RVA is a valid vtable but no
//     live object uses it, and the static chains resolve to null
//   - static chains / arena shortcut / full-memory vtable scan: no match
//
// Pinning this down reliably needs a debugger attached to the running game.
// Until then this is an intentional safe stub: it performs no memory access,
// so it never crashes and never stalls the game.
GameDataInfo getGameData() {
    GameDataInfo info;
    info.valid = false;
    return info;
}

void initGameHooks() {
    // No-op: game hooks are not installed because the offsets for this build
    // are not verified.
}
