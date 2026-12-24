# Builds RamTray.exe from ramtray.c. Needs Python; the C compiler (Zig) comes from pip.
#   powershell -ExecutionPolicy Bypass -File .\build.ps1          build
#   powershell -ExecutionPolicy Bypass -File .\build.ps1 -Test    build and run the tests
param([switch]$Test)
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

py -3 -m pip install ziglang==0.17.1
if ($LASTEXITCODE -ne 0) { throw "pip install failed" }

if ($Test) {
    $exe = Join-Path $env:TEMP "test_ramtray.exe"
    py -3 -m ziglang cc -target x86_64-windows-gnu -O1 -municode tests/test_ramtray.c -lgdi32 -lshell32 -ladvapi32 -luser32 -o $exe
    if ($LASTEXITCODE -ne 0) { throw "test compile failed" }
    & $exe
    exit $LASTEXITCODE
}

if (Get-Process RamTray -ErrorAction SilentlyContinue) { throw "RamTray is running. Exit it from the tray first." }
$res = Join-Path $env:TEMP "ramtray.res"
py -3 -m ziglang rc ramtray.rc $res
if ($LASTEXITCODE -ne 0) { throw "resource compile failed" }
py -3 -m ziglang cc -target x86_64-windows-gnu -Os -s -municode "-Wl,--subsystem,windows" ramtray.c $res -lgdi32 -lshell32 -ladvapi32 -luser32 -o RamTray.exe
if ($LASTEXITCODE -ne 0) { throw "compile failed" }
Write-Host "Built: $PSScriptRoot\RamTray.exe" -ForegroundColor Green
