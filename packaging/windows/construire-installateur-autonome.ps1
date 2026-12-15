param(
    [string]$OutputExe = "",
    [string]$QtDir = "",
    [string]$CertPath = "",
    [string]$CertPassword = "",
    [string]$TimestampUrl = "http://timestamp.digicert.com",
    [switch]$SansQt
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$Ver = (Get-Content (Join-Path $RepoRoot "VERSION") -Raw).Trim()
if (-not $Ver) { throw "Fichier VERSION introuvable ou vide." }
if (-not $OutputExe) {
    $OutputExe = Join-Path $RepoRoot "distribution\windows\HEXAL-$Ver-Setup.exe"
}
if (-not $QtDir -and -not $SansQt) {
    if ($env:HEXAL_QT_DIR) { $QtDir = $env:HEXAL_QT_DIR }
    elseif (Test-Path "C:\Qt\6.8.3\msvc2022_64") { $QtDir = "C:\Qt\6.8.3\msvc2022_64" }
}

Write-Host "===================================================================" -ForegroundColor Cyan
Write-Host "  CONSTRUCTION DE L'INSTALLATEUR AUTONOME HEXAL-$Ver-Setup.exe" -ForegroundColor Cyan
Write-Host "  (Sans droits administrateur • asInvoker • Français intégral)" -ForegroundColor Cyan
Write-Host "===================================================================" -ForegroundColor Cyan

$StubExe = Join-Path $RepoRoot "build\Release\HEXAL-$Ver-Setup.exe"
if (-not (Test-Path $StubExe)) {
    throw "Stub introuvable : $StubExe. Compilez d'abord avec CMake (target hexal_setup)."
}

$StageRoot = Join-Path $env:TEMP ("hexal_3_1_stage_" + [guid]::NewGuid().ToString("N").Substring(0, 8))
$PayloadZip = Join-Path $env:TEMP ("hexal_3_1_payload_" + [guid]::NewGuid().ToString("N").Substring(0, 8) + ".zip")

try {
    New-Item -ItemType Directory -Path $StageRoot -Force | Out-Null

    # 1. Core compiler + optional modular DLLs
    Copy-Item (Join-Path $RepoRoot "hexal.exe") $StageRoot -Force
    if (Test-Path (Join-Path $RepoRoot "hexal_qt6.dll")) { Copy-Item (Join-Path $RepoRoot "hexal_qt6.dll") $StageRoot -Force }
    if (Test-Path (Join-Path $RepoRoot "hexal_3d.dll"))  { Copy-Item (Join-Path $RepoRoot "hexal_3d.dll") $StageRoot -Force }

    # Sign inner binaries if a real certificate is provided
    $SignScript = Join-Path $PSScriptRoot "signer-authenticode.ps1"
    if ((Test-Path $SignScript) -and ($CertPath -or $env:HEXAL_SIGN_PFX)) {
        foreach ($bin in @("hexal.exe", "hexal_qt6.dll", "hexal_3d.dll")) {
            $bp = Join-Path $StageRoot $bin
            if (Test-Path $bp) {
                & $SignScript -Fichier $bp -CertPath $CertPath -CertPassword $CertPassword -TimestampUrl $TimestampUrl
            }
        }
    }

    # 2. Deploy minimal self-contained Qt 6 + OpenGL + QML + SQLite runtime into qt/
    $QtStage = Join-Path $StageRoot "qt"
    New-Item -ItemType Directory -Path $QtStage -Force | Out-Null
    $WinDeploy = if ($QtDir -and -not $SansQt) { Join-Path $QtDir "bin\windeployqt.exe" } else { "" }
    if ($WinDeploy -and (Test-Path $WinDeploy)) {
        Write-Host "[1/4] Déploiement minimal Qt 6 (Widgets, Quick/QML, SQLite, Multimedia, OpenGL)..." -ForegroundColor Yellow
        $QmlScanDir = Join-Path $RepoRoot "applications\hexal_dashboard\ressources"
        if (Test-Path (Join-Path $StageRoot "hexal_qt6.dll")) {
            $argsQt = @("--release", "--no-translations", "--no-opengl-sw", "--no-system-d3d-compiler", "--dir", $QtStage)
            if (Test-Path $QmlScanDir) { $argsQt += @("--qmldir", $QmlScanDir) }
            $argsQt += (Join-Path $StageRoot "hexal_qt6.dll")
            & $WinDeploy @argsQt | Out-Null
        }
        if (Test-Path (Join-Path $StageRoot "hexal_3d.dll")) {
            & $WinDeploy --release --no-translations --no-opengl-sw --no-system-d3d-compiler --dir $QtStage (Join-Path $StageRoot "hexal_3d.dll") | Out-Null
        }
        # Ensure offscreen platform plugin + VC++ /MD runtime DLLs for clean Windows machines
        $OffscreenSrc = Join-Path $QtDir "plugins\platforms\qoffscreen.dll"
        $PlatDst = Join-Path $QtStage "platforms"
        New-Item -ItemType Directory -Path $PlatDst -Force | Out-Null
        if (Test-Path $OffscreenSrc) {
            Copy-Item $OffscreenSrc (Join-Path $PlatDst "qoffscreen.dll") -Force
        }
        foreach ($vcDll in @("vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll")) {
            $sysDll = Join-Path $env:WINDIR "System32\$vcDll"
            if (Test-Path $sysDll) { Copy-Item $sysDll (Join-Path $QtStage $vcDll) -Force }
        }
    } elseif ($SansQt) {
        Write-Host "[1/4] Mode compact (-SansQt) : runtime Qt 6 omis de cette archive." -ForegroundColor Yellow
    } else {
        Write-Warning "windeployqt.exe introuvable : l'installateur sera sans runtime Qt 6 embarqué."
    }

    # 3. Bundle docs, examples, applications, benchmarks, AI context & VS Code extension
    Write-Host "[2/4] Copie des exemples, applications, documentation, contexte IA et extension VS Code..." -ForegroundColor Yellow
    foreach ($sub in @("exemples", "applications", "benchmarks", "docs")) {
        $srcSub = Join-Path $RepoRoot $sub
        if (Test-Path $srcSub) {
            $dstSub = Join-Path $StageRoot $sub
            Copy-Item $srcSub $dstSub -Recurse -Force
            Get-ChildItem $dstSub -Directory -Recurse -ErrorAction SilentlyContinue |
                Where-Object { $_.Name -in @("dist", ".hexal_cache", "build") } |
                Remove-Item -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
    $VsDst = Join-Path $StageRoot "vscode-hexal"
    New-Item -ItemType Directory -Path $VsDst -Force | Out-Null
    foreach ($vf in @("hexal-language-$Ver.vsix", "installer-extension.bat", "README.md")) {
        $vp = Join-Path $RepoRoot "vscode-hexal\$vf"
        if (Test-Path $vp) { Copy-Item $vp $VsDst -Force }
    }
    $ModTestsSrc = Join-Path $RepoRoot "tests\modules"
    if (Test-Path $ModTestsSrc) {
        $ModTestsDst = Join-Path $StageRoot "tests\modules"
        New-Item -ItemType Directory -Path (Split-Path $ModTestsDst -Parent) -Force | Out-Null
        Copy-Item $ModTestsSrc $ModTestsDst -Recurse -Force
    }
    foreach ($rf in @("README.md", "INSTALLATION.md", "CHANGELOG.md", "MIGRATION_2_VERS_3.md", "CONTRIBUER.md", "VERSION", "HEXAL_AI_CONTEXT.md", "HEXAL_MODULES_AUDIT.md", "HEXAL_MODULES_REPORT.json", "AGENTS.md")) {
        $rp = Join-Path $RepoRoot $rf
        if (Test-Path $rp) { Copy-Item $rp $StageRoot -Force }
    }

    # 4. Create ZIP archive of staged payload using .NET ZipFile
    Write-Host "[3/4] Compression de la charge autonome HEXAL $Ver..." -ForegroundColor Yellow
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [System.IO.Compression.ZipFile]::CreateFromDirectory($StageRoot, $PayloadZip, [System.IO.Compression.CompressionLevel]::Optimal, $false)

    # 5. Concatenate Stub + Payload ZIP + 24-byte HX3ZIP00 trailer
    Write-Host "[4/4] Assemblage de l'installateur autonome ($OutputExe)..." -ForegroundColor Yellow
    $outParent = Split-Path $OutputExe -Parent
    if ($outParent -and -not (Test-Path $outParent)) { New-Item -ItemType Directory -Path $outParent -Force | Out-Null }

    $stubBytes = [System.IO.File]::ReadAllBytes($StubExe)
    $zipInfo = Get-Item $PayloadZip
    $offset = [uint64]$stubBytes.LongLength
    $zipLen = [uint64]$zipInfo.Length

    $fsOut = [System.IO.File]::Open($OutputExe, [System.IO.FileMode]::Create, [System.IO.FileAccess]::Write)
    try {
        $fsOut.Write($stubBytes, 0, $stubBytes.Length)
        $fsZip = [System.IO.File]::OpenRead($PayloadZip)
        try { $fsZip.CopyTo($fsOut) } finally { $fsZip.Dispose() }
        $magic = [System.Text.Encoding]::ASCII.GetBytes("HX3ZIP00")
        $offBytes = [System.BitConverter]::GetBytes($offset)
        $lenBytes = [System.BitConverter]::GetBytes($zipLen)
        $fsOut.Write($magic, 0, 8)
        $fsOut.Write($offBytes, 0, 8)
        $fsOut.Write($lenBytes, 0, 8)
    } finally {
        $fsOut.Dispose()
    }

    # Optional Authenticode signature of the final installer (ONLY with a real certificate)
    $isSigned = $false
    if ((Test-Path $SignScript) -and ($CertPath -or $env:HEXAL_SIGN_PFX)) {
        & $SignScript -Fichier $OutputExe -CertPath $CertPath -CertPassword $CertPassword -TimestampUrl $TimestampUrl
        $isSigned = ($LASTEXITCODE -eq 0)
    }

    $finalInfo = Get-Item $OutputExe
    $mb = [math]::Round($finalInfo.Length / 1MB, 2)
    $sha = (Get-FileHash $OutputExe -Algorithm SHA256).Hash.ToLowerInvariant()

    # Write SHA256SUMS.txt alongside the output installer
    $shaFile = Join-Path $outParent "SHA256SUMS.txt"
    "$sha  $(Split-Path $OutputExe -Leaf)" | Set-Content -Path $shaFile -Encoding UTF8

    Write-Host ""
    Write-Host "Installateur autonome prêt : $OutputExe" -ForegroundColor Green
    Write-Host "  Version     : $Ver" -ForegroundColor Green
    Write-Host "  Taille      : $mb Mo ($($finalInfo.Length) octets)" -ForegroundColor Green
    Write-Host "  SHA-256     : $sha" -ForegroundColor Green
    Write-Host "  Authenticode: $(if ($isSigned) { 'SIGNÉ + HORODATÉ (RFC 3161)' } else { 'NON SIGNÉ (aucun certificat configuré — voir docs/securite/signature-smartscreen.md)' })" -ForegroundColor $(if ($isSigned) { "Green" } else { "Yellow" })
} finally {
    Remove-Item $StageRoot -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item $PayloadZip -Force -ErrorAction SilentlyContinue
}
