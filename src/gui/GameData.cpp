#include "GameData.h"

#include "api/Logger.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstring>
#include <thread>

namespace {

void *g_player = nullptr;   // unused; kept for the log path
void *g_stateVec = nullptr; // address of the player's StateVectorComponent
size_t g_stateVecOff = 0;
size_t g_rotationOff = 0;
std::atomic<bool> g_scanStarted{false};
bool g_logged = false;

// Block coordinates the user is standing on (195, 64, 0). The player's float
// position must lie inside [195,196) x [64,67) x [0,1).
constexpr float kMinX = 195.0f, kMaxX = 196.0f;
constexpr float kMinY = 64.0f, kMaxY = 67.0f;
constexpr float kMinZ = 0.0f, kMaxZ = 1.0f;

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

bool inRange(float v, float lo, float hi) {
  return v >= lo && v < hi;
}

// StateVector layout: pos@0, posPrev@0xC, delta@0x18 (stride 0x24).
bool looksLikeTarget(float *v) {
  if (!inRange(v[0], kMinX, kMaxX)) return false;
  if (!inRange(v[1], kMinY, kMaxY)) return false;
  if (!inRange(v[2], kMinZ, kMaxZ)) return false;
  for (int i = 0; i < 3; ++i) {
    if (!std::isfinite(v[i]) || !std::isfinite(v[i + 3]) ||
        !std::isfinite(v[i + 6])) {
      return false;
    }
    if (std::fabs(v[6 + i] - (v[i] - v[i + 3])) > 0.05f) return false;
  }
  return true;
}

uintptr_t textRange(uintptr_t &endOut) {
  HMODULE base = GetModuleHandleA(nullptr);
  endOut = 0;
  if (!base) return 0;
  auto *dos = reinterpret_cast<IMAGE_DOS_HEADER *>(base);
  if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
  auto *nt = reinterpret_cast<IMAGE_NT_HEADERS *>(
      reinterpret_cast<char *>(base) + dos->e_lfanew);
  if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
  auto *sec = IMAGE_FIRST_SECTION(nt);
  for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
    if (std::strncmp(reinterpret_cast<char *>(sec[i].Name), ".text", 5) == 0) {
      endOut = reinterpret_cast<uintptr_t>(base) + sec[i].VirtualAddress +
               sec[i].Misc.VirtualSize;
      return reinterpret_cast<uintptr_t>(base) + sec[i].VirtualAddress;
    }
  }
  return 0;
}

// The Actor only holds a POINTER to its component (pool entry). Find the qword
// equal to the component address, then walk backwards to the Actor whose
// vtable (a qword into .text) sits at its start.
void *findActorForComponent(void *component) {
  uintptr_t textEnd = 0;
  const uintptr_t textStart = textRange(textEnd);
  if (!textStart) return nullptr;

  MEMORY_BASIC_INFORMATION mbi{};
  uintptr_t addr = 0;
  void *bestActor = nullptr;
  size_t bestOff = 0;

  while (VirtualQuery(reinterpret_cast<void *>(addr), &mbi, sizeof(mbi))) {
    if (mbi.State == MEM_COMMIT && mbi.Type != MEM_IMAGE &&
        (mbi.Protect & PAGE_GUARD) == 0 && (mbi.Protect & PAGE_NOACCESS) == 0) {
      auto *p = reinterpret_cast<uintptr_t *>(mbi.BaseAddress);
      const size_t n = mbi.RegionSize / sizeof(uintptr_t);
      __try {
        for (size_t i = 0; i < n; ++i) {
          if (p[i] != reinterpret_cast<uintptr_t>(component)) {
            continue;
          }
          auto *loc = reinterpret_cast<unsigned char *>(&p[i]);
          Logger::log("GameData: pointer-to-statevec at %p", loc);
          // Candidate Actor start: a qword into .text at most 0x400 back.
          for (size_t back = 0x80; back <= 0x400; back += 8) {
            auto *cand = loc - back;
            uintptr_t q = 0;
            if (!isReadable(cand) || !safeRead(cand, 0, q)) continue;
            if (q < textStart || q >= textEnd) continue;
            Logger::log("GameData: actor? %p off=0x%X vtable=0x%llX", cand,
                        static_cast<unsigned>(back),
                        static_cast<unsigned long long>(q));
            if (back > bestOff) {
              bestOff = back;
              bestActor = cand;
            }
          }
        }
      } __except (EXCEPTION_EXECUTE_HANDLER) {
      }
    }
    uintptr_t next =
        reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    if (next <= addr) break;
    addr = next;
  }

  if (bestActor) {
    g_stateVecOff = bestOff;
  }
  return bestActor;
}

void runScan() {
  Logger::log("GameData: targeted scan start (x=[%.0f,%.0f) y=[%.0f,%.0f) z=[%.0f,%.0f))",
              kMinX, kMaxX, kMinY, kMaxY, kMinZ, kMaxZ);

  MEMORY_BASIC_INFORMATION mbi{};
  uintptr_t addr = 0;
  size_t scanned = 0;
  while (VirtualQuery(reinterpret_cast<void *>(addr), &mbi, sizeof(mbi))) {
    if (mbi.State == MEM_COMMIT && mbi.Type != MEM_IMAGE &&
        (mbi.Protect & PAGE_GUARD) == 0 && (mbi.Protect & PAGE_NOACCESS) == 0 &&
        mbi.RegionSize >= 0x24) {
      auto *p = static_cast<unsigned char *>(mbi.BaseAddress);
      const size_t size = mbi.RegionSize;
      bool found = false;
      __try {
        unsigned char *cur = p;
        unsigned char *end = p + size;
        while (cur + 0x28 <= end) {
          auto *hit = static_cast<unsigned char *>(
              std::memchr(cur, 0x43, static_cast<size_t>(end - cur)));
          if (!hit) {
            break;
          }
          cur = hit + 1;
          // Floats in [128,256) have their top 16 bits == 0x4343.
          if (hit + 1 >= end || hit[1] != 0x43 || hit - 2 < p) {
            continue;
          }
          float v0 = 0.0f;
          std::memcpy(&v0, hit - 2, sizeof(v0));
          if (v0 < kMinX || v0 >= kMaxX) {
            continue;
          }
          float v[9];
          std::memcpy(v, hit - 2, sizeof(v));
          if (!looksLikeTarget(v)) {
            continue;
          }
          auto *stateVec = hit - 2;
          Logger::log(
              "GameData: MATCH at %p pos=(%.3f,%.3f,%.3f) prev=(%.3f,%.3f,%.3f)",
              stateVec, v[0], v[1], v[2], v[3], v[4], v[5]);
          g_stateVec = stateVec;
          g_player = findActorForComponent(stateVec);
          if (g_player) {
            Logger::log("GameData: Actor=%p stateVecOff=0x%X", g_player,
                        static_cast<unsigned>(g_stateVecOff));
          }
          found = true;
        }
      } __except (EXCEPTION_EXECUTE_HANDLER) {
      }
      scanned += size;
      if (found) break;
    }
    uintptr_t next =
        reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    if (next <= addr) break;
    addr = next;
  }
  Logger::log("GameData: targeted scan done (%zu MB) player=%p", scanned >> 20,
              g_player);
}

void startScan() {
  if (g_scanStarted.exchange(true)) return;
  std::thread([]() { runScan(); }).detach();
}

} // namespace

void initGameHooks() {}

GameDataInfo getGameData() {
  GameDataInfo info;
  if (!g_stateVec) {
    startScan();
    return info;
  }
  if (!isReadable(g_stateVec)) {
    g_stateVec = nullptr;
    return info;
  }

  float px = 0, py = 0, pz = 0;
  if (safeRead(g_stateVec, 0, px) && safeRead(g_stateVec, 4, py) &&
      safeRead(g_stateVec, 8, pz)) {
    info.posX = px;
    info.posY = py; // eye height (feet = this - 1.62 in survival)
    info.posZ = pz;
    info.valid = true;
  }

  if (!g_logged) {
    g_logged = true;
    Logger::log("GameData: stateVec=%p valid=%d pos=(%.3f,%.3f,%.3f)", g_stateVec,
                static_cast<int>(info.valid), info.posX, info.posY, info.posZ);
  }
  return info;
}
