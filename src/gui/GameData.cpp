#include "GameData.h"

#include "api/memory/HookAPI.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <atomic>
#include <cmath>

namespace {

// Captured by hooking the per-frame FMOD 3D-listener update
// (Minecraft.Windows.exe RVA 0x7A7AA00; signature is unique in .text).
std::atomic<float> g_posX{0.0f}, g_posY{0.0f}, g_posZ{0.0f};
std::atomic<float> g_fwdX{0.0f}, g_fwdY{0.0f}, g_fwdZ{0.0f};
std::atomic<bool> g_haveData{false};

bool isReadable(const void *p) {
  if (!p) {
    return false;
  }
  MEMORY_BASIC_INFORMATION mbi{};
  if (VirtualQuery(p, &mbi, sizeof(mbi)) == 0) {
    return false;
  }
  return mbi.State == MEM_COMMIT && (mbi.Protect & PAGE_GUARD) == 0 &&
         (mbi.Protect & PAGE_NOACCESS) == 0;
}

template <typename T> bool safeRead(const void *base, size_t offset, T &out) {
  if (!base) {
    return false;
  }
  const char *p = static_cast<const char *>(base) + offset;
  if (!isReadable(p) || !isReadable(p + sizeof(T) - 1)) {
    return false;
  }
  out = *reinterpret_cast<const T *>(p);
  return true;
}

bool readVec3(const void *base, size_t offset, float &x, float &y, float &z) {
  return safeRead(base, offset, x) && safeRead(base, offset + 4, y) &&
         safeRead(base, offset + 8, z);
}

} // namespace

// void updateAudioListeners(AudioSystem *self):
//   self+0x50 = FMOD System (must be non-null), self+0x18 = listener list head.
//   Each list element carries forward @0x14, up @0x20, position @0x2C,
//   velocity @0x38. We take the first element (the local player).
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

  // Yaw/pitch from the look direction. Minecraft: yaw 0 = +Z (south),
  // 90 = -X (west); pitch is positive when looking down.
  const float fx = g_fwdX.load();
  const float fy = g_fwdY.load();
  const float fz = g_fwdZ.load();
  const float horiz = std::sqrt(fx * fx + fz * fz);
  if (horiz > 1e-4f) {
    info.yaw = std::atan2(-fx, fz) * 57.2957795f;
  }
  info.pitch = -std::atan2(fy, horiz) * 57.2957795f;

  // Speed from the position offset between samples, divided by elapsed time.
  static LARGE_INTEGER freq{};
  static LARGE_INTEGER prevTime{};
  static float prevSpeed = 0.0f;
  static float prevSpeedX = 0.0f, prevSpeedY = 0.0f, prevSpeedZ = 0.0f;
  static float prevSpeedH = 0.0f;
  static float prevX = 0.0f, prevY = 0.0f, prevZ = 0.0f;
  static bool havePrev = false;

  LARGE_INTEGER now{};
  QueryPerformanceCounter(&now);
  if (freq.QuadPart == 0) {
    QueryPerformanceFrequency(&freq);
  }

  if (havePrev && freq.QuadPart > 0) {
    static double dt;
    dt +=
        static_cast<double>(now.QuadPart - prevTime.QuadPart) /
        static_cast<double>(freq.QuadPart);
    if (dt > 0.2 && info.valid) //Only calculate speed per 0.2s(if we show Game Data)
    {
      const float invDt = 1.0f / static_cast<float>(dt);
      const float dx = info.posX - prevX;
      const float dy = info.posY - prevY;
      const float dz = info.posZ - prevZ;
      info.speedX = dx * invDt;
      info.speedY = dy * invDt;
      info.speedZ = dz * invDt;
      info.speed = std::sqrt(dx * dx + dy * dy + dz * dz) * invDt;
      info.speedH = std::sqrt(dx * dx + dz * dz) * invDt; //Horizontal speed
      dt = 0.0;
      prevSpeed = info.speed;
      prevSpeedX = info.speedX;
      prevSpeedY = info.speedY;
      prevSpeedZ = info.speedZ;
      prevSpeedH = info.speedH;
      prevX = info.posX;
      prevY = info.posY;
      prevZ = info.posZ;
    }
    else
    {
      info.speed = prevSpeed;
      info.speedX = prevSpeedX;
      info.speedY = prevSpeedY;
      info.speedZ = prevSpeedZ;
      info.speedH = prevSpeedH;
    }
  }
  if(prevX == 0.0f && prevY == 0.0f && prevZ == 0.0f)
  {
    prevX = info.posX;
    prevY = info.posY;
    prevZ = info.posZ;
  }

  prevTime = now;
  havePrev = true;

  return info;
}
