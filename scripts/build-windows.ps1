<#
.SYNOPSIS
    Configures and builds the TabExtend Windows C++17 application via CMake.
#>
param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release"
)
$ErrorActionPreference = "Stop"

if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    Write-Error "CMake not found. Install Visual Studio 2022 (Desktop development with C++) and CMake."
    exit 1
}

$winDir = Join-Path $PSScriptRoot "..\windows"
$buildDir = Join-Path $winDir "build"

cmake -S $winDir -B $buildDir -A x64
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

cmake --build $buildDir --config $Configuration --parallel
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Build succeeded: $buildDir\$Configuration\TabExtend.exe" -ForegroundColor Green
