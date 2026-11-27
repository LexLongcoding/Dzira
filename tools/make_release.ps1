# Builds the plugin and makes the zip to copy to the DAW computer:
#   Elixir-VST3.zip = Elixir.vst3 + "Install Elixir.cmd" + README.txt
# Usage (from the project folder):  powershell -ExecutionPolicy Bypass -File tools\make_release.ps1 [zip path]
param([string]$Zip = "$env:USERPROFILE\Desktop\Elixir-VST3.zip")

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

cmake --build build --config Release --target Elixir_VST3
if ($LASTEXITCODE -ne 0) { throw "build failed" }

$stage = Join-Path $env:TEMP "elixir-release"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory $stage | Out-Null
Copy-Item "build\Elixir_artefacts\Release\VST3\Elixir.vst3" $stage -Recurse
Copy-Item "installer\Install Elixir.cmd" $stage
@"
Elixir - drum synthesizer (VST3, 64-bit Windows)

Install: double-click "Install Elixir.cmd" (Windows asks for permission), then rescan
plugins in your DAW. Or copy the Elixir.vst3 folder into C:\Program Files\Common Files\VST3
yourself.

Your kits, patterns and setups are saved in Documents\Elixir.
Elixir is free software under the GNU GPL v3. Its sound engine is a port of the open-source
LXR-02 drum machine firmware by Erica Synths / Sonic Potions. Elixir is not affiliated with or
endorsed by Erica Synths.
"@ | Set-Content (Join-Path $stage "README.txt") -Encoding utf8

if (Test-Path $Zip) { Remove-Item $Zip -Force }
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $Zip
Remove-Item $stage -Recurse -Force
Write-Host "made $Zip"
