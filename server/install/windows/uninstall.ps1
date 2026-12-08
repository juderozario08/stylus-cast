# Stops stylus-cast-server, removes its sign-in entry and the installed files.
$ErrorActionPreference = 'Stop'

Get-Process -Name 'stylus-cast-server', 'stylus-cast-background' -ErrorAction SilentlyContinue |
    Stop-Process -Force
Start-Sleep -Milliseconds 300

Remove-ItemProperty -Path 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -Name 'StylusCast' `
    -ErrorAction SilentlyContinue
Remove-Item -Recurse -Force -ErrorAction SilentlyContinue `
    -Path (Join-Path $env:LOCALAPPDATA 'Programs\StylusCast'), (Join-Path $env:LOCALAPPDATA 'StylusCast')
try { Remove-NetFirewallRule -DisplayName 'Stylus-Cast Server' -ErrorAction SilentlyContinue } catch { }

Write-Host 'Stylus-Cast server uninstalled.'
