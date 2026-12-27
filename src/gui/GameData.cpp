#include "gui/GameData.h"

#include "ll/api/service/Bedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/phys/HitResult.h"

#include <chrono>
#include <cmath>

namespace {

struct SpeedState {
    std::chrono::steady_clock::time_point lastTime{};
    float lastX = 0.0f;
    float lastY = 0.0f;
    float lastZ = 0.0f;
    float speed = 0.0f;
    float speedX = 0.0f;
    float speedY = 0.0f;
    float speedZ = 0.0f;
    float speedH = 0.0f;
    bool  hasSample = false;
};

SpeedState g_speed;

} // namespace

GameDataInfo getGameData() {
    GameDataInfo info;

    auto const client = ll::service::getClientInstance();
    if (!client) {
        return info;
    }

    LocalPlayer* player = client->getLocalPlayer();
    if (!player) {
        return info;
    }

    // Positions/rotations come straight from the local player owned by the
    // client. Bedrock stores rotation as Vec2{ pitch, yaw }.
    Vec3 const& pos = player->getPosition();
    Vec2 const& rot = player->getRotation();

    info.posX  = pos.x;
    info.posY  = pos.y;
    info.posZ  = pos.z;
    info.yaw   = rot.y;
    info.pitch = rot.x;
    info.valid = true;

    // The client keeps the latest hit result updated every frame. It can point
    // at a block (Tile) or an entity; report the identifier of whichever it is.
    HitResult const& hit = client->getLatestHitResult();
    if (hit.mType == HitResultType::Tile) {
        if (auto* region = client->getRegion()) {
            Block const& block = region->getBlock(hit.mBlock);
            info.hasHit       = true;
            info.hitId        = block.getTypeName();
            info.hitNumericId = block.getBlockItemId();
        }
    } else if (hit.mType == HitResultType::Entity) {
        if (Actor* entity = hit.getEntity()) {
            info.hasHit       = true;
            info.hitId        = entity->getTypeName();
            info.hitNumericId = static_cast<unsigned int>(entity->getEntityTypeId());
        }
    }

    // Speed is derived from position deltas (blocks per second), sampled on
    // the same 0.2 s interval the original LMSS used.
    auto const now = std::chrono::steady_clock::now();
    if (!g_speed.hasSample) {
        g_speed.hasSample = true;
        g_speed.lastTime  = now;
        g_speed.lastX     = info.posX;
        g_speed.lastY     = info.posY;
        g_speed.lastZ     = info.posZ;
    } else {
        double const elapsed = std::chrono::duration<double>(now - g_speed.lastTime).count();
        if (elapsed > 0.2) {
            auto const invDt = static_cast<float>(1.0 / elapsed);
            float const dx    = info.posX - g_speed.lastX;
            float const dy    = info.posY - g_speed.lastY;
            float const dz    = info.posZ - g_speed.lastZ;

            g_speed.speedX = dx * invDt;
            g_speed.speedY = dy * invDt;
            g_speed.speedZ = dz * invDt;
            g_speed.speed  = std::sqrt(dx * dx + dy * dy + dz * dz) * invDt;
            g_speed.speedH = std::sqrt(dx * dx + dz * dz) * invDt;

            g_speed.lastTime = now;
            g_speed.lastX    = info.posX;
            g_speed.lastY    = info.posY;
            g_speed.lastZ    = info.posZ;
        }

        info.speed  = g_speed.speed;
        info.speedX = g_speed.speedX;
        info.speedY = g_speed.speedY;
        info.speedZ = g_speed.speedZ;
        info.speedH = g_speed.speedH;
    }

    return info;
}
