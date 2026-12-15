# ============================================================================
# HEXAL 3.1.0 — Test automatisé de l'installateur Windows SANS droits admin
# Vérifie :
#   1. Manifeste Win32 `asInvoker` (aucune élévation UAC requise)
#   2. Installation silencieuse sans droits administrateur dans un dossier isolé
#   3. Exécution réelle de `hexal version --detail`, `hexal diagnostic`,
#      `hexal environnement`, exécution directe `.hex`, Qt 6 + 3D offscreen
#   4. Préservation d'un projet utilisateur dans le répertoire d'installation
#   5. Réparation silencieuse (`--reparer`)
#   6. Désinstallation propre (`--desinstaller`) : fichiers HEXAL retirés,
#      projet utilisateur préservé, PATH utilisateur non corrompu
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
Write-Host "  TEST INSTALLATEUR WINDOWS SANS ADMINISTRATEUR — HEXAL $HexalVersion" -ForegroundColor Cyan
Write-Host "=================================================================" -ForegroundColor Cyan

# 1. Verify embedded asInvoker manifest (proves zero UAC elevation required!)
# Scan up to 2 MB to safely cover the entire PE stub regardless of MSVC toolset version
$rawBytes = [System.IO.File]::ReadAllBytes($InstallerExe)
$headLen = [Math]::Min($rawBytes.Length, 2000000)
$headAscii = [System.Text.Encoding]::ASCII.GetString($rawBytes, 0, $headLen)
if ($headAscii -notmatch 'level="asInvoker"') {
    if ($env:GITHUB_ACTIONS) { Write-Host "::error::Manifeste asInvoker introuvable dans les $headLen premiers octets de $InstallerExe" }
    throw "ÉCHEC : Le manifeste asInvoker est absent de $InstallerExe !"
}
Write-Host "  [OK] Manifeste Win32 asInvoker vérifié (zéro élévation UAC requise)" -ForegroundColor Green

# Backup current User PATH so this test leaves the host PATH 100% untouched
$origUserPath = [Environment]::GetEnvironmentVariable("Path", "User")
$testInstallDir = Join-Path $env:TEMP ("hexal_31_inst_test_" + [guid]::NewGuid().ToString("N").Substring(0, 8))
$userProjDir = Join-Path $testInstallDir "mon_projet_perso"
$userProjFile = Join-Path $userProjDir "main.hex"

try {
    # 2. Silent non-admin install (no PATH mutation flag or verify PATH hygiene safely)
    Write-Host "  [1/5] Installation silencieuse non-admin dans : $testInstallDir" -ForegroundColor Yellow
    $pInst = Start-Process -FilePath $InstallerExe -ArgumentList @("--silencieux", "--dossier", $testInstallDir, "--sans-path", "--sans-vscode", "--sans-assoc", "--sans-raccourci", "--sans-registre") -Wait -PassThru
    if ($pInst.ExitCode -ne 0) {
        throw "Échec de l'installation silencieuse (code $($pInst.ExitCode))"
    }

    $hexalInstalled = Join-Path $testInstallDir "hexal.exe"
    if (-not (Test-Path $hexalInstalled)) { throw "hexal.exe manquant après installation !" }
    if (-not (Test-Path (Join-Path $testInstallDir "HEXAL_AI_CONTEXT.md"))) { throw "HEXAL_AI_CONTEXT.md manquant après installation !" }
    if (-not (Test-Path (Join-Path $testInstallDir "AGENTS.md"))) { throw "AGENTS.md manquant après installation !" }
    if (-not (Test-Path (Join-Path $testInstallDir "hexal_install.ini"))) { throw "Manifeste d'installation (hexal_install.ini) manquant !" }
    Write-Host "  [OK] Installation non-admin réussie (compilateur, runtime, docs, contexte IA)" -ForegroundColor Green

    # 3. Run installed hexal.exe in normal user PowerShell context
    Write-Host "  [2/5] Vérification des commandes depuis l'installation propre..." -ForegroundColor Yellow
    $verOut = (& $hexalInstalled version --detail 2>&1) -join "`n"
    $verRegex = "HEXAL " + [regex]::Escape($HexalVersion)
    if ($LASTEXITCODE -ne 0 -or $verOut -notmatch $verRegex) {
        throw "hexal version --detail échoué (attendu HEXAL $HexalVersion) : $verOut"
    }
    $diagOut = (& $hexalInstalled diagnostic 2>&1) -join "`n"
    if ($LASTEXITCODE -ne 0) { throw "hexal diagnostic échoué : $diagOut" }
    $envOut = (& $hexalInstalled environnement --format json 2>&1) -join "`n"
    if ($LASTEXITCODE -ne 0) { throw "hexal environnement échoué : $envOut" }

    # Create a personal user project inside the install dir to prove uninstall NEVER deletes user projects!
    New-Item -ItemType Directory -Path $userProjDir -Force | Out-Null
    'afficher("PROJET_UTILISATEUR_OK")' | Set-Content -Path $userProjFile -Encoding UTF8
    $runUser = (& $hexalInstalled $userProjFile 2>&1) -join "`n"
    if ($LASTEXITCODE -ne 0 -or $runUser -notmatch "PROJET_UTILISATEUR_OK") {
        throw "Exécution directe fichier .hex échouée : $runUser"
    }

    # Test 3D offscreen from installed copy if hexal_3d.dll was bundled
    if (Test-Path (Join-Path $testInstallDir "hexal_3d.dll")) {
        $prevQpa = $env:QT_QPA_PLATFORM
        $env:QT_QPA_PLATFORM = "offscreen"
        try {
            $t29 = Join-Path $testInstallDir "exemples\tutoriels\29_scene_3d_interactive.hex"
            if (Test-Path $t29) {
                & $hexalInstalled $t29 --auto-test *> $null
                if ($LASTEXITCODE -ne 0) { throw "Tutoriel 29 (3D) échoué depuis l'installation propre !" }
                Write-Host "  [OK] Module 3D (graphique3d) et Qt 6 opérationnels depuis l'installation propre" -ForegroundColor Green
            }
        } finally {
            $env:QT_QPA_PLATFORM = $prevQpa
        }
    }

    # 4. Repair test: delete README.md, run --reparer, verify README.md is restored
    Write-Host "  [3/5] Test de réparation (--reparer)..." -ForegroundColor Yellow
    $readmeInst = Join-Path $testInstallDir "README.md"
    if (Test-Path $readmeInst) { Remove-Item $readmeInst -Force }
    $pRep = Start-Process -FilePath $InstallerExe -ArgumentList @("--silencieux", "--reparer", "--dossier", $testInstallDir, "--sans-path", "--sans-vscode", "--sans-assoc", "--sans-raccourci", "--sans-registre") -Wait -PassThru
    if ($pRep.ExitCode -ne 0 -or -not (Test-Path $readmeInst)) {
        throw "La réparation silencieuse n'a pas restauré les fichiers !"
    }
    Write-Host "  [OK] Réparation validée" -ForegroundColor Green

    # 5. Uninstall test: verify HEXAL binaries removed AND user project preserved!
    Write-Host "  [4/5] Test de désinstallation propre (--desinstaller)..." -ForegroundColor Yellow
    $pUn = Start-Process -FilePath $InstallerExe -ArgumentList @("--silencieux", "--desinstaller", "--dossier", $testInstallDir, "--sans-path", "--sans-assoc", "--sans-raccourci", "--sans-registre") -Wait -PassThru
    if ($pUn.ExitCode -ne 0) { throw "Échec désinstallation silencieuse (code $($pUn.ExitCode))" }
    if (Test-Path $hexalInstalled) { throw "hexal.exe encore présent après désinstallation !" }
    if (-not (Test-Path $userProjFile)) { throw "ÉCHEC CRITIQUE : le projet utilisateur a été supprimé lors de la désinstallation !" }
    Write-Host "  [OK] Désinstallation propre validée (binaires supprimés, projet personnel préservé)" -ForegroundColor Green

    # 6. Verify User PATH was never corrupted
    $afterUserPath = [Environment]::GetEnvironmentVariable("Path", "User")
    if ($afterUserPath -ne $origUserPath) {
        throw "Le PATH utilisateur a été modifié inopinément !"
    }
    Write-Host "  [5/5] Intégrité du PATH utilisateur vérifiée" -ForegroundColor Green
    Write-Host ""
    Write-Host "INSTALLATEUR_NON_ADMIN_OK (HEXAL $HexalVersion)" -ForegroundColor Green
} catch {
    if ($env:GITHUB_ACTIONS) { Write-Host "::error::test_installer_non_admin.ps1: $_" }
    throw
} finally {
    Remove-Item $testInstallDir -Recurse -Force -ErrorAction SilentlyContinue
}
