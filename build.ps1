<#
.SYNOPSIS
    LoongLy MCBE Statistics Server 构建打包脚本（Windows DLL）

.DESCRIPTION
    优先使用 xmake；未安装 xmake 时回退到 CMake。
    构建完成后将 DLL 收集到 dist\ 目录，可选生成 zip，并同步到游戏目录。

.EXAMPLE
    .\build.ps1              # 自动选择工具，Release 构建并打包到 dist\
.EXAMPLE
    .\build.ps1 -Tool xmake  # 强制使用 xmake
.EXAMPLE
    .\build.ps1 -Zip         # 额外生成 zip 压缩包
.EXAMPLE
    .\build.ps1 -NoDeploy    # 构建打包但不复制到游戏目录
#>
[CmdletBinding()]
param(
    [ValidateSet('auto', 'xmake', 'cmake')]
    [string]$Tool = 'auto',

    [ValidateSet('Release', 'Debug')]
    [string]$Config = 'Release',

    [switch]$Zip,
    [switch]$NoDeploy
)

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $Root

$DllName = 'LoongLyMCBEStatisticsServer.dll'
$Dist    = Join-Path $Root 'dist'
$OutDir  = Join-Path $Dist 'LoongLyMCBEStatisticsServer'

# 游戏目录（用于自动部署到 mods + preload；按你的启动器路径修改）
$GameRoot = 'D:\Software  LZX\MCBE\bedrock_versions\26.50'

function Test-Cmd([string]$Name) {
    return [bool](Get-Command $Name -ErrorAction SilentlyContinue)
}

function Get-CmakeMajor([string]$CmakePath) {
    $v = & $CmakePath --version 2>$null | Select-Object -First 1
    if ($v -match 'version\s+(\d+)\.(\d+)') { return [int]$Matches[1] }
    return 0
}

function Get-Version {
    $h = Join-Path $Root 'src\Version.h'
    if (Test-Path $h) {
        $content = Get-Content $h -Raw
        if ($content -match 'BetterRDVersion\s+"([^"]+)"') { return $Matches[1] }
    }
    return 'unknown'
}

function Get-LatestWinSDK {
    $sdkRoot = 'C:\Program Files (x86)\Windows Kits\10\Include'
    if (Test-Path $sdkRoot) {
        $versions = Get-ChildItem $sdkRoot -Directory |
            Where-Object { $_.Name -match '^10\.0\.\d+\.\d+$' } |
            Sort-Object { [version]$_.Name } -Descending
        if ($versions) { return $versions[0].Name }
    }
    return $null
}

# ---------- 1. 选择构建工具 ----------
$useTool = $Tool
if ($useTool -eq 'auto') {
    if (Test-Cmd 'xmake') { $useTool = 'xmake' }
    elseif (Test-Cmd 'cmake') { $useTool = 'cmake' }
    else {
        Write-Host '未检测到 xmake 或 cmake。' -ForegroundColor Red
        Write-Host '推荐安装 xmake：  winget install xmake-io.xmake' -ForegroundColor Yellow
        Write-Host '安装后重新打开终端再运行本脚本。' -ForegroundColor Yellow
        exit 1
    }
}

if ($useTool -eq 'xmake' -and -not (Test-Cmd 'xmake')) {
    Write-Host '未找到 xmake。请先安装：  winget install xmake-io.xmake' -ForegroundColor Red
    exit 1
}
if ($useTool -eq 'cmake' -and -not (Test-Cmd 'cmake')) {
    Write-Host '未找到 cmake。请先安装 CMake (>= 4.1)。' -ForegroundColor Red
    exit 1
}

Write-Host '==================================================' -ForegroundColor Cyan
Write-Host ' LoongLy MCBE Statistics Server 打包' -ForegroundColor Cyan
Write-Host " 工具: $useTool   配置: $Config" -ForegroundColor Cyan
Write-Host '==================================================' -ForegroundColor Cyan

# ---------- 2. 构建 ----------
$dll = $null
if ($useTool -eq 'xmake') {
    $sdkver = Get-LatestWinSDK
    $cfgArgs = @('-p', 'windows', '-m', $Config.ToLowerInvariant())
    if ($sdkver) { $cfgArgs += "--vs_sdkver=$sdkver" }
    $cfgArgs += '-y'
    & xmake f @cfgArgs
    if ($LASTEXITCODE -ne 0) { throw "xmake 配置失败 (exit $LASTEXITCODE)" }
    & xmake
    if ($LASTEXITCODE -ne 0) { throw "xmake 构建失败 (exit $LASTEXITCODE)" }

    $dll = Get-ChildItem -Path (Join-Path $Root 'build') -Recurse -Filter $DllName -ErrorAction SilentlyContinue |
           Sort-Object LastWriteTime -Descending | Select-Object -First 1
}
else {
    $cmakePath = (Get-Command cmake).Source
    $major = Get-CmakeMajor $cmakePath
    $cmakeVer = (& $cmakePath --version | Select-Object -First 1)
    if ($major -lt 4) {
        Write-Host "错误：当前 cmake 版本过低（$cmakeVer），项目要求 CMake >= 4.1。" -ForegroundColor Red
        Write-Host '建议改用 xmake：  winget install xmake-io.xmake' -ForegroundColor Yellow
        Write-Host '或升级 CMake 到 4.1 以上后重试。' -ForegroundColor Yellow
        exit 1
    }

    $buildDir = Join-Path $Root 'build'
    & cmake -S $Root -B $buildDir -G 'Visual Studio 17 2022' -A x64
    if ($LASTEXITCODE -ne 0) { throw "cmake 配置失败 (exit $LASTEXITCODE)" }
    & cmake --build $buildDir --config $Config
    if ($LASTEXITCODE -ne 0) { throw "cmake 构建失败 (exit $LASTEXITCODE)" }

    $dll = Get-ChildItem -Path $buildDir -Recurse -Filter $DllName -ErrorAction SilentlyContinue |
           Sort-Object LastWriteTime -Descending | Select-Object -First 1
}

if (-not $dll) { throw "未找到编译产物 $DllName" }

# ---------- 3. 收集到 dist ----------
if (Test-Path $OutDir) { Remove-Item $OutDir -Recurse -Force }
New-Item -ItemType Directory -Path $OutDir -Force | Out-Null
Copy-Item $dll.FullName -Destination (Join-Path $OutDir $DllName)
Write-Host ("已复制: {0}  ->  {1}" -f $dll.FullName, (Join-Path $OutDir $DllName)) -ForegroundColor Green

# ---------- 4. 自动部署到游戏目录（mods + preload） ----------
if (-not $NoDeploy -and $GameRoot -and (Test-Path $GameRoot)) {
    $deployDirs = @(
        (Join-Path $GameRoot 'config\BedrockBoot2\mods'),
        (Join-Path $GameRoot 'preload')
    )
    foreach ($dir in $deployDirs) {
        if (Test-Path $dir) {
            try {
                Copy-Item (Join-Path $OutDir $DllName) (Join-Path $dir $DllName) -Force -ErrorAction Stop
                Write-Host "已部署: $dir\$DllName" -ForegroundColor Green
            }
            catch {
                Write-Host "部署失败(游戏可能正在运行): $dir\$DllName" -ForegroundColor Yellow
            }
        }
    }
}

# ---------- 5. 可选 zip ----------
if ($Zip) {
    $version = Get-Version
    $zipPath = Join-Path $Dist "LoongLyMCBEStatisticsServer-$version.zip"
    if (Test-Path $zipPath) { Remove-Item $zipPath -Force }
    Compress-Archive -Path (Join-Path $OutDir '*') -DestinationPath $zipPath
    Write-Host "已打包: $zipPath" -ForegroundColor Green
}

Write-Host ''
Write-Host "完成！产物目录：$OutDir" -ForegroundColor Yellow
