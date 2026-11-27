<#
.SYNOPSIS
    Builds Vicarius in Release mode, verifies static MinGW linking, and packages
    both the Portable ZIP and Inno Setup Windows Installer into dist\.
#>

$ErrorActionPreference = 'Stop'
$ProjectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $ProjectRoot

$Version = '1.0.0'
$DistDir = Join-Path $ProjectRoot 'dist'
$BuildDir = Join-Path $ProjectRoot 'build'
$ExePath = Join-Path $BuildDir 'Vicarius.exe'
$PortableZip = Join-Path $DistDir "Vicarius-Portable-v$Version.zip"
$SetupExe = Join-Path $DistDir "Vicarius-Setup-v$Version.exe"
$IssPath = Join-Path $ProjectRoot 'installer\vicarius.iss'

Write-Host '=== [1/5] Stopping any running Vicarius instances ===' -ForegroundColor Cyan
$running = Get-Process -Name 'Vicarius' -ErrorAction SilentlyContinue
if ($running) {
    $running | Stop-Process -Force
    Start-Sleep -Milliseconds 500
    Write-Host 'Stopped running Vicarius.exe process.' -ForegroundColor Yellow
} else {
    Write-Host 'No running Vicarius.exe process found.' -ForegroundColor DarkGray
}

Write-Host '=== [2/5] Configuring and building Release (offline) ===' -ForegroundColor Cyan
cmake -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
if ($LASTEXITCODE -ne 0) {
    throw "CMake configure failed with exit code $LASTEXITCODE."
}

cmake --build build
if ($LASTEXITCODE -ne 0) {
    throw "CMake build failed with exit code $LASTEXITCODE."
}

if (-not (Test-Path $ExePath)) {
    throw "Expected binary not found at $ExePath"
}

Write-Host '=== [3/5] Verifying standalone DLL dependencies ===' -ForegroundColor Cyan
$dllLines = objdump -p $ExePath | Select-String 'DLL Name'
$dllLines | ForEach-Object { Write-Host $_.Line.Trim() -ForegroundColor DarkGray }

$forbidden = $dllLines | Where-Object { $_.Line -match 'libstdc\+\+|libgcc|libwinpthread' }
if ($forbidden) {
    Write-Warning 'Detected non-Windows MinGW runtime DLL dependencies:'
    $forbidden | ForEach-Object { Write-Warning $_.Line.Trim() }
} else {
    Write-Host 'OK: Zero external MinGW DLL dependencies detected.' -ForegroundColor Green
}

Write-Host '=== [4/5] Creating Portable ZIP package ===' -ForegroundColor Cyan
if (-not (Test-Path $DistDir)) {
    New-Item -ItemType Directory -Path $DistDir | Out-Null
}

$StagingDir = Join-Path $DistDir '_portable_staging'
if (Test-Path $StagingDir) {
    Remove-Item -Path $StagingDir -Recurse -Force
}
New-Item -ItemType Directory -Path $StagingDir | Out-Null

Copy-Item -Path $ExePath -Destination (Join-Path $StagingDir 'Vicarius.exe') -Force
New-Item -ItemType File -Path (Join-Path $StagingDir 'portable.flag') -Force | Out-Null

$ReadmeContent = @"
Vicarius v$Version (Portable Edition)
======================================

Quick Controls
--------------
- Left Stick: Mouse cursor (Desktop Mode) / WASD (Game Mode)
- Right Stick: Smooth scroll (Desktop Mode) / 3D camera look (Game Mode)
- Right Trigger (RT): Left Click | Left Trigger (LT): Right Click
- LB + RB + Start: Pause / Resume controller input
- LB + RB + Back: Switch between Desktop Mode and Game Mode
- System Tray Icon: Left-click to open console, right-click for quick actions

Portable Mode
-------------
The presence of `portable.flag` next to `Vicarius.exe` keeps `vicarius.ini`
in this folder. Delete `portable.flag` if you want Vicarius to store settings
in `%APPDATA%\Vicarius\vicarius.ini` instead.

Troubleshooting
---------------
- Controller not detected: Ensure your Xbox/PlayStation/SDL-compatible controller
  is connected via USB or Bluetooth before or after launching Vicarius.
- Admin/UAC windows: If you need to control elevated apps (e.g. Task Manager),
  run `Vicarius.exe` as Administrator.
- Single instance: Launching `Vicarius.exe` again will bring up the existing
  console window instead of starting a duplicate process.
"@
Set-Content -Path (Join-Path $StagingDir 'README.txt') -Value $ReadmeContent -Encoding UTF8

$OflLicense = Join-Path $ProjectRoot 'assets\fonts\OFL.txt'
if (Test-Path $OflLicense) {
    Copy-Item -Path $OflLicense -Destination (Join-Path $StagingDir 'Agdasima-OFL-License.txt') -Force
} else {
    Write-Warning "OFL license file not found at $OflLicense"
}

if (Test-Path $PortableZip) {
    Remove-Item -Path $PortableZip -Force
}
Compress-Archive -Path (Join-Path $StagingDir '*') -DestinationPath $PortableZip -CompressionLevel Optimal -Force
Remove-Item -Path $StagingDir -Recurse -Force

Write-Host '=== [5/5] Compiling Inno Setup installer ===' -ForegroundColor Cyan
$IsccCandidates = @(
    "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
    "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe"
)
$IsccPath = $IsccCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1

if (-not $IsccPath) {
    $cmd = Get-Command 'ISCC.exe' -ErrorAction SilentlyContinue
    if ($cmd) {
        $IsccPath = $cmd.Source
    }
}

if ($IsccPath) {
    & $IsccPath $IssPath
    if ($LASTEXITCODE -ne 0) {
        throw "ISCC.exe failed with exit code $LASTEXITCODE."
    }
} else {
    Write-Warning 'Inno Setup 6 (ISCC.exe) was not found.'
    Write-Host 'Install Inno Setup 6 from https://jrsoftware.org/isinfo.php or via winget:' -ForegroundColor Yellow
    Write-Host '  winget install JRSoftware.InnoSetup' -ForegroundColor Yellow
    Write-Host "Skipping $SetupExe generation." -ForegroundColor Yellow
}

Write-Host ''
Write-Host '=== Package Summary ===' -ForegroundColor Green
if (Test-Path $PortableZip) {
    $zipMb = [Math]::Round((Get-Item $PortableZip).Length / 1MB, 2)
    Write-Host "Portable ZIP : $PortableZip ($zipMb MB)"
}
if (Test-Path $SetupExe) {
    $exeMb = [Math]::Round((Get-Item $SetupExe).Length / 1MB, 2)
    Write-Host "Setup EXE    : $SetupExe ($exeMb MB)"
}
