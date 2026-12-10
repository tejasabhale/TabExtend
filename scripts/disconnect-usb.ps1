<#
.SYNOPSIS
    Removes ADB TCP port forwarding for TabExtend.
#>
param(
    [int]$Port = 27183,
    [string]$Serial = ""
)

$adb = (Get-Command adb -ErrorAction SilentlyContinue).Source
if (-not $adb) { $adb = Join-Path $env:LOCALAPPDATA "Android\Sdk\platform-tools\adb.exe" }
if (-not (Test-Path $adb)) { exit 0 }

$adbArgs = @()
if ($Serial -ne "") { $adbArgs += @("-s", $Serial) }

& $adb @adbArgs forward --remove "tcp:$Port" 2>&1 | Out-Null
Write-Host "Removed ADB forwarding for tcp:$Port."
