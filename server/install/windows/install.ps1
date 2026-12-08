# Installs stylus-cast-server for the current user and starts it, without a console window,
# at every sign-in. Usage: powershell -ExecutionPolicy Bypass -File install.ps1 -BuildDir <dir>
param([Parameter(Mandatory = $true)][string]$BuildDir)
$ErrorActionPreference = 'Stop'

$dest       = Join-Path $env:LOCALAPPDATA 'Programs\StylusCast'
$logDir     = Join-Path $env:LOCALAPPDATA 'StylusCast'
$log        = Join-Path $logDir 'stylus-cast.log'
$background = Join-Path $dest 'stylus-cast-background.exe'
$runKey     = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'

# Stop a running copy so its files can be replaced.
Get-Process -Name 'stylus-cast-server', 'stylus-cast-background' -ErrorAction SilentlyContinue |
    Stop-Process -Force
Start-Sleep -Milliseconds 300

New-Item -ItemType Directory -Force -Path $dest, $logDir | Out-Null
foreach ($exe in 'stylus-cast-server.exe', 'stylus-cast-background.exe') {
    Copy-Item -Force -Path (Join-Path $BuildDir $exe) -Destination $dest
}
Write-Host "Installed to $dest"

# Start at every sign-in (no administrator rights needed).
$command = "`"$background`" --log `"$log`""
Set-ItemProperty -Path $runKey -Name 'StylusCast' -Value $command
Write-Host 'Stylus-Cast server will start at every sign-in.'

# Wireless mode needs the firewall open for UDP 9000/9001; adding the rule needs administrator.
$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if ($isAdmin) {
    try { Remove-NetFirewallRule -DisplayName 'Stylus-Cast Server' -ErrorAction SilentlyContinue } catch { }
    New-NetFirewallRule -DisplayName 'Stylus-Cast Server' -Direction Inbound -Program $background `
        -Protocol UDP -LocalPort 9000, 9001 -Action Allow -Profile Any | Out-Null
    Write-Host 'Allowed UDP 9000-9001 through Windows Defender Firewall.'
} else {
    Write-Host 'For wireless mode, allow "stylus-cast-background.exe" when Windows Firewall asks'
    Write-Host '(or run this installer from an Administrator terminal to add the rule). USB mode needs nothing.'
}

Start-Process -FilePath $background -ArgumentList '--log', "`"$log`""
Write-Host "Stylus-Cast server is running in the background. Log: $log"
