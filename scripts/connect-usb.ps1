<#
.SYNOPSIS
    Establishes ADB TCP port forwarding for TabExtend (tcp:27183 -> tcp:27183).
#>
param(
    [int]$Port = 27183,
    [string]$Serial = ""
)
$ErrorActionPreference = "Stop"

$adb = (Get-Command adb -ErrorAction SilentlyContinue).Source
if (-not $adb) { $adb = Join-Path $env:LOCALAPPDATA "Android\Sdk\platform-tools\adb.exe" }
if (-not (Test-Path $adb)) {
    Write-Error "ADB executable not found."
    exit 1
}

$adbArgs = @()
if ($Serial -ne "") { $adbArgs += @("-s", $Serial) }

$devOut = & $adb @adbArgs get-state 2>&1
if ($LASTEXITCODE -ne 0 -or ($devOut -notmatch "device")) {
    Write-Error "No authorized Android device ready. Output: $devOut"
    exit 2
}

& $adb @adbArgs forward "tcp:$Port" "tcp:$Port"
if ($LASTEXITCODE -ne 0) {
    Write-Error "Failed to establish ADB port forwarding on tcp:$Port"
    exit 3
}

$forwards = & $adb @adbArgs forward --list
Write-Host "ADB forwarding active:" -ForegroundColor Green
$forwards | ForEach-Object { Write-Host "  $_" }
