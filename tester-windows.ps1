$ErrorActionPreference = "Continue"
$root = $PSScriptRoot
$hexalVer = (Get-Content (Join-Path $root "VERSION") -Raw).Trim()
$hexal = Join-Path $root "hexal.exe"
$unitExe = Join-Path $root "build\Release\hexal_unit_tests.exe"
$setupExe = Join-Path $root "distribution\windows\HEXAL-$hexalVer-Setup.exe"
if (-not (Test-Path $setupExe)) { $setupExe = Join-Path $root "HEXAL-$hexalVer-Setup.exe" }

if (-not (Test-Path $hexal)) {
    throw "hexal.exe introuvable. Lancez d'abord construire-windows.bat."
}

$env:QT_QPA_PLATFORM = "offscreen"

$failed = 0
$passed = 0
$failDetails = [System.Collections.Generic.List[string]]::new()
function Fail([string]$msg) {
    $script:failed++
    $script:failDetails.Add($msg)
    Write-Host "  $msg" -ForegroundColor Red
    if ($env:GITHUB_ACTIONS) { Write-Host "::error::$msg" }
}

Write-Host "==============================================================" -ForegroundColor Magenta
Write-Host "    SUITE DE VALIDATION COMPLETE — HEXAL $hexalVer" -ForegroundColor Magenta
Write-Host "==============================================================" -ForegroundColor Magenta

# 1. Tests unitaires C++
if (Test-Path $unitExe) {
    Write-Host "`n[1/11] Tests unitaires C++ (Lexer, Parser, Sema, Diag 3.0, Opt 3.0, Sec, AI, x86-64, PE/ELF/Mach-O)..." -ForegroundColor Cyan
    & $unitExe
    if ($LASTEXITCODE -ne 0) { $failed++ } else { $passed++ }
}

# 2. Exemples historiques 0.5.0 (compatibilité ascendante)
Write-Host "`n[2/11] Exemples historiques 0.5.0 (VM + PE natif x86-64 sans C++)..." -ForegroundColor Cyan
$outDir = Join-Path $root "build\tests-natifs"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
foreach ($name in @("bonjour", "boucles", "controle", "listes", "types")) {
    $src = Join-Path $root "exemples\$name.hex"
    $exe = Join-Path $outDir "$name.exe"
    $vmOut = (& $hexal $src 2>&1) -join "`n"
    if ($LASTEXITCODE -ne 0) { Write-Host "  [ECHEC VM] $name : $vmOut" -ForegroundColor Red; $failed++; continue }
    & $hexal compiler $src -o $exe --sans-cache | Out-Null
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $exe)) { Write-Host "  [ECHEC COMPILE] $name" -ForegroundColor Red; $failed++; continue }
    $natOut = (& $exe 2>&1) -join "`n"
    if ($LASTEXITCODE -ne 0 -or $vmOut -ne $natOut) { Write-Host "  [ECHEC NATIF] $name" -ForegroundColor Red; $failed++; continue }
    Write-Host "  [OK] exemples\$name.hex (hexal direct === PE natif)" -ForegroundColor Green
    $passed++
}
$null = cmd /c "`"$hexal`" verifier `"$(Join-Path $root 'exemples\erreur-type.hex')`" >nul 2>&1"
if ($LASTEXITCODE -eq 0) { Write-Host "  [ECHEC] erreur-type.hex non rejeté" -ForegroundColor Red; $failed++ }
else { Write-Host "  [OK] exemples\erreur-type.hex rejeté" -ForegroundColor Green; $passed++ }

# 3. Suite d'intégration complète (22 tests : 1.0 + 2.0 Qt/SQLite/Async + 3.0 REST/JWT/XML/IA/3D + 3.1 Langage/Écosystème)
Write-Host "`n[3/12] Suite d'intégration & stress (22 tests — VM + PE natif x86-64)..." -ForegroundColor Cyan
$integDir = Join-Path $root "build\tests-integ"
New-Item -ItemType Directory -Force -Path $integDir | Out-Null
foreach ($dll in @("hexal_qt6.dll", "hexal_3d.dll")) {
    if (Test-Path (Join-Path $root $dll)) {
        Copy-Item (Join-Path $root $dll) (Join-Path $integDir $dll) -Force
    }
}
$integFiles = Get-ChildItem (Join-Path $root "tests\integration\*.hex") | Where-Object { $_.Name -ne "lib_calc.hex" } | Sort-Object Name
foreach ($f in $integFiles) {
    $exe = Join-Path $integDir ($f.BaseName + ".exe")
    $vmOut = (& $hexal lancer $f.FullName 2>&1) -join "`n"
    if ($LASTEXITCODE -ne 0) { Fail "[ECHEC VM] $($f.Name) : $vmOut"; continue }
    & $hexal compiler $f.FullName -o $exe --sans-cache | Out-Null
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $exe)) { Fail "[ECHEC COMPILE] $($f.Name)"; continue }
    $natOut = (& $exe 2>&1) -join "`n"
    if ($LASTEXITCODE -ne 0) { Fail "[ECHEC NATIF] $($f.Name) : $natOut"; continue }
    Write-Host "  [OK] $($f.Name) -> $natOut" -ForegroundColor Green
    $passed++
}

# 4. Tests négatifs (incluant suggestions orthographiques multilingues 3.0)
Write-Host "`n[4/11] Tests négatifs & diagnostics multilingues (FR/EN/ES/DE)..." -ForegroundColor Cyan
$negFiles = Get-ChildItem (Join-Path $root "tests\negatifs\*.hex") | Where-Object { $_.Name -ne "err_circulaire_b.hex" } | Sort-Object Name
foreach ($nf in $negFiles) {
    $null = cmd /c "`"$hexal`" verifier `"$($nf.FullName)`" >nul 2>&1"
    if ($LASTEXITCODE -eq 0) { Write-Host "  [ECHEC] $($nf.Name) aurait dû être rejeté" -ForegroundColor Red; $failed++ }
    else { Write-Host "  [OK] $($nf.Name) rejeté" -ForegroundColor Green; $passed++ }
}
$typoFile = Join-Path $root "tests\negatifs\err_typo_suggestion.hex"
$enOut = (& $hexal verifier $typoFile --langue en 2>&1) -join "`n"
if ($enOut.Contains("E3021") -and $enOut.Contains("UNDECLARED IDENTIFIER")) {
    Write-Host "  [OK] Diagnostic anglais (--langue en) + code E3021 stable" -ForegroundColor Green
    $passed++
} else {
    Write-Host "  [ECHEC] Diagnostic anglais inattendu : $enOut" -ForegroundColor Red
    $failed++
}

# 5. 35 tutoriels progressifs exécutables (VM + PE natif)
Write-Host "`n[5/12] Validation exécutable des 35 tutoriels progressifs (VM + PE natif)..." -ForegroundColor Cyan
$tutoDir = Join-Path $root "build\tutos"
New-Item -ItemType Directory -Force -Path $tutoDir | Out-Null
foreach ($dll in @("hexal_qt6.dll", "hexal_3d.dll")) {
    if (Test-Path (Join-Path $root $dll)) {
        Copy-Item (Join-Path $root $dll) (Join-Path $tutoDir $dll) -Force
    }
}
$tutoFiles = Get-ChildItem (Join-Path $root "exemples\tutoriels\*.hex") | Where-Object { $_.Name -ne "geometrie.hex" } | Sort-Object Name
foreach ($tf in $tutoFiles) {
    $exe = Join-Path $tutoDir ($tf.BaseName + ".exe")
    & $hexal lancer $tf.FullName --auto-test *> $null
    if ($LASTEXITCODE -ne 0) { Fail "[ECHEC VM TUTO] $($tf.Name)"; continue }
    & $hexal compiler $tf.FullName -o $exe --sans-cache *> $null
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $exe)) { Fail "[ECHEC COMPILE TUTO] $($tf.Name)"; continue }
    & $exe --auto-test *> $null
    if ($LASTEXITCODE -ne 0) { Fail "[ECHEC NATIF TUTO] $($tf.Name)"; continue }
    Write-Host "  [OK] $($tf.Name) (VM + PE natif)" -ForegroundColor Green
    $passed++
}

# 6. 5 Applications de démonstration (4 GUI Qt 6 + HEXAL 3D Studio)
Write-Host "`n[6/11] Validation des 5 applications de démonstration (Qt 6 + 3D OpenGL)..." -ForegroundColor Cyan
$demoDir = Join-Path $root "build\demos"
New-Item -ItemType Directory -Force -Path $demoDir | Out-Null
foreach ($dll in @("hexal_qt6.dll", "hexal_3d.dll")) {
    if (Test-Path (Join-Path $root $dll)) {
        Copy-Item (Join-Path $root $dll) (Join-Path $demoDir $dll) -Force
    }
}
foreach ($app in @("hexal_calculator", "hexal_notes", "hexal_dashboard", "hexal_file_explorer", "hexal_3d_studio")) {
    $appRoot = Join-Path $root "applications\$app"
    $entry = Join-Path $appRoot "src\principal.hex"
    $exe = Join-Path $demoDir "$app.exe"
    Push-Location $appRoot
    try {
        $vmOut = (& $hexal $entry --auto-test 2>&1) -join " "
        if ($LASTEXITCODE -ne 0) { Fail "[ECHEC VM APP] $app : $vmOut"; continue }
        & $hexal compiler $entry -o $exe --sans-cache *> $null
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path $exe)) { Fail "[ECHEC COMPILE APP] $app"; continue }
        $natOut = (& $exe --auto-test 2>&1) -join " "
        if ($LASTEXITCODE -ne 0) { Fail "[ECHEC NATIF APP] $app : $natOut"; continue }
        Write-Host "  [OK] applications\$app -> $natOut" -ForegroundColor Green
        $passed++
    } finally {
        Pop-Location
    }
}

# 7. Fonctionnalités AI-Native, Diagnostic, Corriger, Sécurité & Cache Incrémental
Write-Host "`n[7/12] Outils HEXAL $hexalVer (diagnostic, environnement, corriger, exports JSON, securite analyser, cache SHA-256)..." -ForegroundColor Cyan
try {
    $diagObj = (& $hexal diagnostic --format json) | ConvertFrom-Json
    if ($diagObj.version -ne $hexalVer -or $diagObj.nb_modules_standard -ne 31 -or -not $diagObj.sain) {
        throw "diagnostic JSON invalide (version=$($diagObj.version), attendu=$hexalVer)"
    }
    $anObj = (& $hexal analyser (Join-Path $root "exemples\bonjour.hex") --format json) | ConvertFrom-Json
    if ($anObj.schema_version -ne $hexalVer -or -not $anObj.ast -or -not $anObj.types) {
        throw "analyser JSON invalide (schema_version=$($anObj.schema_version), attendu=$hexalVer)"
    }
    $docObj = (& $hexal documentation --format json) | ConvertFrom-Json
    if ($docObj.nb_modules_standard -ne 31) { throw "documentation JSON nb_modules != 31" }

    # Test hexal corriger (preview without modifying + --appliquer --oui on temp copy)
    $tmpFix = Join-Path $env:TEMP "hexal_corriger_test.hex"
    Set-Content -Path $tmpFix -Encoding UTF8 -Value "variable résultat = 10`nafficher(resultat)`n"
    $prevOut = (& $hexal corriger $tmpFix 2>&1) -join "`n"
    $afterPreview = Get-Content $tmpFix -Raw -Encoding UTF8
    if ($afterPreview -notmatch "afficher\(resultat\)") { throw "hexal corriger a modifié le fichier en mode aperçu !" }
    & $hexal corriger $tmpFix --appliquer --oui *> $null
    $afterApply = Get-Content $tmpFix -Raw -Encoding UTF8
    Remove-Item $tmpFix -Force -ErrorAction SilentlyContinue
    if ($afterApply -notmatch "afficher\(résultat\)") { throw "hexal corriger --appliquer n'a pas corrigé le fichier" }

    # Test hexal securite analyser on clean & vulnerable temp file
    $tmpVuln = Join-Path $env:TEMP "hexal_sec_vuln_test.hex"
    Set-Content -Path $tmpVuln -Encoding UTF8 -Value "variable cle_api = `"sk-1234567890abcdefghij123456`"`n"
    $secJson = (& $hexal securite analyser $tmpVuln --format json) | ConvertFrom-Json
    $secRc = $LASTEXITCODE
    Remove-Item $tmpVuln -Force -ErrorAction SilentlyContinue
    if ($secRc -eq 0 -or $secJson.resume.total -lt 1 -or $secJson.alertes[0].code -ne "SEC001") {
        throw "securite analyser n'a pas détecté SEC001 (rc=$secRc, total=$($secJson.resume.total))"
    }

    # Test incremental SHA-256 build cache hit
    $cacheExe = Join-Path $outDir "cache_test.exe"
    & $hexal compiler (Join-Path $root "exemples\bonjour.hex") -o $cacheExe *> $null
    $hitOut = (& $hexal compiler (Join-Path $root "exemples\bonjour.hex") -o $cacheExe 2>&1) -join "`n"
    if (-not $hitOut.Contains("cache incrémental")) { throw "Cache incrémental non activé au 2e build : $hitOut" }

    # Test `hexal version --detail`, wildcard error E1002 & `hexal executer`
    $verDet = (& $hexal version --detail 2>&1) -join "`n"
    if ($LASTEXITCODE -ne 0 -or -not $verDet.Contains("Compilateur") -or -not $verDet.Contains("graphique3d")) {
        throw "hexal version --detail incomplet"
    }
    $wildOut = (& $hexal "exemples\bonjour.hex*" 2>&1) -join "`n"
    if ($LASTEXITCODE -eq 0 -or -not $wildOut.Contains("E1002") -or -not $wildOut.Contains("générique")) {
        throw "Erreur jokers E1002 attendue, obtenu : $wildOut"
    }
    $execOut = (& $hexal executer "exemples\bonjour*.hex" 2>&1) -join "`n"
    if ($LASTEXITCODE -ne 0 -or -not $execOut.Contains("1 réussi")) {
        throw "hexal executer motif échoué : $execOut"
    }

    Write-Host "  [OK] diagnostic, version --detail, jokers E1002, executer, analyser/documentation JSON, corriger, securite SEC001, cache" -ForegroundColor Green
    $passed++
} catch {
    Fail "[ECHEC 3.0 TOOLS] $_"
}

# 8. CLI, Paquets SHA-256 (`dependances`/`supprimer`), `publier` + `verifier-integrite` & Cross-cibles
Write-Host "`n[8/11] CLI 3.0 (modèles, paquets SHA-256, publier + manifeste SHA-256, ELF64/Mach-O)..." -ForegroundColor Cyan
$cliTmp = Join-Path $root "build\tmp_cli_test"
if (Test-Path $cliTmp) { Remove-Item -Recurse -Force $cliTmp }
New-Item -ItemType Directory -Force -Path $cliTmp | Out-Null
Push-Location $cliTmp
try {
    & $hexal nouveau ma_lib --modele bibliotheque *> $null
    Set-Content -Path (Join-Path $cliTmp "ma_lib\src\index.hex") -Encoding UTF8 -Value "fonction doubler_pkg(x: entier) -> entier`n    retourner x * 2`nfin`n"
    & $hexal nouveau mon_app --modele console *> $null
    Push-Location (Join-Path $cliTmp "mon_app")
    & $hexal installer ..\ma_lib *> $null
    if ($LASTEXITCODE -ne 0) { throw "hexal installer a échoué" }
    & $hexal dependances *> $null
    if ($LASTEXITCODE -ne 0) { throw "hexal dependances (SHA-256) a échoué" }
    Set-Content -Path "src\principal.hex" -Encoding UTF8 -Value "importer ma_lib`nafficher(`"Pkg=`", ma_lib.doubler_pkg(21))`n"
    & $hexal construire *> $null
    if ($LASTEXITCODE -ne 0) { throw "hexal construire a échoué" }
    $appOut = (& ".\dist\mon_app.exe" 2>&1) -join "`n"
    if ($LASTEXITCODE -ne 0 -or -not $appOut.Contains("42")) { throw "dist\mon_app.exe a produit : $appOut" }
    & $hexal publier *> $null
    if ($LASTEXITCODE -ne 0) { throw "hexal publier console a échoué" }
    & $hexal verifier-integrite dist\mon_app *> $null
    if ($LASTEXITCODE -ne 0) { throw "hexal verifier-integrite a échoué" }
    & $hexal supprimer ma_lib *> $null
    if ($LASTEXITCODE -ne 0) { throw "hexal supprimer a échoué" }
    & $hexal nettoyer *> $null
    Pop-Location

    & $hexal nouveau app_gui --modele widgets *> $null
    Push-Location (Join-Path $cliTmp "app_gui")
    & $hexal src\principal.hex --auto-test *> $null
    if ($LASTEXITCODE -ne 0) { throw "modèle widgets échec" }
    Pop-Location

    & $hexal nouveau app_qml --modele quick *> $null
    Push-Location (Join-Path $cliTmp "app_qml")
    & $hexal src\principal.hex --auto-test *> $null
    if ($LASTEXITCODE -ne 0) { throw "modèle quick échec" }
    Pop-Location

    Write-Host "  [OK] CLI 3.0 : modèles, paquets SHA-256, dependances, supprimer, publier & verifier-integrite" -ForegroundColor Green
    $passed++
} catch {
    Fail "[ECHEC CLI] $_"
} finally {
    Pop-Location
    Remove-Item -Recurse -Force $cliTmp -ErrorAction SilentlyContinue
}

# Test réel de `hexal publier` + `verifier-integrite` + exécution hors PATH Qt sur HEXAL Calculator
$pubTmp = Join-Path $root "build\tmp_publish_calc"
if (Test-Path $pubTmp) { Remove-Item -Recurse -Force $pubTmp }
Copy-Item (Join-Path $root "applications\hexal_calculator") $pubTmp -Recurse
Push-Location $pubTmp
try {
    $pubLog = (& $hexal publier 2>&1) -join " "
    $pubExe = Join-Path $pubTmp "dist\HEXAL_Calculator\HEXAL_Calculator.exe"
    $pubQt = Join-Path $pubTmp "dist\HEXAL_Calculator\hexal_qt6.dll"
    $pub3d = Join-Path $pubTmp "dist\HEXAL_Calculator\hexal_3d.dll"
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $pubExe) -or -not (Test-Path $pubQt) -or (Test-Path $pub3d)) {
        throw "Dépendances intelligentes incorrectes (pubLog=$pubLog)"
    }
    $hasQtCore = (Test-Path (Join-Path $pubTmp "dist\HEXAL_Calculator\Qt6Core.dll")) -or (Test-Path (Join-Path $pubTmp "dist\HEXAL_Calculator\qt\Qt6Core.dll"))
    if (-not $hasQtCore) {
        throw "Qt6Core.dll absent après hexal publier (pubLog=$pubLog)"
    }
    & $hexal verifier-integrite (Join-Path $pubTmp "dist\HEXAL_Calculator") *> $null
    if ($LASTEXITCODE -ne 0) { throw "verifier-integrite sur HEXAL_Calculator a échoué" }
    $oldPath = $env:PATH; $oldQtDir = $env:HEXAL_QT_DIR; $oldPlug = $env:QT_PLUGIN_PATH
    try {
        $env:PATH = (($oldPath -split ';') | Where-Object { $_ -notmatch 'Qt' }) -join ';'
        $env:HEXAL_QT_DIR = ""; $env:QT_PLUGIN_PATH = ""
        $pubOut = (& $pubExe --auto-test 2>&1) -join " "
        $pubCode = $LASTEXITCODE
    } finally {
        $env:PATH = $oldPath; $env:HEXAL_QT_DIR = $oldQtDir; $env:QT_PLUGIN_PATH = $oldPlug
    }
    if ($pubCode -ne 0 -or -not $pubOut.Contains("CALC_APP_OK")) {
        throw "Application publiée échouée sans Qt dans PATH (code=$pubCode) : $pubOut"
    }
    Write-Host "  [OK] hexal publier (Qt 6 sans 3D superflu + SHA-256 vérifié + hors PATH Qt) -> $pubOut" -ForegroundColor Green
    $passed++
} catch {
    Fail "[ECHEC PUBLIER] $_"
} finally {
    Pop-Location
    Remove-Item -Recurse -Force $pubTmp -ErrorAction SilentlyContinue
}

# Cross-cibles ELF64 & Mach-O 64
& $hexal compiler (Join-Path $root "exemples\bonjour.hex") --cible linux-x64 -o (Join-Path $outDir "bonjour.elf") --sans-cache *> $null
& $hexal compiler (Join-Path $root "exemples\bonjour.hex") --cible macos-x64 -o (Join-Path $outDir "bonjour.macho") --sans-cache *> $null
if ((Test-Path (Join-Path $outDir "bonjour.elf")) -and (Test-Path (Join-Path $outDir "bonjour.macho"))) {
    Write-Host "  [OK] Génération ELF64 (linux-x64) et Mach-O 64 (macos-x64)" -ForegroundColor Green
    $passed++
} else {
    Write-Host "  [ECHEC] Cross-cibles ELF64 / Mach-O 64" -ForegroundColor Red
    $failed++
}

# 9. Serveurs IDE & IA : LSP, DAP et MCP Officiel
Write-Host "`n[9/11] Serveurs LSP (`hexal lsp`), DAP (`hexal dap`) et MCP Officiel (`hexal mcp`)..." -ForegroundColor Cyan
if (Get-Command node -ErrorAction SilentlyContinue) {
    & node (Join-Path $root "vscode-hexal\test_lsp.js") *> $null
    if ($LASTEXITCODE -eq 0) { Write-Host "  [OK] Serveur LSP natif (hexal lsp)" -ForegroundColor Green; $passed++ }
    else { Write-Host "  [ECHEC] Serveur LSP" -ForegroundColor Red; $failed++ }

    & node (Join-Path $root "vscode-hexal\test_dap.js") *> $null
    if ($LASTEXITCODE -eq 0) { Write-Host "  [OK] Débogueur DAP natif (hexal dap)" -ForegroundColor Green; $passed++ }
    else { Write-Host "  [ECHEC] Débogueur DAP" -ForegroundColor Red; $failed++ }

    $mcpOut = (& node (Join-Path $root "tests\test_mcp.js") $hexal 2>&1) -join " "
    if ($LASTEXITCODE -eq 0) { Write-Host "  [OK] $mcpOut" -ForegroundColor Green; $passed++ }
    else { Write-Host "  [ECHEC] Serveur MCP : $mcpOut" -ForegroundColor Red; $failed++ }

    $httpOut = (& node (Join-Path $root "tests\test_http_server.js") $hexal 2>&1) -join " "
    if ($LASTEXITCODE -eq 0) { Write-Host "  [OK] $httpOut" -ForegroundColor Green; $passed++ }
    else { Fail "[ECHEC] Serveur HTTP externe : $httpOut" }

    $diag50Out = (& node (Join-Path $root "tests\test_50_diagnostics.js") $hexal 2>&1) -join " "
    if ($LASTEXITCODE -eq 0) { Write-Host "  [OK] $diag50Out" -ForegroundColor Green; $passed++ }
    else { Fail "[ECHEC] 50+ Diagnostics FR/JSON : $diag50Out" }

    $eco31Out = (& node (Join-Path $root "tests\test_ecosystem_31.js") $hexal 2>&1) -join " "
    if ($LASTEXITCODE -eq 0) { Write-Host "  [OK] $eco31Out" -ForegroundColor Green; $passed++ }
    else { Fail "[ECHEC] Écosystème 3.1 : $eco31Out" }

    $aiCtxOut = (& node (Join-Path $root "tests\valider_ai_context.js") $hexal 2>&1) -join " "
    if ($LASTEXITCODE -eq 0) { Write-Host "  [OK] $aiCtxOut" -ForegroundColor Green; $passed++ }
    else { Fail "[ECHEC] Validateur HEXAL_AI_CONTEXT.md : $aiCtxOut" }
}

# Test réel de publication autonome d'une application 3D (`applications\hexal_3d_studio`)
$pub3dTmp = Join-Path $root "build\tmp_publish_3d"
if (Test-Path $pub3dTmp) { Remove-Item -Recurse -Force $pub3dTmp }
Copy-Item (Join-Path $root "applications\hexal_3d_studio") $pub3dTmp -Recurse
Push-Location $pub3dTmp
try {
    $pub3dLog = (& $hexal publier 2>&1) -join " "
    $p3Exe = Join-Path $pub3dTmp "dist\HEXAL_3D_Studio\HEXAL_3D_Studio.exe"
    $p3Dll = Join-Path $pub3dTmp "dist\HEXAL_3D_Studio\hexal_3d.dll"
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $p3Exe) -or -not (Test-Path $p3Dll)) {
        throw "Artefacts dist/HEXAL_3D_Studio ou hexal_3d.dll manquants (log=$pub3dLog)"
    }
    $hasQt3dCore = (Test-Path (Join-Path $pub3dTmp "dist\HEXAL_3D_Studio\Qt6Core.dll")) -or (Test-Path (Join-Path $pub3dTmp "dist\HEXAL_3D_Studio\qt\Qt6Core.dll"))
    if (-not $hasQt3dCore) {
        throw "Qt6Core.dll absent après hexal publier 3D (log=$pub3dLog)"
    }
    & $hexal verifier-integrite (Join-Path $pub3dTmp "dist\HEXAL_3D_Studio") *> $null
    if ($LASTEXITCODE -ne 0) { throw "verifier-integrite sur HEXAL_3D_Studio échoué" }
    Push-Location (Join-Path $pub3dTmp "dist\HEXAL_3D_Studio")
    try {
        $oldPath = $env:PATH; $oldQtDir = $env:HEXAL_QT_DIR; $oldPlug = $env:QT_PLUGIN_PATH
        try {
            $env:PATH = (($oldPath -split ';') | Where-Object { $_ -notmatch 'Qt' }) -join ';'
            $env:HEXAL_QT_DIR = ""; $env:QT_PLUGIN_PATH = ""
            $p3Out = (& $p3Exe --auto-test 2>&1) -join " "
            $p3Code = $LASTEXITCODE
        } finally {
            $env:PATH = $oldPath; $env:HEXAL_QT_DIR = $oldQtDir; $env:QT_PLUGIN_PATH = $oldPlug
        }
    } finally {
        Pop-Location
    }
    if ($p3Code -ne 0 -or -not $p3Out.Contains("validation automatique réussie")) {
        throw "Application 3D publiée échouée hors PATH Qt (code=$p3Code) : $p3Out"
    }
    Write-Host "  [OK] hexal publier 3D (HEXAL_3D_Studio + hexal_3d.dll + SHA-256 + rendu PNG hors PATH Qt)" -ForegroundColor Green
    $passed++
} catch {
    Fail "[ECHEC PUBLIER 3D] $_"
} finally {
    Pop-Location
    Remove-Item -Recurse -Force $pub3dTmp -ErrorAction SilentlyContinue
}

# 10. Installateur & Désinstallateur Windows SANS droits admin (asInvoker + Install + Repair + Uninstall sûr)
Write-Host "`n[10/12] Installateur Windows HEXAL-$hexalVer-Setup.exe (asInvoker, Install, Réparation, Désinstallation)..." -ForegroundColor Cyan
if (Test-Path $setupExe) {
    $instDir = Join-Path $env:TEMP "HEXAL_CI_INSTALL_TEST"
    if (Test-Path $instDir) { Remove-Item -Recurse -Force $instDir }
    try {
        $pInst = Start-Process -FilePath $setupExe -ArgumentList @("--silencieux", "--dossier", $instDir, "--sans-vscode") -Wait -PassThru
        if ($pInst.ExitCode -ne 0) { throw "Installation échouée ($($pInst.ExitCode))" }
        $p1 = [Environment]::GetEnvironmentVariable("Path", "User")
        $c1 = @($p1 -split ';' | Where-Object { $_.TrimEnd('\') -ieq $instDir.TrimEnd('\') }).Count
        if ($c1 -ne 1 -or -not (Test-Path (Join-Path $instDir "hexal.exe")) -or -not (Test-Path (Join-Path $instDir "hexal_3d.dll"))) {
            throw "PATH ou binaires invalides après install (count=$c1)"
        }
        $vOut = (& (Join-Path $instDir "hexal.exe") version 2>&1) -join ""
        if (-not $vOut.Contains($hexalVer)) { throw "Version inattendue : $vOut (attendu $hexalVer)" }

        # Créer un projet utilisateur pour prouver qu'il survit à la désinstallation !
        New-Item -ItemType Directory -Force -Path (Join-Path $instDir "projet_perso") | Out-Null
        Set-Content -Path (Join-Path $instDir "projet_perso\main.hex") -Encoding UTF8 -Value 'afficher("OK")'

        $pRep = Start-Process -FilePath $setupExe -ArgumentList @("--silencieux", "--reparer", "--dossier", $instDir, "--sans-vscode") -Wait -PassThru
        if ($pRep.ExitCode -ne 0) { throw "Réparation échouée ($($pRep.ExitCode))" }
        $p2 = [Environment]::GetEnvironmentVariable("Path", "User")
        $c2 = @($p2 -split ';' | Where-Object { $_.TrimEnd('\') -ieq $instDir.TrimEnd('\') }).Count
        if ($c2 -ne 1) { throw "Doublon PATH détecté après réparation (count=$c2)" }

        $pUn = Start-Process -FilePath $setupExe -ArgumentList @("--silencieux", "--desinstaller", "--dossier", $instDir) -Wait -PassThru
        if ($pUn.ExitCode -ne 0) { throw "Désinstallation échouée ($($pUn.ExitCode))" }
        $p3 = [Environment]::GetEnvironmentVariable("Path", "User")
        $c3 = @($p3 -split ';' | Where-Object { $_.TrimEnd('\') -ieq $instDir.TrimEnd('\') }).Count
        if ($c3 -ne 0 -or (Test-Path (Join-Path $instDir "hexal.exe")) -or -not (Test-Path (Join-Path $instDir "projet_perso\main.hex"))) {
            throw "Nettoyage ou préservation projet invalide après désinstallation (path_count=$c3)"
        }
        Write-Host "  [OK] Installateur Windows $hexalVer (asInvoker + PATH unique + Réparation + Désinstallation sûre)" -ForegroundColor Green
        $passed++
    } catch {
        Fail "[ECHEC INSTALLATEUR] $_"
    } finally {
        Remove-Item -Recurse -Force $instDir -ErrorAction SilentlyContinue
    }
}

# 11. Vérification du VSIX VS Code
Write-Host "`n[11/12] Vérification de l'extension VS Code $hexalVer..." -ForegroundColor Cyan
$vsixPath = Join-Path $root "vscode-hexal\hexal-language-$hexalVer.vsix"
if (Test-Path $vsixPath) {
    Write-Host "  [OK] vscode-hexal\hexal-language-$hexalVer.vsix ($([math]::Round((Get-Item $vsixPath).Length / 1KB, 1)) Ko)" -ForegroundColor Green
    $passed++
} else {
    Fail "hexal-language-$hexalVer.vsix introuvable"
}

Write-Host "`n==============================================================" -ForegroundColor Magenta
if ($failed -eq 0) {
    Write-Host "  TOUS LES TESTS HEXAL $hexalVer ONT REUSSI ! ($passed groupes valides, 0 echec)" -ForegroundColor Green
    exit 0
} else {
    Write-Host "  ECHEC : $failed echec(s) sur $($passed + $failed) groupes." -ForegroundColor Red
    if ($env:GITHUB_ACTIONS -and $failDetails.Count -gt 0) {
        Write-Host ("::error::Echecs tester-windows.ps1: " + ($failDetails -join " | "))
    }
    exit 1
}
