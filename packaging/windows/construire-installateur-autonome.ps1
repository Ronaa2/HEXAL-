param(
    [string]$OutputExe = "",
    [string]$QtDir = ""
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
if (-not $OutputExe) {
    $OutputExe = Join-Path (Split-Path $RepoRoot -Parent) "HEXAL-3.0.0-Setup.exe"
}
if (-not $QtDir) {
    if ($env:HEXAL_QT_DIR) { $QtDir = $env:HEXAL_QT_DIR }
    elseif (Test-Path "C:\Qt\6.8.3\msvc2022_64") { $QtDir = "C:\Qt\6.8.3\msvc2022_64" }
}

Write-Host "=================================================================" -ForegroundColor Cyan
Write-Host "  CONSTRUCTION DE L'INSTALLATEUR AUTONOME HEXAL-3.0.0-Setup.exe" -ForegroundColor Cyan
Write-Host "=================================================================" -ForegroundColor Cyan

$StubExe = Join-Path $RepoRoot "build\Release\HEXAL-3.0.0-Setup.exe"
if (-not (Test-Path $StubExe)) {
    throw "Stub introuvable : $StubExe. Compilez d'abord avec CMake (target hexal_setup)."
}

$StageRoot = Join-Path $env:TEMP ("hexal_3_0_stage_" + [guid]::NewGuid().ToString("N").Substring(0, 8))
$PayloadZip = Join-Path $env:TEMP ("hexal_3_0_payload_" + [guid]::NewGuid().ToString("N").Substring(0, 8) + ".zip")

try {
    New-Item -ItemType Directory -Path $StageRoot -Force | Out-Null

    # 1. Core compiler + optional modular DLLs
    Copy-Item (Join-Path $RepoRoot "hexal.exe") $StageRoot -Force
    if (Test-Path (Join-Path $RepoRoot "hexal_qt6.dll")) { Copy-Item (Join-Path $RepoRoot "hexal_qt6.dll") $StageRoot -Force }
    if (Test-Path (Join-Path $RepoRoot "hexal_3d.dll"))  { Copy-Item (Join-Path $RepoRoot "hexal_3d.dll") $StageRoot -Force }

    # 2. Deploy minimal self-contained Qt 6 + OpenGL + QML + SQLite runtime into qt/
    $QtStage = Join-Path $StageRoot "qt"
    New-Item -ItemType Directory -Path $QtStage -Force | Out-Null
    $WinDeploy = if ($QtDir) { Join-Path $QtDir "bin\windeployqt.exe" } else { "" }
    if ($WinDeploy -and (Test-Path $WinDeploy)) {
        Write-Host "[1/4] Deploiement minimal Qt 6 (Widgets, Quick/QML, SQLite, Multimedia, OpenGL)..." -ForegroundColor Yellow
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
        # Ensure offscreen platform plugin + MSVC runtime DLLs (if present in Qt/VC redist) are bundled so headless & clean PCs work!
        $OffscreenSrc = Join-Path $QtDir "plugins\platforms\qoffscreen.dll"
        $PlatDst = Join-Path $QtStage "platforms"
        New-Item -ItemType Directory -Path $PlatDst -Force | Out-Null
        if (Test-Path $OffscreenSrc) {
            Copy-Item $OffscreenSrc (Join-Path $PlatDst "qoffscreen.dll") -Force
        }
        # Copy VC++ /MD runtime DLLs for hexal_qt6.dll & hexal_3d.dll so clean Windows without VS Redist still runs Qt 6!
        foreach ($vcDll in @("vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll")) {
            $sysDll = Join-Path $env:WINDIR "System32\$vcDll"
            if (Test-Path $sysDll) { Copy-Item $sysDll (Join-Path $QtStage $vcDll) -Force }
        }
    } else {
        Write-Warning "windeployqt.exe introuvable : l'installateur sera sans runtime Qt 6 embarque."
    }

    # 3. Bundle docs, examples, applications, benchmarks & VS Code extension
    Write-Host "[2/4] Copie des exemples, applications, benchmarks, documentation et VS Code VSIX..." -ForegroundColor Yellow
    foreach ($sub in @("exemples", "applications", "benchmarks", "docs")) {
        $srcSub = Join-Path $RepoRoot $sub
        if (Test-Path $srcSub) {
            $dstSub = Join-Path $StageRoot $sub
            Copy-Item $srcSub $dstSub -Recurse -Force
            # Remove any stale dist/ or .hexal_cache/ inside staged apps
            Get-ChildItem $dstSub -Directory -Recurse -ErrorAction SilentlyContinue |
                Where-Object { $_.Name -in @("dist", ".hexal_cache", "build") } |
                Remove-Item -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
    $VsDst = Join-Path $StageRoot "vscode-hexal"
    New-Item -ItemType Directory -Path $VsDst -Force | Out-Null
    foreach ($vf in @("hexal-language-3.0.0.vsix", "installer-extension.bat", "README.md")) {
        $vp = Join-Path $RepoRoot "vscode-hexal\$vf"
        if (Test-Path $vp) { Copy-Item $vp $VsDst -Force }
    }
    foreach ($rf in @("README.md", "INSTALLATION.md", "CHANGELOG.md", "MIGRATION_2_VERS_3.md", "CONTRIBUER.md", "VERSION")) {
        $rp = Join-Path $RepoRoot $rf
        if (Test-Path $rp) { Copy-Item $rp $StageRoot -Force }
    }

    # 4. Create ZIP archive of staged payload using fast .NET ZipFile
    Write-Host "[3/4] Compression de la charge autonome HEXAL 3.0.0..." -ForegroundColor Yellow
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

    $finalInfo = Get-Item $OutputExe
    $mb = [math]::Round($finalInfo.Length / 1MB, 2)
    $sha = (Get-FileHash $OutputExe -Algorithm SHA256).Hash
    Write-Host ""
    Write-Host "Installateur autonome pret : $OutputExe" -ForegroundColor Green
    Write-Host "  Taille  : $mb Mo ($($finalInfo.Length) octets)" -ForegroundColor Green
    Write-Host "  SHA-256 : $sha" -ForegroundColor Green
} finally {
    Remove-Item $StageRoot -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item $PayloadZip -Force -ErrorAction SilentlyContinue
}
