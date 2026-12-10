<#
.SYNOPSIS
    Checks the local Windows environment for TabExtend build and runtime prerequisites.
#>
$ErrorActionPreference = "SilentlyContinue"

function Report-Tool {
    param([string]$Name, [string]$PathOrStatus, [bool]$Found)
    $tag = if ($Found) { "[OK]     " } else { "[MISSING]" }
    Write-Host "$tag $Name : $PathOrStatus"
}

Write-Host "=== TabExtend Environment Check ===" -ForegroundColor Cyan
Write-Host "OS: $([System.Environment]::OSVersion.VersionString)"
Write-Host "Arch: $env:PROCESSOR_ARCHITECTURE"

# Java
$java = Get-Command java
Report-Tool "Java" $(if ($java) { $java.Source } else { "Not in PATH" }) ([bool]$java)

# Android CLI & SDK
$androidCli = Get-Command android
Report-Tool "Android CLI" $(if ($androidCli) { $androidCli.Source } else { "Not found" }) ([bool]$androidCli)

$sdkPath = if ($env:ANDROID_HOME) { $env:ANDROID_HOME } elseif ($env:LOCALAPPDATA) { Join-Path $env:LOCALAPPDATA "Android\Sdk" } else { "" }
$sdkExists = ($sdkPath -ne "") -and (Test-Path $sdkPath)
Report-Tool "Android SDK" $(if ($sdkExists) { $sdkPath } else { "Not found" }) $sdkExists

if ($sdkExists) {
    $adbPath = Join-Path $sdkPath "platform-tools\adb.exe"
    Report-Tool "ADB" $(if (Test-Path $adbPath) { $adbPath } else { "Not found" }) (Test-Path $adbPath)
    $platforms = Get-ChildItem (Join-Path $sdkPath "platforms") | Select-Object -ExpandProperty Name
    Report-Tool "Android Platforms" $(if ($platforms) { $platforms -join ", " } else { "None installed" }) ([bool]$platforms)
    $buildTools = Get-ChildItem (Join-Path $sdkPath "build-tools") | Select-Object -ExpandProperty Name
    Report-Tool "Android Build-Tools" $(if ($buildTools) { $buildTools -join ", " } else { "None installed" }) ([bool]$buildTools)
}

# CMake & MSVC
$cmake = Get-Command cmake
Report-Tool "CMake" $(if ($cmake) { $cmake.Source } else { "Not installed" }) ([bool]$cmake)

$cl = Get-Command cl
$vsPaths = @("C:\Program Files\Microsoft Visual Studio", "C:\Program Files (x86)\Microsoft Visual Studio") | Where-Object { Test-Path $_ }
Report-Tool "Visual Studio / MSVC" $(if ($cl) { $cl.Source } elseif ($vsPaths) { $vsPaths -join ", " } else { "Not installed" }) ([bool]$cl -or [bool]$vsPaths)

# Windows SDK & WDK
$kitsRoot = "C:\Program Files (x86)\Windows Kits\10"
$hasWinSdk = Test-Path (Join-Path $kitsRoot "Include")
$hasWdk = $false
if ($hasWinSdk) {
    $wdkInc = Get-ChildItem (Join-Path $kitsRoot "Include") | Where-Object { Test-Path (Join-Path $_.FullName "um\iddcx") }
    $hasWdk = [bool]$wdkInc
}
Report-Tool "Windows 10 SDK" $(if ($hasWinSdk) { $kitsRoot } else { "Not installed" }) $hasWinSdk
Report-Tool "Windows Driver Kit (IddCx)" $(if ($hasWdk) { "Found IddCx headers" } else { "Not installed" }) $hasWdk

Write-Host "===================================" -ForegroundColor Cyan
