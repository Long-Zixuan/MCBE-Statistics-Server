#include "gui/GameData.h"

// TODO(port): the original implementation hooked Minecraft's FMOD
// updateAudioListeners function by byte signature and called into game
// internals directly. That is intentionally left out of the LeviLamina port
// for now: the overlay must load and render, and game data simply shows N/A.
GameDataInfo getGameData() {
    return GameDataInfo{};
}
