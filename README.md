# FPS

A minimal Minecraft: Bedrock Edition DLL mod that shows an in-game FPS overlay.

## Features

- FPS / Frame Time
- CPU / GPU / Memory usage
- Hardware info (CPU model, core count, GPU, VRAM)
- Font size adjustment
- Credits

## Build

Requires [xmake](https://xmake.io) and Visual Studio 2022 (Windows SDK 10.0.26100+).

```powershell
winget install xmake-io.xmake
.\build.bat
```

The output DLL is `dist\FPS\FPS.dll`.

## Usage

Put `FPS.dll` into your mod loader's `mods` folder (and `preload` if your loader uses it), then launch the game. Press `F6` to toggle the overlay.

## Credits

© LoongLy SoftWare 2026
