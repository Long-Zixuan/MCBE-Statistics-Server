![LS](https://cdn.modrinth.com/data/5vV6tCDu/images/0ab34a46d9814be15d35213f5963814f865ed50d.png)
# LoongLy MCBE Statistics Server

A minimal Minecraft: Bedrock Edition DLL mod that shows an in-game statistics overlay.

## Features

- FPS / Frame Time
- CPU / GPU / Memory usage
- Hardware info (CPU model, core count, frequency, GPU, VRAM, memory size, vendor)
- Font size adjustment
- Credits

## Build

Requires [xmake](https://xmake.io) and Visual Studio 2022 (Windows SDK 10.0.26100+).

```powershell
winget install xmake-io.xmake
.\build.bat
```

The output DLL is `dist\LoongLyMCBEStatisticsServer\LoongLyMCBEStatisticsServer.dll`.

## Usage

Put `LoongLyMCBEStatisticsServer.dll` into your mod loader's `mods` folder (and `preload` if your loader uses it), then launch the game. Press `F6` to toggle the overlay.

