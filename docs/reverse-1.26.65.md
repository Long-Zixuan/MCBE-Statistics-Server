# Minecraft Bedrock 1.26.65 — reverse engineering notes

Reverse-engineering notes for `Minecraft.Windows.exe` **1.26.65.1** (x64 GDK build),
gathered while implementing the in-game statistics overlay.

Everything here was found with:

- a **console debugger** (`cdb.exe` from the Windows SDK) attached to the running game,
- **hardware write breakpoints** (`ba w`) on known data,
- offline disassembly of the `Minecraft.Windows.exe` binary with **capstone**.

---

## 1. Conventions

- All addresses below are **module RVAs** (relative to `Minecraft.Windows.exe` image base).
- Section layout (from the PE headers):

  | Section  | VirtualAddress | VirtualSize |
  |----------|----------------|-------------|
  | `.text`  | `0x1000`       | `0xEEC75C6` |
  | `.rdata` | `0xEEC9000`    | `0x344143C` |
  | `.data`  | `0x1230B000`   | `0x8D4B68`  |
  | `.pdata` | `0x12BE0000`   | `0xB59BA8`  |

- RVA → file offset inside `.text`: `file = rva - 0x1000 + 0x400`.
- Function boundaries can be recovered from `.pdata`
  (`RUNTIME_FUNCTION` = `{begin:u32, end:u32, unwind:u32}`, 12 bytes each).

---

## 2. Player position + look direction — SOLVED

This is the approach that works. It is implemented in `src/gui/GameData.cpp`.

### 2.1 The hook point

The game updates the FMOD 3D audio listener **every frame**, and that update
carries the player's position and look direction:

- Function RVA: **`0x7A7AA00`**
- Function size: `0x13A`
- Unique signature (wildcards on rip-relative / branch displacements):

```
41 57 41 56 56 57 53 48 83 EC 70 48 89 CE 48 8B 05 ?? ?? ?? ??
48 31 E0 48 89 44 24 68 48 8B 49 50 48 85 C9 0F 84 ?? ?? ?? ??
```

Disassembly of the relevant part:

```asm
0x7A7AA00  push r15 / r14 / rsi / rdi / rbx
0x7A7AA07  sub  rsp, 0x70
0x7A7AA0B  mov  rsi, rcx                 ; rsi = this (audio system)
0x7A7AA1D  mov  rcx, [rcx+0x50]          ; this->fmodSystem  (null => bail out)
0x7A7AA2A  mov  rax, [rsi+0x18]          ; listener list head
0x7A7AA2E  mov  r15, [rax]               ; first list element
0x7A7AA31  cmp  r15, rax
0x7A7AA34  je   empty                    ; empty list => bail out
0x7A7AA50  movsd xmm0, [r15+0x2C]        ; position.x, position.y
0x7A7AA56  movsd [rsp+0x58], xmm0
0x7A7AA5C  movss xmm0, [r15+0x34]        ; position.z
0x7A7AA62  movss [rsp+0x60], xmm0
0x7A7AA68  movsd xmm0, [r15+0x38]        ; velocity.x, velocity.y
0x7A7AA6E  movsd [rsp+0x48], xmm0
0x7A7AA74  movss xmm0, [r15+0x40]        ; velocity.z
0x7A7AA7A  movss [rsp+0x50], xmm0
0x7A7AA84  lea  rax, [r15+0x20]          ; up       -> 5th stack arg
0x7A7AA88  lea  rdx, [r15+0x14]          ; forward  -> 4th stack arg
0x7A7AA9E  call set3DListenerAttributes(listener, pos, vel, forward, up)
```

### 2.2 Listener element layout

```
element + 0x14 : forward   (Vec3, 12 bytes)   <-- look direction
element + 0x20 : up        (Vec3, 12 bytes)
element + 0x2C : position  (Vec3, 12 bytes)   <-- eye position (feet + 1.62)
element + 0x38 : velocity  (Vec3, 12 bytes)
```

Note: `position.y` is the **eye height**, not the feet. Subtract ~1.62 to get the
feet height in survival mode.

### 2.3 Deriving yaw / pitch

The `forward` vector is the unit look direction:

```cpp
horiz = sqrt(fx*fx + fz*fz);
yaw   = atan2(-fx, fz) * 180/PI;   // 0 = +Z (south), 90 = -X (west)
pitch = -atan2(fy, horiz) * 180/PI; // positive = looking down
```

These match the angles Minecraft displays.

---

## 3. Pointed-at block — NOT DONE

The result ("hit result") is stored in memory and contains the integer block
coordinates, but the function that produces it could not be pinned down without
another debugging session.

### 3.1 What is known

Looking straight down at a gold block while standing on it at
`Pos(-6.62, 124.62, -18.58)`:

- the hit result contains the **BlockPos as three consecutive int32**:
  `(-7, 122, -19)` → `F9 FF FF FF  7A 00 00 00  ED FF FF FF`
- it is followed by the hit point's x as a float (`c4 09 d4 c0` ≈ `-6.63`).
- a whole-memory scan found ~57 such records (many are cached copies).

### 3.2 Write breakpoint result

`ba w 4` on the first record (`0x5fb'a1d14b38` in that session) fired when the
view was moved. Call stack (module base was `0x7ff6'e1710000`, so RVAs are
`address - base`):

```
RVA 0xCCC0F7   <- caller / return address (deepest game frame)
RVA 0x9434E4
RVA 0x8BE38A
RVA 0x87B0C1
RVA 0x8790E3   <- per-frame render loop
RVA 0x83274
RVA 0x7CC28
```

### 3.3 Why it is not hooked yet

Disassembling around RVA `0xCCC0F7`:

```asm
0xCCC0E2  mov  rdx, rsi
0xCCC0E8  mov  r9, rbx
0xCCC0EE  mov  rax, r8
0xCCC0F1  call qword ptr [rip + 0xECD4F19]   ; <-- the hit-result producer
0xCCC0F7  lea  rcx, [rdi + 0x348]           ; return point
```

The call is **indirect** (`call [rip+disp32]`, through an IAT/GOT slot), so the
target address cannot be recovered statically. To finish this feature:

1. attach a debugger once more,
2. break at RVA `0xCCC0F1`,
3. read the resolved target, e.g. `dq @rip+0xECD4F19` (or `rax`/`[rip+...]`) —
   the slot holds the absolute address of the hit-result function,
4. hook that address (its own RVA is stable across sessions) and read the
   `BlockPos` out of the structure it fills.

---

## 4. Dead ends (do not repeat)

Everything below was tried against 1.26.65 and does **not** work.

### 4.1 Third-party reference data

| Source | Target | Result |
|---|---|---|
| Flarial (`flarialmc/dll-oss`, `init260`) | 1.26.X (Windows) | every signature misses |
| BedrockTools (`QYCottage/BedrockTools`) | 1.26.6X, **Android ARM64** | wrong platform |
| AshesQOL (`a-s-h-e-d/AshesQOL-…`) | 1.26.63.1 (Windows) | offsets valid-looking but the `LocalPlayer` vtable RVA resolves to a different class here |

### 4.2 Signature scanning for `ClientInstance` / `LocalPlayer`

- `ClientInstance::getLocalPlayerIndex`, `ClientInstance::update`,
  `LevelRenderer::renderLevel`, `Actor::vtable`,
  `LocalPlayer::applyTurnDelta` — **no match** in the 1.26.65 binary.
- The original BetterRenderDragon `getResourcePackManager` signature *does*
  match, but the hooked thunk is never called during gameplay.

### 4.3 Static pointer chains / arena shortcut

- AshesQOL chains (`[[base+0x1295B630]+0x330]`, `[[base+0x128C4B18]+0x638]`)
  resolve to **null**.
- The arena shortcut `(16 MB-aligned heap segment) + 0x122000` does **not**
  produce the player.

### 4.4 Pattern-scanning heap memory

Searching for StateVector-shaped records (`pos ≈ posPrev`, `delta = pos - posPrev`)
produces many **false positives** (zero / uninitialised records). It only worked
when the scan was restricted to a *known* player position, which is not a
general solution:

```
MATCH pos=(195.543, 65.620, 0.450)     <- correct (fixed-range scan)
MATCH pos=(0.000, 2.412, 0.000)        <- false positive
```

### 4.5 `ClientInstance::update` candidate

The function at RVA `0xE3F6DA0` (1.26.65) looks like a `ClientInstance` method
(it reads `[rcx+0x648]`, i.e. `guiData`) but is **not called per frame**, so
hooking it never fires.

---

## 5. Debugger pitfalls (learned the hard way)

- **`q` terminates the debuggee.** Use **`qd`** (quit and detach) to leave the
  game running. Even `qd` occasionally kills this GDK build on detach — assume
  the game may have to be restarted after each session.
- **Searching the whole address space is too slow.** `s -q 0 L?7fffffffffff …`
  can take minutes and freezes the game (all threads are suspended while
  attached). Restrict the range, or find the address from inside the process
  first (e.g. have the injected DLL write it to a file) and only set a
  breakpoint on that one address.
- `s -a` (string search) is much faster than `s -q` / `s -d` on huge ranges.
- The debugger has no PDB for this build, so `module!symbol+0x…` is approximate.
  Always compute RVAs yourself as `address - module_base`.
- A hardware write breakpoint on data that is only *read* will never fire; make
  the player move / look around so the value is actually rewritten.

---

## 6. Useful constants summary

| Item | Value |
|---|---|
| FMOD listener update function | RVA `0x7A7AA00` |
| Listener element: forward | `+0x14` |
| Listener element: up | `+0x20` |
| Listener element: position | `+0x2C` |
| Listener element: velocity | `+0x38` |
| `AudioSystem::fmodSystem` | `+0x50` |
| `AudioSystem` listener list head | `+0x18` |
| Hit-result producer call site | RVA `0xCCC0F1` (indirect, target unknown) |
| Hit-result caller return address | RVA `0xCCC0F7` |
| Hit result: BlockPos | three consecutive int32 |
