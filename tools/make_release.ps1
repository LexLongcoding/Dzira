# Builds the plugin and makes the zip to copy to the DAW computer:
#   Dzira-VST3.zip = Dzira.vst3 + "Install Dzira.cmd" + README.txt
# Usage (from the project folder):  powershell -ExecutionPolicy Bypass -File tools\make_release.ps1 [zip path]
param([string]$Zip = "$env:USERPROFILE\Desktop\Dzira-VST3.zip")

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

cmake --build build --config Release --target Elixir_VST3
if ($LASTEXITCODE -ne 0) { throw "build failed" }

$stage = Join-Path $env:TEMP "elixir-release"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory $stage | Out-Null
Copy-Item "build\Elixir_artefacts\Release\VST3\Dzira.vst3" $stage -Recurse
Copy-Item "installer\Install Dzira.cmd" $stage
@"
Dzira - drum synthesizer (VST3, 64-bit Windows). Formerly called "Elixir".

Install: double-click "Install Dzira.cmd" (Windows asks for permission), then rescan
plugins in your DAW. Or copy the Dzira.vst3 folder into C:\Program Files\Common Files\VST3
yourself, and delete an old Elixir.vst3 there (it is the same plugin under its earlier name).
Projects saved with Elixir open with Dzira.

Your kits, patterns and setups are saved in Documents\Dzira.
Dzira is free software under the GNU GPL v3. Its sound engine is a port of the open-source
LXR-02 drum machine firmware by Erica Synths / Sonic Potions. Dzira is not affiliated with or
endorsed by Erica Synths.
"@ | Set-Content (Join-Path $stage "README.txt") -Encoding utf8

if (Test-Path $Zip) { Remove-Item $Zip -Force }
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $Zip
Remove-Item $stage -Recurse -Force
Write-Host "made $Zip"
