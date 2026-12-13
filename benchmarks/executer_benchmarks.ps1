# Suite de benchmarks reproductibles HEXAL 3.0.0
# Compare honnêtement : VM IR vs Natif PE x86-64 (-O0) vs Natif PE x86-64 (-O2)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$hexal = Join-Path $root "hexal.exe"
$outDir = Join-Path $root "build\benchmarks"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

Write-Host "==========================================================" -ForegroundColor Cyan
Write-Host "     BENCHMARKS REPRODUCTIBLES — HEXAL 3.0.0 (Windows x64)" -ForegroundColor Cyan
Write-Host "==========================================================" -ForegroundColor Cyan

$benches = @("bench_calcul.hex", "bench_collections.hex", "bench_recursivite.hex")
foreach ($b in $benches) {
    $src = Join-Path $PSScriptRoot $b
    $exeO0 = Join-Path $outDir ($b.Replace(".hex", "_O0.exe"))
    $exeO2 = Join-Path $outDir ($b.Replace(".hex", "_O2.exe"))

    Write-Host "`n--- $b ---" -ForegroundColor Yellow
    $vmOut = (& $hexal lancer $src 2>&1) -join " "
    Write-Host "  VM IR       : $vmOut"

    & $hexal compiler $src --debug --sans-cache -o $exeO0 *> $null
    $o0Out = (& $exeO0 2>&1) -join " "
    Write-Host "  Natif -O0   : $o0Out"

    & $hexal compiler $src --release --sans-cache -o $exeO2 *> $null
    $o2Out = (& $exeO2 2>&1) -join " "
    Write-Host "  Natif -O2   : $o2Out"
}
