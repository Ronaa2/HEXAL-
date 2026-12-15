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
function Resolve-HexalQtRoot {
    param([string]$Hint)
    $candidates = [System.Collections.Generic.List[string]]::new()
    if ($Hint) { $candidates.Add($Hint) }
    foreach ($envName in @("HEXAL_QT_DIR", "QT_ROOT_DIR", "Qt6_DIR", "Qt6_Dir")) {
        $v = [Environment]::GetEnvironmentVariable($envName)
        if ($v) { $candidates.Add($v) }
    }
    $wdCmd = Get-Command "windeployqt.exe" -ErrorAction SilentlyContinue
    if ($wdCmd -and $wdCmd.Source) {
        $candidates.Add((Split-Path (Split-Path $wdCmd.Source -Parent) -Parent))
    }
    $candidates.Add("C:\Qt\6.8.3\msvc2022_64")

    foreach ($c in $candidates) {
        if (-not $c) { continue }
        $cur = $c.Trim().TrimEnd('\', '/')
        for ($up = 0; $up -le 4; ++$up) {
            if (-not $cur) { break }
            if (Test-Path (Join-Path $cur "bin\windeployqt.exe")) {
                return $cur
            }
            $parent = Split-Path $cur -Parent
            if (-not $parent -or $parent -eq $cur) { break }
            $cur = $parent
        }
    }
    return ""
}

if (-not $SansQt) {
    $QtDir = Resolve-HexalQtRoot -Hint $QtDir
}

Write-Host "===================================================================" -ForegroundColor Cyan
Write-Host "  CONSTRUCTION DE L'INSTALLATEUR AUTONOME HEXAL-$Ver-Setup.exe" -ForegroundColor Cyan
Write-Host "  (Sans droits administrateur • asInvoker • Qt 6 autonome vérifié)" -ForegroundColor Cyan
Write-Host "===================================================================" -ForegroundColor Cyan

$StubExe = Join-Path $RepoRoot "build\Release\HEXAL-$Ver-Setup.exe"
if (-not (Test-Path $StubExe)) {
    throw "Stub introuvable : $StubExe. Compilez d'abord avec CMake (target hexal_setup)."
}

$StageRoot = Join-Path $env:TEMP ("hexal_stage_" + [guid]::NewGuid().ToString("N").Substring(0, 8))
$QmlScanStage = Join-Path $env:TEMP ("hexal_qmlscan_" + [guid]::NewGuid().ToString("N").Substring(0, 8))
$PayloadZip = Join-Path $env:TEMP ("hexal_payload_" + [guid]::NewGuid().ToString("N").Substring(0, 8) + ".zip")

function Test-PeImportsComplete {
    param([string]$RootDir, [string]$QtSubDir)
    Add-Type -TypeDefinition @"
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

public static class HexalPeChecker {
    public static List<string> GetImports(string path) {
        var res = new List<string>();
        byte[] data = File.ReadAllBytes(path);
        if (data.Length < 64 || data[0] != 0x4D || data[1] != 0x5A) return res;
        int peOff = BitConverter.ToInt32(data, 0x3C);
        if (peOff + 24 >= data.Length || data[peOff] != 0x50 || data[peOff+1] != 0x45) return res;
        ushort nSec = BitConverter.ToUInt16(data, peOff + 6);
        ushort optSz = BitConverter.ToUInt16(data, peOff + 20);
        int optOff = peOff + 24;
        ushort magic = BitConverter.ToUInt16(data, optOff);
        uint impRva = BitConverter.ToUInt32(data, optOff + (magic == 0x20B ? 120 : 104));
        if (impRva == 0) return res;
        var secs = new List<uint[]>();
        int secOff = optOff + optSz;
        for (int i = 0; i < nSec; ++i) {
            int o = secOff + i * 40;
            uint vsz = BitConverter.ToUInt32(data, o + 8);
            uint va  = BitConverter.ToUInt32(data, o + 12);
            uint rsz = BitConverter.ToUInt32(data, o + 16);
            uint raw = BitConverter.ToUInt32(data, o + 20);
            secs.Add(new uint[] { va, Math.Max(vsz, rsz), raw });
        }
        Func<uint, int> rva2off = (uint rva) => {
            foreach (var s in secs) {
                if (rva >= s[0] && rva < s[0] + s[1]) return (int)(s[2] + (rva - s[0]));
            }
            return -1;
        };
        int off = rva2off(impRva);
        if (off < 0) return res;
        while (off + 20 <= data.Length) {
            uint orig = BitConverter.ToUInt32(data, off);
            uint nameRva = BitConverter.ToUInt32(data, off + 12);
            if (orig == 0 && nameRva == 0) break;
            int noff = rva2off(nameRva);
            if (noff >= 0 && noff < data.Length) {
                int end = noff;
                while (end < data.Length && data[end] != 0) end++;
                res.Add(Encoding.ASCII.GetString(data, noff, end - noff));
            }
            off += 20;
        }
        return res;
    }
}
"@ -ErrorAction SilentlyContinue | Out-Null

    $availLocal = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::OrdinalIgnoreCase)
    foreach ($d in @($RootDir, $QtSubDir)) {
        if (Test-Path $d) {
            Get-ChildItem $d -Filter "*.dll" -File | ForEach-Object { [void]$availLocal.Add($_.Name) }
        }
    }
    # Core Windows OS DLLs guaranteed on clean Windows 10/11 (EXCLUDING VC++ redistributables which MUST be bundled!)
    $vcMustBundle = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::OrdinalIgnoreCase)
    foreach ($vc in @("vcruntime140.dll","vcruntime140_1.dll","vcruntime140_threads.dll","msvcp140.dll","msvcp140_1.dll","msvcp140_2.dll","msvcp140_atomic_wait.dll","concrt140.dll")) {
        [void]$vcMustBundle.Add($vc)
    }
    $sys32 = Join-Path $env:WINDIR "System32"
    $availSys = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::OrdinalIgnoreCase)
    Get-ChildItem $sys32 -Filter "*.dll" -File | ForEach-Object {
        if (-not $vcMustBundle.Contains($_.Name)) { [void]$availSys.Add($_.Name) }
    }

    $targets = [System.Collections.Generic.List[string]]::new()
    foreach ($fn in @("hexal.exe", "hexal_qt6.dll", "hexal_3d.dll")) {
        $p = Join-Path $RootDir $fn
        if (Test-Path $p) { $targets.Add($p) }
    }
    if (Test-Path $QtSubDir) {
        Get-ChildItem $QtSubDir -Recurse -Filter "*.dll" -File | ForEach-Object { $targets.Add($_.FullName) }
    }

    $missing = [System.Collections.Generic.List[string]]::new()
    foreach ($bin in $targets) {
        $rel = $bin.Substring($RootDir.Length + 1)
        foreach ($dep in [HexalPeChecker]::GetImports($bin)) {
            if ($dep -like "api-ms-win-*" -or $dep -like "ext-ms-*") { continue }
            if (-not $availLocal.Contains($dep) -and -not $availSys.Contains($dep)) {
                $missing.Add("$dep (requis par $rel)")
            }
        }
    }
    if ($missing.Count -gt 0) {
        $uniq = $missing | Sort-Object -Unique
        throw "AUDIT PE ÉCHOUÉ — DLLs manquantes pour un Windows vierge :`n  " + ($uniq -join "`n  ")
    }
    Write-Host "  [OK] Audit PE autonome validé ($($targets.Count) binaires vérifiés, 0 DLL manquante)" -ForegroundColor Green
}

try {
    New-Item -ItemType Directory -Path $StageRoot -Force | Out-Null
    New-Item -ItemType Directory -Path $QmlScanStage -Force | Out-Null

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

    # 2. Deploy COMPLETE self-contained Qt 6 + OpenGL + QML (Quick/Controls/Layouts/Window) + SQLite + VC++ runtime into qt/
    $QtStage = Join-Path $StageRoot "qt"
    New-Item -ItemType Directory -Path $QtStage -Force | Out-Null
    $WinDeploy = if ($QtDir -and -not $SansQt) { Join-Path $QtDir "bin\windeployqt.exe" } else { "" }
    if ($WinDeploy -and (Test-Path $WinDeploy)) {
        Write-Host "[1/5] Déploiement complet et autonome de Qt 6 (Widgets, Quick/QML, Controls, Layouts, SQLite, OpenGL)..." -ForegroundColor Yellow

        # Build comprehensive QML scan folder so windeployqt deploys QtQuick, Controls, Layouts, Window & ShaderTools!
        $QmlScanFile = Join-Path $QmlScanStage "hexal_qml_manifest.qml"
        @"
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
Window {
    ColumnLayout {
        Label { text: "HEXAL" }
        Button { text: "OK" }
    }
}
"@ | Set-Content -Path $QmlScanFile -Encoding UTF8
        $DashQmlDir = Join-Path $RepoRoot "applications\hexal_dashboard\ressources"
        if (Test-Path $DashQmlDir) {
            Copy-Item (Join-Path $DashQmlDir "*.qml") $QmlScanStage -Force -ErrorAction SilentlyContinue
        }

        if (Test-Path (Join-Path $StageRoot "hexal_qt6.dll")) {
            & $WinDeploy --release --no-translations --no-system-d3d-compiler --dir $QtStage --qmldir $QmlScanStage (Join-Path $StageRoot "hexal_qt6.dll") | Out-Null
        }
        if (Test-Path (Join-Path $StageRoot "hexal_3d.dll")) {
            & $WinDeploy --release --no-translations --no-system-d3d-compiler --dir $QtStage (Join-Path $StageRoot "hexal_3d.dll") | Out-Null
        }

        # Prune unused external DB plugins (Postgres/Mimer/ODBC) that need external DB client DLLs; keep qsqlite.dll!
        foreach ($unusedSql in @("qsqlpsql.dll", "qsqlmimer.dll", "qsqlodbc.dll")) {
            $up = Join-Path $QtStage "sqldrivers\$unusedSql"
            if (Test-Path $up) { Remove-Item $up -Force }
        }
        # Prune QML remote debugger tooling DLLs not needed at runtime
        $qmlToolDir = Join-Path $QtStage "qmltooling"
        if (Test-Path $qmlToolDir) { Remove-Item $qmlToolDir -Recurse -Force }
        # Prune unused QML optional modules that aren't needed if their DLLs were not deployed
        $qmlRoot = Join-Path $QtStage "qml"
        if (Test-Path $qmlRoot) {
            foreach ($unusedStyle in @("FluentWinUI3", "Imagine", "Universal", "Material")) {
                $sp = Join-Path $qmlRoot "QtQuick\Controls\$unusedStyle"
                if (Test-Path $sp) { Remove-Item $sp -Recurse -Force -ErrorAction SilentlyContinue }
            }
            foreach ($unusedQ in @("QtQuick\Dialogs", "QtQuick\Effects", "QtQuick\LocalStorage", "QtQuick\Particles", "QtQuick\Shapes", "QtQuick\VectorImage", "QtQuick\tooling", "QtQml\XmlListModel")) {
                $qp = Join-Path $qmlRoot $unusedQ
                if (Test-Path $qp) { Remove-Item $qp -Recurse -Force -ErrorAction SilentlyContinue }
            }
            # Ensure core QML module plugin DLLs + their Qt6 backing DLLs are physically present in qt/
            $qtBin = Join-Path $QtDir "bin"
            $qtQmlSrc = Join-Path $QtDir "qml"
            foreach ($qmlMod in @(
                @{ Rel = "QtQuick\Controls\qtquickcontrols2plugin.dll";    Deps = @("Qt6QuickControls2.dll","Qt6QuickControls2Impl.dll","Qt6QuickTemplates2.dll","Qt6QuickControls2Basic.dll","Qt6QuickControls2BasicStyleImpl.dll","Qt6QuickControls2Fusion.dll","Qt6QuickControls2FusionStyleImpl.dll","Qt6QuickControls2WindowsStyleImpl.dll") },
                @{ Rel = "QtQuick\Controls\impl\qtquickcontrols2implplugin.dll"; Deps = @("Qt6QuickControls2Impl.dll") },
                @{ Rel = "QtQuick\Controls\Basic\qtquickcontrols2basicstyleplugin.dll"; Deps = @("Qt6QuickControls2Basic.dll","Qt6QuickControls2BasicStyleImpl.dll") },
                @{ Rel = "QtQuick\Controls\Basic\impl\qtquickcontrols2basicstyleimplplugin.dll"; Deps = @("Qt6QuickControls2BasicStyleImpl.dll") },
                @{ Rel = "QtQuick\Controls\Fusion\qtquickcontrols2fusionstyleplugin.dll"; Deps = @("Qt6QuickControls2Fusion.dll","Qt6QuickControls2FusionStyleImpl.dll") },
                @{ Rel = "QtQuick\Controls\Fusion\impl\qtquickcontrols2fusionstyleimplplugin.dll"; Deps = @("Qt6QuickControls2FusionStyleImpl.dll") },
                @{ Rel = "QtQuick\Controls\Windows\qtquickcontrols2windowsstyleplugin.dll"; Deps = @("Qt6QuickControls2WindowsStyleImpl.dll") },
                @{ Rel = "QtQuick\Controls\Windows\impl\qtquickcontrols2windowsstyleimplplugin.dll"; Deps = @("Qt6QuickControls2WindowsStyleImpl.dll") },
                @{ Rel = "QtQuick\NativeStyle\qtquickcontrols2nativestyleplugin.dll"; Deps = @("Qt6QuickControls2WindowsStyleImpl.dll") },
                @{ Rel = "QtQuick\Layouts\qquicklayoutsplugin.dll";        Deps = @("Qt6QuickLayouts.dll") },
                @{ Rel = "QtQuick\Window\quickwindowplugin.dll";           Deps = @("Qt6Quick.dll") },
                @{ Rel = "QtQuick\Templates\qtquicktemplates2plugin.dll";  Deps = @("Qt6QuickTemplates2.dll") }
            )) {
                $srcPlug = Join-Path $qtQmlSrc $qmlMod.Rel
                $dstPlug = Join-Path $qmlRoot $qmlMod.Rel
                if (Test-Path $srcPlug) {
                    New-Item -ItemType Directory -Path (Split-Path $dstPlug -Parent) -Force | Out-Null
                    Copy-Item $srcPlug $dstPlug -Force
                    $srcDir = Split-Path $srcPlug -Parent
                    $dstDir = Split-Path $dstPlug -Parent
                    if (Test-Path (Join-Path $srcDir "qmldir")) { Copy-Item (Join-Path $srcDir "qmldir") $dstDir -Force }
                }
                foreach ($depDll in $qmlMod.Deps) {
                    $sd = Join-Path $qtBin $depDll
                    if (Test-Path $sd) { Copy-Item $sd (Join-Path $QtStage $depDll) -Force }
                }
            }
            if (Test-Path (Join-Path $qtBin "Qt6ShaderTools.dll")) {
                Copy-Item (Join-Path $qtBin "Qt6ShaderTools.dll") (Join-Path $QtStage "Qt6ShaderTools.dll") -Force
            }
        }

        # Ensure offscreen platform plugin + full VC++ 2022 /MD redistributable DLLs + D3D compiler for clean Windows 10/11
        $OffscreenSrc = Join-Path $QtDir "plugins\platforms\qoffscreen.dll"
        $PlatDst = Join-Path $QtStage "platforms"
        New-Item -ItemType Directory -Path $PlatDst -Force | Out-Null
        if (Test-Path $OffscreenSrc) {
            Copy-Item $OffscreenSrc (Join-Path $PlatDst "qoffscreen.dll") -Force
        }
        $OpenglSw = Join-Path $QtDir "bin\opengl32sw.dll"
        if (Test-Path $OpenglSw) {
            Copy-Item $OpenglSw (Join-Path $QtStage "opengl32sw.dll") -Force
        }
        $vcRedistDirs = [System.Collections.Generic.List[string]]::new()
        $vcRedistDirs.Add((Join-Path $env:WINDIR "System32"))
        if ($env:VCToolsRedistDir -and (Test-Path $env:VCToolsRedistDir)) {
            Get-ChildItem (Join-Path $env:VCToolsRedistDir "x64") -Directory -Filter "Microsoft.VC*.CRT" -ErrorAction SilentlyContinue |
                ForEach-Object { $vcRedistDirs.Add($_.FullName) }
        }
        foreach ($vsRoot in @("C:\Program Files\Microsoft Visual Studio\2022", "C:\Program Files (x86)\Microsoft Visual Studio\2022")) {
            if (Test-Path $vsRoot) {
                Get-ChildItem $vsRoot -Directory -ErrorAction SilentlyContinue | ForEach-Object {
                    $msvcRed = Join-Path $_.FullName "VC\Redist\MSVC"
                    if (Test-Path $msvcRed) {
                        Get-ChildItem $msvcRed -Directory -ErrorAction SilentlyContinue | Sort-Object Name -Descending | ForEach-Object {
                            Get-ChildItem (Join-Path $_.FullName "x64") -Directory -Filter "Microsoft.VC*.CRT" -ErrorAction SilentlyContinue |
                                ForEach-Object { $vcRedistDirs.Add($_.FullName) }
                        }
                    }
                }
            }
        }
        foreach ($vcDll in @(
            "vcruntime140.dll", "vcruntime140_1.dll", "vcruntime140_threads.dll",
            "msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll", "msvcp140_atomic_wait.dll",
            "concrt140.dll", "d3dcompiler_47.dll"
        )) {
            foreach ($dir in $vcRedistDirs) {
                $candDll = Join-Path $dir $vcDll
                if (Test-Path $candDll) {
                    Copy-Item $candDll (Join-Path $QtStage $vcDll) -Force
                    break
                }
            }
        }

        # Generate qt.conf right next to hexal.exe so Qt6Core.dll NEVER looks in host C:\Qt\...
        @"
[Paths]
Prefix = qt
Binaries = .
Libraries = .
Plugins = .
QmlImports = qml
"@ | Set-Content -Path (Join-Path $StageRoot "qt.conf") -Encoding ASCII
    } elseif ($SansQt) {
        Write-Host "[1/5] Mode compact (-SansQt) : runtime Qt 6 omis de cette archive." -ForegroundColor Yellow
    } else {
        throw "windeployqt.exe introuvable : impossible de construire un installateur Qt 6 autonome ! (HEXAL_QT_DIR='$($env:HEXAL_QT_DIR)', QT_ROOT_DIR='$($env:QT_ROOT_DIR)', Qt6_DIR='$($env:Qt6_DIR)')."
    }

    # 3. Strict PE Import Table Verification (ZERO missing DLLs allowed!)
    Write-Host "[2/5] Vérification stricte des dépendances PE (garantie Windows vierge)..." -ForegroundColor Yellow
    if (-not $SansQt) {
        Test-PeImportsComplete -RootDir $StageRoot -QtSubDir $QtStage
    }

    # 4. Bundle docs, examples, applications, benchmarks, module tests, AI context, license & VS Code extension
    Write-Host "[3/5] Copie des exemples, applications, documentation, licence, contexte IA et extension VS Code..." -ForegroundColor Yellow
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
    foreach ($rf in @("LICENSE", "README.md", "INSTALLATION.md", "CHANGELOG.md", "MIGRATION_2_VERS_3.md", "CONTRIBUER.md", "VERSION", "HEXAL_AI_CONTEXT.md", "HEXAL_MODULES_AUDIT.md", "HEXAL_MODULES_REPORT.json", "AGENTS.md")) {
        $rp = Join-Path $RepoRoot $rf
        if (Test-Path $rp) { Copy-Item $rp $StageRoot -Force }
    }

    # 5. Create ZIP archive of staged payload using .NET ZipFile
    Write-Host "[4/5] Compression de la charge autonome HEXAL $Ver..." -ForegroundColor Yellow
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [System.IO.Compression.ZipFile]::CreateFromDirectory($StageRoot, $PayloadZip, [System.IO.Compression.CompressionLevel]::Optimal, $false)

    # 6. Concatenate Stub + Payload ZIP + 24-byte HX3ZIP00 trailer
    Write-Host "[5/5] Assemblage de l'installateur autonome ($OutputExe) et de l'archive portable..." -ForegroundColor Yellow
    $outParent = Split-Path $OutputExe -Parent
    if ($outParent -and -not (Test-Path $outParent)) { New-Item -ItemType Directory -Path $outParent -Force | Out-Null }

    $PortableZip = Join-Path $outParent "HEXAL-$Ver-windows-x64-portable.zip"
    Copy-Item $PayloadZip $PortableZip -Force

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
    $portInfo = Get-Item $PortableZip
    $mb = [math]::Round($finalInfo.Length / 1MB, 2)
    $portMb = [math]::Round($portInfo.Length / 1MB, 2)
    $sha = (Get-FileHash $OutputExe -Algorithm SHA256).Hash.ToLowerInvariant()
    $portSha = (Get-FileHash $PortableZip -Algorithm SHA256).Hash.ToLowerInvariant()

    # Write SHA256SUMS.txt alongside the output installer
    $shaFile = Join-Path $outParent "SHA256SUMS.txt"
    @(
        "$sha  $(Split-Path $OutputExe -Leaf)",
        "$portSha  $(Split-Path $PortableZip -Leaf)"
    ) | Set-Content -Path $shaFile -Encoding UTF8

    Write-Host ""
    Write-Host "Installateur autonome prêt : $OutputExe" -ForegroundColor Green
    Write-Host "  Version     : $Ver" -ForegroundColor Green
    Write-Host "  Installateur: $mb Mo (SHA-256: $sha)" -ForegroundColor Green
    Write-Host "  Portable ZIP: $portMb Mo (SHA-256: $portSha)" -ForegroundColor Green
    Write-Host "  Authenticode: $(if ($isSigned) { 'SIGNÉ + HORODATÉ (RFC 3161)' } else { 'NON SIGNÉ (aucun certificat configuré — voir docs/securite/signature-smartscreen.md)' })" -ForegroundColor $(if ($isSigned) { "Green" } else { "Yellow" })
} finally {
    Remove-Item $StageRoot -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item $QmlScanStage -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item $PayloadZip -Force -ErrorAction SilentlyContinue
}
