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
    bool hasHit = false;
    std::string hitId;           // e.g. "minecraft:stone" or "minecraft:pig"
    unsigned int hitNumericId = 0; // block item id for blocks, ActorType value for entities
};

// Reads the local player's position / rotation / current hit target through the
// LeviLamina client APIs. Returns valid=false when the player is not in a
// world (the overlay then shows "Game Data: N/A").
GameDataInfo getGameData();
