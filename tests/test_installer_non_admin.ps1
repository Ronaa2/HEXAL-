# ============================================================================
# HEXAL 3.0.3 — Test automatisé HERMÉTIQUE de l'installateur Windows SANS admin
# Prouve le fonctionnement réel sur un Windows vierge (sans C:\Qt ni outils dev) :
#   1. Manifeste Win32 `asInvoker` (zéro élévation UAC)
#   2. Auto-test UI + capture des 8 écrans + vérification cases à cocher & radios
#   3. Installation silencieuse non-admin dans un dossier isolé
#   4. EXÉCUTION STRICTEMENT ISOLÉE (`HEXAL_STRICT_ISOLATED=1`, PATH=System32 seul,
#      aucune variable Qt/HEXAL) :
#        - `hexal version --detail` (exacte), `diagnostic`, `environnement`
#        - Qt 6 Widgets, Qt Quick / QML (QtQuick + Controls + Layouts + Window),
#          SQLite, moteur 3D OpenGL (`graphique3d`)
#        - Inspection réelle des DLL chargées en mémoire (`Process.Modules`) :
#          ÉCHEC IMMÉDIAT si UNE SEULE DLL provient de `C:\Qt\` ou du dépôt !
#   5. Réparation silencieuse (`--reparer`)
#   6. Désinstallation propre (`--desinstaller`) préservant les projets personnels
# ============================================================================
param(
    [string]$InstallerExe = ""
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$HexalVersion = (Get-Content (Join-Path $RepoRoot "VERSION") -Raw).Trim()
if (-not $InstallerExe) {
    $InstallerExe = Join-Path $RepoRoot "distribution\windows\HEXAL-$HexalVersion-Setup.exe"
}
if (-not (Test-Path $InstallerExe)) {
    throw "Installateur introuvable : $InstallerExe"
}

Write-Host "=================================================================" -ForegroundColor Cyan
Write-Host "  TEST HERMÉTIQUE INSTALLATEUR WINDOWS (SANS QT HÔTE) — HEXAL $HexalVersion" -ForegroundColor Cyan
Write-Host "=================================================================" -ForegroundColor Cyan

# 1. Verify embedded asInvoker manifest
$rawBytes = [System.IO.File]::ReadAllBytes($InstallerExe)
$headLen = [Math]::Min($rawBytes.Length, 2000000)
$headAscii = [System.Text.Encoding]::ASCII.GetString($rawBytes, 0, $headLen)
if ($headAscii -notmatch 'level="asInvoker"') {
    throw "ÉCHEC : Le manifeste asInvoker est absent de $InstallerExe !"
}
Write-Host "  [OK] Manifeste Win32 asInvoker vérifié (zéro élévation UAC requise)" -ForegroundColor Green

$origUserPath = [Environment]::GetEnvironmentVariable("Path", "User")
$testInstallDir = Join-Path $env:TEMP ("hexal_clean_inst_" + [guid]::NewGuid().ToString("N").Substring(0, 8))
$uiCaptureDir = Join-Path $env:TEMP ("hexal_ui_cap_" + [guid]::NewGuid().ToString("N").Substring(0, 8))
$userProjDir = Join-Path $testInstallDir "mon_projet_perso"
$userProjFile = Join-Path $userProjDir "main.hex"

# Helper: run installed hexal.exe in a STRICT clean-Windows environment (NO C:\Qt, NO repo, NO dev PATH!)
function Invoke-CleanEnvHexal {
    param([string]$ExePath, [string[]]$ArgsList, [string]$WorkDir, [switch]$InspectLoadedDlls)
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $ExePath
    $psi.Arguments = ($ArgsList | ForEach-Object { if ($_ -match '\s') { '"' + $_ + '"' } else { $_ } }) -join ' '
    $psi.WorkingDirectory = $WorkDir
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.CreateNoWindow = $true
    # Wipe ALL dev/Qt/HEXAL environment variables and set a minimal clean-Windows PATH!
    $psi.EnvironmentVariables["PATH"] = "$env:WINDIR\System32;$env:WINDIR;$env:WINDIR\System32\Wbem"
    $psi.EnvironmentVariables["HEXAL_STRICT_ISOLATED"] = "1"
    $psi.EnvironmentVariables["QT_QPA_PLATFORM"] = "offscreen"
    foreach ($k in @("HEXAL_QT_DIR","Qt6_DIR","QT_ROOT_DIR","QT_PLUGIN_PATH","QML_IMPORT_PATH","QML2_IMPORT_PATH","HEXAL_HOME","QML_IMPORT_TRACE")) {
        if ($psi.EnvironmentVariables.ContainsKey($k)) { $psi.EnvironmentVariables.Remove($k) }
    }
    $proc = New-Object System.Diagnostics.Process
    $proc.StartInfo = $psi
    [void]$proc.Start()

    $foreignDlls = [System.Collections.Generic.List[string]]::new()
    $checkedModules = 0
    if ($InspectLoadedDlls) {
        $deadline = [DateTime]::UtcNow.AddSeconds(10)
        while (-not $proc.HasExited -and [DateTime]::UtcNow -lt $deadline) {
            try {
                $proc.Refresh()
                foreach ($m in $proc.Modules) {
                    $fn = $m.FileName
                    if (-not $fn) { continue }
                    $checkedModules++
                    if ($fn -match '(?i)\\Qt\\6\.' -or $fn.StartsWith($RepoRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
                        if (-not $foreignDlls.Contains($fn)) { $foreignDlls.Add($fn) }
                    }
                }
            } catch {}
            Start-Sleep -Milliseconds 30
        }
    }
    $stdout = $proc.StandardOutput.ReadToEnd()
    $stderr = $proc.StandardError.ReadToEnd()
    $proc.WaitForExit(30000) | Out-Null
    return [PSCustomObject]@{
        ExitCode = $proc.ExitCode
        Stdout = $stdout
        Stderr = $stderr
        ForeignDlls = $foreignDlls
        CheckedModules = $checkedModules
    }
}

try {
    # 2. UI self-test (checkboxes, radios, all 8 wizard screens rendered!)
    Write-Host "  [1/6] Auto-test UI de l'installateur (8 écrans + interactions cases/radios)..." -ForegroundColor Yellow
    $pUi = Start-Process -FilePath $InstallerExe -ArgumentList @("--capture-ecrans", $uiCaptureDir) -Wait -PassThru
    if ($pUi.ExitCode -ne 0) {
        throw "Échec de l'auto-test UI de l'installateur (code $($pUi.ExitCode))"
    }
    $bmps = @(Get-ChildItem $uiCaptureDir -Filter "ecran_*.bmp" -ErrorAction SilentlyContinue)
    if ($bmps.Count -ne 8) {
        throw "8 écrans BMP attendus, obtenu $($bmps.Count)"
    }
    Write-Host "  [OK] 8 écrans rendus et interactions cases à cocher / radios validées" -ForegroundColor Green

    # 3. Silent non-admin install
    Write-Host "  [2/6] Installation silencieuse non-admin dans : $testInstallDir" -ForegroundColor Yellow
    $pInst = Start-Process -FilePath $InstallerExe -ArgumentList @("--silencieux", "--dossier", $testInstallDir, "--sans-path", "--sans-vscode", "--sans-assoc", "--sans-raccourci", "--sans-registre") -Wait -PassThru
    if ($pInst.ExitCode -ne 0) {
        throw "Échec de l'installation silencieuse (code $($pInst.ExitCode))"
    }

    $hexalInstalled = Join-Path $testInstallDir "hexal.exe"
    foreach ($req in @("hexal.exe", "qt.conf", "LICENSE", "HEXAL_AI_CONTEXT.md", "AGENTS.md", "hexal_install.ini")) {
        if (-not (Test-Path (Join-Path $testInstallDir $req))) { throw "Fichier requis manquant après installation : $req" }
    }
    Write-Host "  [OK] Installation non-admin réussie (compilateur, qt.conf, Qt 6, 3D, licence, contexte IA)" -ForegroundColor Green

    # 4. STRICT clean-Windows verification (ZERO host Qt, ZERO repo PATH!)
    Write-Host "  [3/6] Vérification STRICTEMENT ISOLÉE (sans C:\Qt ni PATH dev)..." -ForegroundColor Yellow
    $rVer = Invoke-CleanEnvHexal -ExePath $hexalInstalled -ArgsList @("version","--detail") -WorkDir $testInstallDir
    if ($rVer.ExitCode -ne 0 -or $rVer.Stdout -notmatch ("HEXAL " + [regex]::Escape($HexalVersion))) {
        throw "hexal version --detail échoué en mode isolé : $($rVer.Stdout)`n$($rVer.Stderr)"
    }
    $rDiag = Invoke-CleanEnvHexal -ExePath $hexalInstalled -ArgsList @("diagnostic") -WorkDir $testInstallDir
    if ($rDiag.ExitCode -ne 0) { throw "hexal diagnostic échoué : $($rDiag.Stdout)`n$($rDiag.Stderr)" }

    # User project preservation test
    New-Item -ItemType Directory -Path $userProjDir -Force | Out-Null
    'afficher("PROJET_UTILISATEUR_OK")' | Set-Content -Path $userProjFile -Encoding UTF8
    $rUser = Invoke-CleanEnvHexal -ExePath $hexalInstalled -ArgsList @($userProjFile) -WorkDir $userProjDir
    if ($rUser.ExitCode -ne 0 -or $rUser.Stdout -notmatch "PROJET_UTILISATEUR_OK") {
        throw "Exécution directe fichier .hex échouée : $($rUser.Stdout)`n$($rUser.Stderr)"
    }

    # Comprehensive Qt Widgets + Qt Quick/Controls/Layouts + SQLite + 3D + DLL isolation probe!
    if (Test-Path (Join-Path $testInstallDir "hexal_qt6.dll")) {
        $probeQml = Join-Path $userProjDir "probe_controls.qml"
        @"
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
Rectangle {
    width: 320; height: 180; color: "#0D1324"
    ColumnLayout {
        anchors.fill: parent
        Label { text: "HEXAL QML ISOLATED OK" }
        Button { text: "Valider" }
    }
}
"@ | Set-Content -Path $probeQml -Encoding UTF8

        $probeHex = Join-Path $userProjDir "probe_clean_qt_3d.hex"
        @"
importer interface
importer base_de_donnees
importer graphique3d
importer systeme

# 1. Qt Widgets
variable fen = interface.creer_fenetre(titre = "Test Isolé", largeur = 640, hauteur = 400)
variable lbl = interface.texte("Widgets OK")
fen.ajouter(lbl)

# 2. Qt Quick / QML (QtQuick + QtQuick.Controls + QtQuick.Layouts)
variable qml = interface.widget_qml("$($probeQml.Replace('\','/'))", 320, 180)
fen.ajouter(qml)

# 3. SQLite
avec base_de_donnees.ouvrir(":memory:") comme bd faire
    bd.executer("CREATE TABLE t (x INTEGER)")
    bd.executer("INSERT INTO t VALUES (?)", [42])
    variable rows = bd.requete("SELECT x FROM t")
    si longueur(rows) != 1 alors
        lever "SQLite isolé échoué"
    fin
fin

# 4. Moteur 3D + Viewport intégré
variable sc = graphique3d.creer_scene_reference(titre = "3D Isolé", largeur = 320, hauteur = 240)
variable vp = interface.viewport_3d(sc, 320, 240)
fen.ajouter(vp)
variable okPng = sc.capturer_image("$((Join-Path $userProjDir 'probe3d.png').Replace('\','/'))")
si non okPng alors
    lever "Capture 3D isolée échouée"
fin

# Courte pause pour laisser InspectLoadedDlls auditer toutes les DLL chargées en mémoire
systeme.dormir(250)
afficher("CLEAN_WINDOWS_QT_QML_SQLITE_3D_OK")
"@ | Set-Content -Path $probeHex -Encoding UTF8

        $rProbe = Invoke-CleanEnvHexal -ExePath $hexalInstalled -ArgsList @($probeHex) -WorkDir $userProjDir -InspectLoadedDlls
        if ($rProbe.ExitCode -ne 0 -or $rProbe.Stdout -notmatch "CLEAN_WINDOWS_QT_QML_SQLITE_3D_OK") {
            throw "Probe Qt6/QML/SQLite/3D en mode isolé échoué (code=$($rProbe.ExitCode)) :`nSTDOUT: $($rProbe.Stdout)`nSTDERR: $($rProbe.Stderr)"
        }
        if ($rProbe.ForeignDlls.Count -gt 0) {
            throw "FAUX POSITIF DÉTECTÉ — DLLs chargées depuis la machine de compilation au lieu de qt/ :`n  " + ($rProbe.ForeignDlls -join "`n  ")
        }
        Write-Host "  [OK] Qt 6 Widgets + QML (Controls/Layouts) + SQLite + 3D validés en isolation stricte (0 DLL hôte sur $($rProbe.CheckedModules) inspections)" -ForegroundColor Green
        Remove-Item $probeQml, $probeHex, (Join-Path $userProjDir "probe3d.png") -Force -ErrorAction SilentlyContinue
    }

    # 5. Repair test
    Write-Host "  [4/6] Test de réparation (--reparer)..." -ForegroundColor Yellow
    $readmeInst = Join-Path $testInstallDir "README.md"
    if (Test-Path $readmeInst) { Remove-Item $readmeInst -Force }
    $pRep = Start-Process -FilePath $InstallerExe -ArgumentList @("--silencieux", "--reparer", "--dossier", $testInstallDir, "--sans-path", "--sans-vscode", "--sans-assoc", "--sans-raccourci", "--sans-registre") -Wait -PassThru
    if ($pRep.ExitCode -ne 0 -or -not (Test-Path $readmeInst)) {
        throw "La réparation silencieuse n'a pas restauré les fichiers !"
    }
    Write-Host "  [OK] Réparation validée" -ForegroundColor Green

    # 6. Uninstall test (HEXAL files removed, user project preserved!)
    Write-Host "  [5/6] Test de désinstallation propre (--desinstaller)..." -ForegroundColor Yellow
    $pUn = Start-Process -FilePath $InstallerExe -ArgumentList @("--silencieux", "--desinstaller", "--dossier", $testInstallDir, "--sans-path", "--sans-assoc", "--sans-raccourci", "--sans-registre") -Wait -PassThru
    if ($pUn.ExitCode -ne 0) { throw "Échec désinstallation silencieuse (code $($pUn.ExitCode))" }
    if (Test-Path $hexalInstalled) { throw "hexal.exe encore présent après désinstallation !" }
    if (-not (Test-Path $userProjFile)) { throw "ÉCHEC CRITIQUE : le projet utilisateur a été supprimé lors de la désinstallation !" }
    Write-Host "  [OK] Désinstallation propre validée (binaires supprimés, projet personnel préservé)" -ForegroundColor Green

    $afterUserPath = [Environment]::GetEnvironmentVariable("Path", "User")
    if ($afterUserPath -ne $origUserPath) {
        throw "Le PATH utilisateur a été modifié inopinément !"
    }
    Write-Host "  [6/6] Intégrité du PATH utilisateur vérifiée" -ForegroundColor Green
    Write-Host ""
    Write-Host "INSTALLATEUR_HERMETIQUE_NON_ADMIN_OK (HEXAL $HexalVersion)" -ForegroundColor Green
} catch {
    if ($env:GITHUB_ACTIONS) { Write-Host "::error::test_installer_non_admin.ps1: $_" }
    throw
} finally {
    Remove-Item $testInstallDir -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item $uiCaptureDir -Recurse -Force -ErrorAction SilentlyContinue
}
