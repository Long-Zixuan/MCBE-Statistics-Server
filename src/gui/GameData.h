#pragma once

#include <string>

struct GameDataInfo {
    bool valid = false;
    float posX = 0.0f;
    float posY = 0.0f;
    float posZ = 0.0f;
    float yaw = 0.0f;
    float pitch = 0.0f;
    float speed = 0.0f;  // total blocks per second
    float speedX = 0.0f; // per-axis velocity (blocks per second)
    float speedY = 0.0f;
    float speedZ = 0.0f;
    float speedH = 0.0f; // horizontal speed (blocks per second)
    bool hasBlock = false;
    std::string blockId;       // e.g. "minecraft:stone"
    unsigned short blockItemId = 0; // numeric (legacy) block/item id
};

// Reads the local player's position / rotation / pointed block through the
// LeviLamina client APIs. Returns valid=false when the player is not in a
// world (the overlay then shows "Game Data: N/A").
GameDataInfo getGameData();
