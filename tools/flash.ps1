<#
.SYNOPSIS
  Build (optional) and flash the STM32F103 firmware through an ST-Link,
  using the tools PlatformIO installs under %USERPROFILE%\.platformio\packages.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File tools\flash.ps1 -Build
  powershell -ExecutionPolicy Bypass -File tools\flash.ps1 -Method openocd

.NOTES
  - st-flash writes firmware.bin at 0x08000000 and erases only the pages it
    writes, so the config page at 0x0800FC00 is kept.
  - The OpenOCD method sets CPUTAPID 0 so that Blue Pills fitted with a
    CKS32F103 clone (different SWD IDCODE) are accepted too.
#>
param(
    [ValidateSet("stlink", "openocd")]
    [string]$Method = "stlink",
    [switch]$Build,
    [switch]$Probe
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$pkgs = Join-Path $env:USERPROFILE ".platformio\packages"
$outDir = Join-Path $root "build\firmware\firmware"
$elf = Join-Path $outDir "firmware.elf"
$bin = Join-Path $outDir "firmware.bin"

function Get-PioTool([string]$pkg, [string]$exe) {
    $p = Join-Path $pkgs "$pkg\$exe"
    if (-not (Test-Path $p)) {
        throw "$p not found. Install it with: pio pkg install -g -t platformio/$pkg"
    }
    return $p
}

$stInfo = Get-PioTool "tool-stlink" "bin\st-info.exe"
if ($Probe) {
    & $stInfo --probe
    exit $LASTEXITCODE
}

if ($Build) {
    if (-not $env:ARM_TOOLCHAIN_DIR) {
        $env:ARM_TOOLCHAIN_DIR = (Split-Path -Parent (Get-PioTool "toolchain-gccarmnoneeabi" "bin\arm-none-eabi-gcc.exe")) -replace '\\', '/'
    }
    Push-Location $root
    try {
        cmake --preset firmware
        if ($LASTEXITCODE -ne 0) { throw "cmake configure failed" }
        cmake --build --preset firmware
        if ($LASTEXITCODE -ne 0) { throw "firmware build failed" }
    } finally { Pop-Location }
}

if (-not (Test-Path $elf)) { throw "$elf not found - run with -Build first" }

if ($Method -eq "stlink") {
    $stFlash = Get-PioTool "tool-stlink" "bin\st-flash.exe"
    & $stFlash --reset write $bin 0x08000000
} else {
    $openocd = Get-PioTool "tool-openocd" "bin\openocd.exe"
    $scripts = (Join-Path $pkgs "tool-openocd\scripts") -replace '\\', '/'
    $elfTcl = $elf -replace '\\', '/'
    & $openocd -s $scripts -f interface/stlink.cfg -c "set CPUTAPID 0" `
        -f target/stm32f1x.cfg -c "program {$elfTcl} verify reset exit"
}
if ($LASTEXITCODE -ne 0) { throw "flashing failed (exit $LASTEXITCODE)" }
Write-Host "Flashed. Open the UART at 115200 8N1 (e.g. python tools\uart_test.py COMx)."
