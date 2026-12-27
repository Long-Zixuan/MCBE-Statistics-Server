# LMSS — LeviLamina 客户端移植版

这是 [LoongLy MCBE Statistics Server](https://github.com/Long-Zixuan/MCBE-Statistics-Server/blob/Windows/README.md) 的 **LeviLamina 客户端模组** 移植版：
原来的游戏内统计悬浮窗（FPS / 帧时间 / CPU / GPU / 内存、硬件信息、字号设置、Credits）
都保留，界面代码、主题、Inter 字体和配置格式沿用原版。

## 和原版的区别

| 项目 | 原版 | Levi 移植版 |
| --- | --- | --- |
| 加载方式 | 注入 DLL（`DllMain` 启动线程） | LeviLamina 原生模组：`LL_REGISTER_MOD` + `manifest.json` |
| 入口 | `LoongLyMCBEStatisticsServer.dll` | `lmss.dll`（导出 `ll_mod_load`） |
| 渲染 | kiero + safetyhook 挂 Present，D3D11On12 + ImGui | 沿用 D3D11On12 + ImGui，改用 LeviLamina 内存 Hook API 挂 DXGI / D3D12 |
| 配置 | `%APPDATA%\BetterRenderDragon\LMSS.json` | `mods/lmss/config/LMSS.json` |
| 日志 | `%APPDATA%\BetterRenderDragon\logs.txt` | `mods/lmss/data/logs.txt`，同时写入 LeviLamina 日志 |
| 输入拦截 | 字节特征码 Hook 游戏鼠标处理函数 | LeviLamina `MouseInputEvent`（ImGui 捕获鼠标时取消事件） |
| GameData（坐标/朝向/速度/指向目标） | 特征码 Hook FMOD 监听器 | 用 LeviLamina API 读取 `ClientInstance` / `LocalPlayer` / `HitResult`，速度由坐标差计算 |

依赖只需要 LeviLamina 26.60.x 客户端；不再需要 MinHook、libhat、safetyhook、kiero 这些包。

## 构建

要求：xmake 3.x、Visual Studio 2022（MSVC 工具链 + Windows SDK 10.0.26100）、
LLVM（`clang-cl`）、网络（首次拉取 xmake 包）。

```powershell
xmake f -P . -c -y -p windows -a x64 -m release --target_type=client
xmake -P .
```

构建产物在 `bin\lmss\`：`lmss.dll`、`lmss.pdb` 和模组打包器生成的 `manifest.json`。

一键构建并打包：

```powershell
.\pack.ps1
# 或者不重新构建： .\pack.ps1 -NoBuild
```

打包结果：

- `dist\lmss-client-windows-x64\lmss\` — 可直接拷贝的模组目录
- `dist\lmss-client-windows-x64.zip` — 压缩包，解压到游戏目录的 `mods\` 下即可

## 安装

把 `lmss` 文件夹放到安装了 LeviLamina 的游戏目录的 `mods\` 下：

```
<游戏目录>/
└── mods/
    └── lmss/
        ├── manifest.json
        └── lmss.dll
```

或者把 `lmss-client-windows-x64.zip` 直接解压到 `mods\`（压缩包根目录已经是 `lmss/`）。

启动游戏后，LoongLy 统计窗口（标题 `LMSS`）会默认显示在屏幕右上角：

- `F3`（可在 `LMSS.json` 的 `uiKey` 中改成其他 ImGuiKey 值）显示/隐藏整个悬浮窗
- 菜单 `Windows → Font size` 调整字号（0.5–4.0）
- 菜单 `Settings → Show Game Data` 打开后显示坐标、Yaw/Pitch、速度与当前指向目标的 ID（方块或实体；没有目标时显示 `Hit: N/A`）
- `Hardware info` 打开 CPU / GPU / 内存信息窗口
- `Credits` 打开版本信息

配置文件首次运行生成在 `mods\lmss\config\LMSS.json`，修改后约 3 秒自动保存。
如需沿用原版设置，可以把旧的 `LMSS.json` 复制到该位置（字段相同）。

## 目标版本

构建目标为 **Minecraft Bedrock 26.60.x 客户端 / LeviLamina 26.60.x**（`xmake.lua` 固定
`levilamina 26.60.14`，对应 `bedrock-runtime-data 26.60.5`）。LeviLamina 版本必须与游戏版本匹配。

## 源码结构

```
.
├── xmake.lua                  xmake 工程（levilamina / imgui / nlohmann_json）
├── manifest.json              LeviLamina 模组清单（占位符由 modpacker 填充）
├── resources.rc               内嵌 Inter 字体（资源 101/TTF）+ 版本信息
├── resources/Inter_24pt-Regular.ttf
├── pack.ps1                   构建 + 打包脚本
└── src/
    ├── Global.h / Version.h
    ├── mod/LMSS.{h,cpp}       LeviLamina 模组入口、生命周期、鼠标输入事件；
    │                          在 AfterUIRenderEvent 中初始化渲染（不创建后台线程）
    ├── api/Logger.{h,cpp}     日志（转发到 LeviLamina logger + 本地 logs.txt）
    ├── imgui/ImGuiHooks.{h,cpp}  DXGI Present/Present1/ResizeBuffers(1) 与
    │                             D3D12 ExecuteCommandLists Hook，ImGui 渲染
    └── gui/
        ├── GUI.{h,cpp}        原版 ImGui 界面（主题、主窗口、菜单、Credits）
        ├── HardwareInfo.{h,cpp} 原版硬件/占用率采集（DXGI、PDH、WMI、注册表）
        ├── Options.{h,cpp}    原版配置读写（JSON）
        └── GameData.{h,cpp}   通过 LeviLamina API 读取坐标、朝向与当前指向目标；速度由坐标差计算
```

## 说明与限制

- 仅支持 **Windows x64 客户端**（LeviLamina Client）；本模组会 Hook 游戏渲染线程的
  DXGI SwapChain，专用服务器（BDS）没有意义。
- 已在 LeviLamina 26.60.13 客户端 + Minecraft 基岩版 1.26.60.05（Windows x64）上实测；
  若进游戏后悬浮窗没有出现，先看 `mods\lmss\data\logs.txt`：其中会记录窗口查找、
  各个 Hook 和 D3D11On12 设备初始化的结果。
- GameData 现在通过 LeviLamina 的客户端 API 实现：位置/朝向来自 `LocalPlayer`，
  当前指向目标来自 `ClientInstance::getLatestHitResult()`：方块显示类型名与数字 ID，
  实体显示 `Actor` 类型名与 `ActorType` 值，界面显示 `Hit: minecraft:stone (id 1)` 形式，
  没有指向任何目标时显示 `Hit: N/A`；不在世界中时仍显示 `Game Data: N/A`。
- 启用/禁用模组按 LeviLamina 正常生命周期实现；不建议在游戏运行中强制卸载 DLL。
- 渲染器初始化在 LeviLamina 的 `AfterUIRenderEvent`（游戏自己的线程）中完成，不创建
  额外后台线程；禁用模组时会移除事件监听、鼠标监听和全部 DXGI Hook，游戏可正常退出。

## 许可

沿用原项目的 GNU AGPL v3.0，见 [LICENSE](LICENSE)。
界面代码来自原 LMSS 项目（其渲染思路基于 MCBE-DLL-Menu，CC BY 4.0）。
