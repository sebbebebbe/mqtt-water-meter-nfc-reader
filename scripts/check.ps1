param(
    [string]$Fqbn = 'esp8266:esp8266:d1_mini',
    [string]$CliConfig = '.tools/arduino-cli.yaml'
)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path $PSScriptRoot -Parent
Push-Location $projectRoot
try {
    $cli = Join-Path $projectRoot '.tools/arduino-cli/arduino-cli.exe'
    $zig = Join-Path $projectRoot '.tools/zig-windows-x86_64-0.13.0/zig.exe'
    if (!(Test-Path $cli) -or !(Test-Path $zig)) {
        throw 'Local verification tools are missing. See README for standard Arduino CLI and native C++ commands.'
    }
    New-Item -ItemType Directory -Force build | Out-Null
    $previousCache = $env:ZIG_GLOBAL_CACHE_DIR
    try {
        $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $projectRoot '.tools/zig-cache'
        & $zig c++ -std=c++11 tests/decoder_test.cpp -o build/decoder_test.exe
        if ($LASTEXITCODE -ne 0) { throw 'Decoder test compilation failed' }
    } finally { $env:ZIG_GLOBAL_CACHE_DIR = $previousCache }
    & ./build/decoder_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'Decoder tests failed' }
    & $cli compile --fqbn $Fqbn --libraries ./libraries --build-path ./build/firmware --config-file $CliConfig ./water_meter
    if ($LASTEXITCODE -ne 0) { throw 'Firmware compilation failed' }
} finally { Pop-Location }
