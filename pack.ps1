# ============================================================
#  pack.ps1 - Build LMSS (LeviLamina client) and assemble a
#  ready-to-install mod folder + zip.
#
#  Usage:
#    .\pack.ps1                # configure + build + pack
#    .\pack.ps1 -NoBuild       # pack the existing bin\lmss output
#    .\pack.ps1 -WithSymbols   # keep lmss.pdb in the package
#
#  Install: copy the generated `lmss` folder into the game's `mods` folder
#  (or extract the zip into `mods`).
# ============================================================
[CmdletBinding()]
param(
    [switch]$NoBuild,
    [switch]$WithSymbols
)

# Do not set $ErrorActionPreference = 'Stop' globally: Windows PowerShell 5
# turns native stderr lines (xmake's prelink progress) into terminating
# NativeCommandError records even when they are redirected. Failures of native
# tools are checked explicitly via $LASTEXITCODE below.
$Root       = $PSScriptRoot
$ModName    = 'lmss'
$BinDir     = Join-Path $Root "bin\$ModName"
$DistDir    = Join-Path $Root 'dist'
$StageRoot  = Join-Path $DistDir 'lmss-client-windows-x64'
$StageMod   = Join-Path $StageRoot $ModName
$ZipPath    = Join-Path $DistDir 'lmss-client-windows-x64.zip'

function Invoke-Native([string]$File, [string[]]$Arguments) {
    $errFile = [System.IO.Path]::GetTempFileName()
    $ErrorActionPreference = 'Continue'
    try {
        & $File @Arguments 2>$errFile | Out-Host
        $code = $LASTEXITCODE
        if ($code -ne 0) {
            $err = if (Test-Path -LiteralPath $errFile) { Get-Content -LiteralPath $errFile -Raw } else { '' }
            throw "Command failed (exit $code): $File $($Arguments -join ' ')`n$err"
        }
    } finally {
        Remove-Item -LiteralPath $errFile -Force -ErrorAction SilentlyContinue
    }
}

if (-not $NoBuild) {
    # -P is required: the parent repository is also an xmake project, and the
    # current directory alone is not always chosen as the project root.
    Invoke-Native 'xmake' @('f', '-P', $Root, '-c', '-y', '-p', 'windows', '-a', 'x64', '-m', 'release', '--target_type=client')
    Invoke-Native 'xmake' @('-P', $Root)
}

$dll      = Join-Path $BinDir "$ModName.dll"
$manifest = Join-Path $BinDir 'manifest.json'
if (-not (Test-Path -LiteralPath $dll) -or -not (Test-Path -LiteralPath $manifest)) {
    throw "Missing $dll or $manifest - build first (run without -NoBuild)."
}

if (Test-Path -LiteralPath $StageRoot) {
    Remove-Item -LiteralPath $StageRoot -Recurse -Force -ErrorAction Stop
}
New-Item -ItemType Directory -Path $StageMod -Force -ErrorAction Stop | Out-Null
Copy-Item -LiteralPath $dll -Destination $StageMod -Force
Copy-Item -LiteralPath $manifest -Destination $StageMod -Force
if ($WithSymbols) {
    $pdb = Join-Path $BinDir "$ModName.pdb"
    if (Test-Path -LiteralPath $pdb) {
        Copy-Item -LiteralPath $pdb -Destination $StageMod -Force
    }
}

if (-not (Test-Path -LiteralPath $DistDir)) {
    New-Item -ItemType Directory -Path $DistDir -Force -ErrorAction Stop | Out-Null
}
if (Test-Path -LiteralPath $ZipPath) {
    Remove-Item -LiteralPath $ZipPath -Force -ErrorAction Stop
}

$tar = Join-Path $env:SystemRoot 'System32\tar.exe'
if (-not (Test-Path -LiteralPath $tar)) { throw "tar.exe not found: $tar" }
Invoke-Native $tar @('-a', '-c', '-f', $ZipPath, '-C', $StageRoot, $ModName)

$sizeKB = [math]::Round((Get-Item -LiteralPath $ZipPath).Length / 1KB, 1)
Write-Host ''
Write-Host "Mod folder: $StageMod"
Write-Host "Zip:        $ZipPath ($sizeKB KB)"
Write-Host "Install:    copy the '$ModName' folder into <game>/mods/"
