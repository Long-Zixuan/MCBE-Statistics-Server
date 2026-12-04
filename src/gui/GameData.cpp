#include "GameData.h"

// Reads local player data (position / rotation / pointed block).
//
// STATUS: not available for Bedrock 1.26.65.
//
// Bedrock exposes no public API for this. Reading it requires, per game build:
//   1. a stable anchor to the player object (vtable RVA or static pointer
//      chain), and
//   2. the per-version component offsets inside the Actor (state vector,
//      rotation, AABB, ...).
//
// The public reference sets (Flarial 1.26.X, BedrockTools 1.26.6X-Android,
// AshesQOL 1.26.63) were all checked against this build and do not match:
// their LocalPlayer vtable RVA resolves to a different class here, the static
// chains resolve to null, and pattern scans over heap memory only find
// false positives (zero/stale StateVector-shaped records).
//
// Pinning this down reliably needs a full reverse-engineering pass against the
// exact 1.26.65 binary. Until then this is an intentional safe stub: it makes
// no memory access, so it never crashes and never stalls the game.
GameDataInfo getGameData() {
    GameDataInfo info;
    info.valid = false;
    return info;
}

void initGameHooks() {
    // No-op: game hooks are not installed because the offsets for this build
    // are not verified.
}
