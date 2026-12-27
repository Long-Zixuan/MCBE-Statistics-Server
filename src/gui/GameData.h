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

// Game-state capture (position / rotation / speed / pointed block) is not
// ported yet. The stub always returns valid=false, so the old UI shows
// "Game Data: N/A" when "Show Game Data" is enabled.
GameDataInfo getGameData();
