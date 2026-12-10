<#
.SYNOPSIS
    Detects ADB and connected Android devices, reporting authorization state.
#>
$ErrorActionPreference = "Stop"

function Resolve-AdbPath {
    $cmd = Get-Command adb -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $sdkAdb = Join-Path $env:LOCALAPPDATA "Android\Sdk\platform-tools\adb.exe"
    if (Test-Path $sdkAdb) { return $sdkAdb }
    return $null
}

$adb = Resolve-AdbPath
if (-not $adb) {
    Write-Error "ADB not found in PATH or $env:LOCALAPPDATA\Android\Sdk\platform-tools\adb.exe"
    exit 1
}

Write-Host "Using ADB: $adb"
$lines = & $adb devices -l 2>&1
$devices = @()
foreach ($line in $lines) {
    if ($line -match "^\s*([^\s]+)\s+(device|unauthorized|offline|recovery)\b(.*)$") {
        $devices += [PSCustomObject]@{
            Serial = $Matches[1]
            State  = $Matches[2]
            Info   = $Matches[3].Trim()
        }
    }
}

if ($devices.Count -eq 0) {
    Write-Host "No Android devices detected. Ensure USB debugging is enabled and cable supports data." -ForegroundColor Yellow
    exit 2
}

$devices | Format-Table -AutoSize
if ($devices | Where-Object { $_.State -eq "unauthorized" }) {
    Write-Host "Action required: Accept the 'Allow USB debugging' prompt on the Android tablet." -ForegroundColor Yellow
}
