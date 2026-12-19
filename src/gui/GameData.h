#pragma once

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
    int blockX = 0;
    int blockY = 0;
    int blockZ = 0;
};

// Reads the local player's position / rotation / pointed-at block.
// Returns valid=false when the data is unavailable.
GameDataInfo getGameData();

// Installs the game hooks used to capture game state (ClientInstance etc.).
void initGameHooks();
