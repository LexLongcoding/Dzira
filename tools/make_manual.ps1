# Rebuilds the user manual PDF from docs/manual/manual.html (Chrome or Edge, headless).
# Screenshots first if the UI changed:
#   build\Release\elixir_uishot.exe docs\manual\img assets\factory\Kits\DEEPHOUS.SND assets\factory\Patterns\HOUSE.dzpat
# Usage (from the project folder):  powershell -ExecutionPolicy Bypass -File tools\make_manual.ps1
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$browser = @("$env:ProgramFiles\Google\Chrome\Application\chrome.exe", "${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe") |
    Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $browser) { throw "needs Google Chrome or Microsoft Edge" }
$html = "file:///" + (Join-Path $root "docs\manual\manual.html").Replace('\', '/')
$pdf = Join-Path $root "docs\manual\Dzira-Manual.pdf"
& $browser --headless=new --disable-gpu --no-pdf-header-footer --allow-file-access-from-files "--print-to-pdf=$pdf" $html | Out-Null
Write-Host "made $pdf"
