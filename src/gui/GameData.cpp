#include "GameData.h"

#include "api/Logger.h"
#include "api/memory/HookAPI.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstring>

namespace {

// Captured by hooking the per-frame FMOD 3D-listener update
// (Minecraft.Windows.exe RVA 0x7A7AA00, unique signature in .text).
std::atomic<float> g_posX{0.0f}, g_posY{0.0f}, g_posZ{0.0f};
std::atomic<float> g_fwdX{0.0f}, g_fwdY{0.0f}, g_fwdZ{0.0f};
std::atomic<bool> g_haveData{false};
bool g_logged = false;

bool isReadable(const void *p) {
  if (!p) return false;
  MEMORY_BASIC_INFORMATION mbi{};
  if (VirtualQuery(p, &mbi, sizeof(mbi)) == 0) return false;
  return mbi.State == MEM_COMMIT && (mbi.Protect & PAGE_GUARD) == 0 &&
         (mbi.Protect & PAGE_NOACCESS) == 0;
}

template <typename T> bool safeRead(const void *base, size_t offset, T &out) {
  if (!base) return false;
  const char *p = static_cast<const char *>(base) + offset;
  if (!isReadable(p) || !isReadable(p + sizeof(T) - 1)) return false;
  out = *reinterpret_cast<const T *>(p);
  return true;
}

bool readVec3(const void *base, size_t offset, float &x, float &y, float &z) {
  return safeRead(base, offset, x) && safeRead(base, offset + 4, y) &&
         safeRead(base, offset + 8, z);
}

} // namespace

// void updateAudioListeners(AudioSystem* this):
//   this->fmodSystem (this+0x50) must be non-null; iterate the listener list at
//   this+0x18; each element carries position @0x2C and forward @0x38.
DeclareHook(captureListeners, void *, void *This) {
  if (This) {
    void *fmodSystem = nullptr;
    void *listHead = nullptr;
    if (safeRead(This, 0x50, fmodSystem) && fmodSystem &&
        safeRead(This, 0x18, listHead) && listHead && isReadable(listHead)) {
      void *element = nullptr;
      if (safeRead(listHead, 0, element) && element && element != listHead &&
          isReadable(element)) {
        float px = 0, py = 0, pz = 0;
        float fx = 0, fy = 0, fz = 0;
        // Element layout: forward @0x14, up @0x20, position @0x2C, velocity @0x38.
        if (readVec3(element, 0x2C, px, py, pz) &&
            readVec3(element, 0x14, fx, fy, fz)) {
          g_posX.store(px);
          g_posY.store(py);
          g_posZ.store(pz);
          g_fwdX.store(fx);
          g_fwdY.store(fy);
          g_fwdZ.store(fz);
          g_haveData.store(true);
        }
      }
    }
  }
  return original(This);
}

void initGameHooks() {
  TrySigHook(captureListeners,
             "41 57 41 56 56 57 53 48 83 EC 70 48 89 CE 48 8B 05 ?? ?? ?? "
             "?? 48 31 E0 48 89 44 24 68 48 8B 49 50 48 85 C9 0F 84 ?? ?? "
             "?? ??");
  if (!IsHooked(captureListeners)) {
    Logger::log("GameData: listener hook NOT installed");
  }
}

GameDataInfo getGameData() {
  GameDataInfo info;
  if (!g_haveData.load()) {
    return info;
  }

  info.posX = g_posX.load();
  info.posY = g_posY.load();
  info.posZ = g_posZ.load();
  info.valid = true;

  // Derive yaw/pitch from the look direction. Minecraft: yaw 0 = +Z (south),
  // 90 = -X (west); pitch is positive when looking down.
  const float fx = g_fwdX.load();
  const float fy = g_fwdY.load();
  const float fz = g_fwdZ.load();
  const float horiz = std::sqrt(fx * fx + fz * fz);
  if (horiz > 1e-4f) {
    info.yaw = std::atan2(-fx, fz) * 57.2957795f;
  }
  info.pitch = -std::atan2(fy, horiz) * 57.2957795f;

  static unsigned long long lastLog = 0;
  const unsigned long long now = GetTickCount64();
  if (now - lastLog > 2000) {
    lastLog = now;
    Logger::log("GameData: pos=(%.3f,%.3f,%.3f) fwd=(%.4f,%.4f,%.4f) yaw=%.2f pitch=%.2f",
                info.posX, info.posY, info.posZ, fx, fy, fz, info.yaw,
                info.pitch);
  }
  return info;
}
