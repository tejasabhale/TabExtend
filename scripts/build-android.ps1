<#
.SYNOPSIS
    Builds the TabExtend Android APK (API 16+ compatible).
#>
param(
    [ValidateSet("debug", "release")]
    [string]$Configuration = "debug"
)
$ErrorActionPreference = "Stop"

$androidDir = Join-Path $PSScriptRoot "..\android"
$sdkPath = if ($env:ANDROID_HOME) { $env:ANDROID_HOME } else { Join-Path $env:LOCALAPPDATA "Android\Sdk" }

if (-not (Test-Path (Join-Path $sdkPath "platforms"))) {
    Write-Error "Android SDK platforms not installed in $sdkPath. Run: android sdk install platforms/android-33 build-tools/33.0.2"
    exit 1
}

Push-Location $androidDir
try {
    $task = if ($Configuration -eq "release") { "assembleRelease" } else { "assembleDebug" }
    if (Test-Path ".\gradlew.bat") {
        & .\gradlew.bat $task
    } elseif (Get-Command gradle -ErrorAction SilentlyContinue) {
        & gradle $task
    } else {
        Write-Error "Neither gradlew.bat nor gradle found in PATH."
        exit 1
    }
} finally {
    Pop-Location
}
