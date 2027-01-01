# Copyright 2027 Z Emu contributors
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

# Starts the Windows app like a person who has just installed it, opens the programs of
# misc/test-programs with OpenGL and Vulkan, and keeps pictures and logs.
# An online Windows has no graphics card: the folder of Mesa holds replacements for its drivers.
# Usage: windows-check.ps1 <folder of z-emu.exe> <x64 folder of Mesa> <output folder>

param([string]$App, [string]$Mesa, [string]$Out)

$ErrorActionPreference = 'Stop'
if (-not $env:CI) { throw 'This replaces the settings of Z Emu: only for an online Windows.' }
$App = (Resolve-Path $App).Path
$Mesa = (Resolve-Path $Mesa).Path
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path
$programs = Join-Path $PSScriptRoot 'test-programs'
$data = Join-Path $env:APPDATA 'Z Emu'
$failures = @()

Add-Type -AssemblyName System.Windows.Forms, System.Drawing

# OpenGL: without a driver Windows only has version 1.1. Mesa can be installed like one.
Copy-Item "$Mesa\libgallium_wgl.dll" "$env:SystemRoot\System32\mesadrv.dll"
$drivers = 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\OpenGLDrivers\MSOGL'
New-Item $drivers -Force | Out-Null
Set-ItemProperty $drivers DLL 'mesadrv.dll'
foreach ($name in @(@('DriverVersion', 1), @('Flags', 1), @('Version', 2))) {
    Set-ItemProperty $drivers $name[0] $name[1] -Type DWord
}
$env:QT_OPENGL = 'desktop'
$env:GALLIUM_DRIVER = 'llvmpipe'
$env:QT_FORCE_STDERR_LOGGING = '1'
$env:QT_LOGGING_RULES = 'qt.qpa.gl=true'
# Vulkan: an administrator cannot choose the driver with a variable, only in the registry.
$drivers = 'HKLM:\SOFTWARE\Khronos\Vulkan\Drivers'
New-Item $drivers -Force | Out-Null
New-ItemProperty $drivers -Name "$Mesa\lvp_icd.x86_64.json" -Value 0 -PropertyType DWord -Force | Out-Null

function Get-Picture([string]$name) {
    $size = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $bitmap = New-Object System.Drawing.Bitmap $size.Width, $size.Height
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.CopyFromScreen($size.Location, [System.Drawing.Point]::Empty, $size.Size)
    $bitmap.Save("$Out\$name.png")
    $graphics.Dispose(); $bitmap.Dispose()
}

# Runs the app for a while. The renderer is 0 (no change), 1 (OpenGL) or 2 (Vulkan).
function Test-App([string]$name, [int]$renderer, [string]$program) {
    Remove-Item "$data\log" -Recurse -ErrorAction SilentlyContinue
    if ($renderer) {
        New-Item -ItemType Directory -Force "$data\config" | Out-Null
        Set-Content "$data\config\qt-config.ini" @"
[Debugging]
instant_debug_log\default=false
instant_debug_log=true

[Renderer]
graphics_api\default=false
graphics_api=$renderer
"@
    }
    $options = @{ FilePath = "$App\z-emu.exe"; PassThru = $true; RedirectStandardError = "$Out\$name.txt" }
    if ($program) { $options.ArgumentList = '"' + (Join-Path $programs $program) + '"' }
    $process = Start-Process @options
    Start-Sleep 25
    Get-Picture $name
    $process.Refresh()
    if ($process.HasExited) {
        Write-Host ("{0}: STOPPED, code 0x{1:X}" -f $name, $process.ExitCode)
        $script:failures += $name
    } else {
        $title = $process.MainWindowTitle
        Write-Host "${name}: running, window '$title'"
        # The title has the name of the running game, unless the app only shows an error.
        if ($program -and $title -notlike '*|*') { $script:failures += "$name (not started)" }
        # Close it like a person. A running game asks a question first, so end it after a moment.
        $process.CloseMainWindow() | Out-Null
        if (-not $process.WaitForExit(8000)) { $process.Kill(); $process.WaitForExit() }
    }
    if (Test-Path "$data\log") { Copy-Item "$data\log" "$Out\log-$name" -Recurse }
}

Test-App 'first-start' 0 ''
Copy-Item "$data\config\qt-config.ini" "$Out\first-config.ini" -ErrorAction SilentlyContinue
Test-App 'default-settings' 0 'lenny.3dsx'
foreach ($api in @(@('opengl', 1), @('vulkan', 2))) {
    Test-App "$($api[0])-3ds" $api[1] 'lenny.3dsx'
    Test-App "$($api[0])-gba" $api[1] 'gbatest.gba'
    Test-App "$($api[0])-nds" $api[1] 'dstest.nds'
}

# Reports of Windows about programs that stopped.
Get-WinEvent -FilterHashtable @{ LogName = 'Application'; ProviderName = 'Application Error' } `
    -ErrorAction SilentlyContinue | Where-Object Message -like '*z-emu*' |
    ForEach-Object { $_.Message } | Tee-Object "$Out\crashes.txt"

if ($failures) { Write-Host "FAILED: $($failures -join ', ')"; exit 1 }
Write-Host 'All good'
