# ============================================================================
# HEXAL 3.1.0 — Script officiel de signature Authenticode + Horodatage RFC 3161
#
# RÈGLE DE CONFIANCE ET D'HONNÊTETÉ :
#   • Signe UNIQUEMENT avec un vrai certificat Authenticode (PFX ou magasin Windows).
#   • Ajoute systématiquement un horodatage RFC 3161 (SHA-256) pour pérenniser la signature.
#   • Ne contourne JAMAIS Windows Defender ni SmartScreen.
#   • Ne prétend JAMAIS qu'un binaire est signé si aucun certificat valide n'est fourni.
# ============================================================================
param(
    [Parameter(Mandatory = $true)]
    [string]$Fichier,
    [string]$CertPath = "",
    [string]$CertPassword = "",
    [string]$Thumbprint = "",
    [string]$TimestampUrl = "http://timestamp.digicert.com",
    [string]$Description = "HEXAL 3.1.0 — Écosystème de programmation français",
    [string]$Url = "https://github.com/Ronaa2/HEXAL-"
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path $Fichier)) {
    throw "Fichier introuvable pour la signature : $Fichier"
}

if (-not $CertPath -and $env:HEXAL_SIGN_PFX) { $CertPath = $env:HEXAL_SIGN_PFX }
if (-not $CertPassword -and $env:HEXAL_SIGN_PASSWORD) { $CertPassword = $env:HEXAL_SIGN_PASSWORD }
if (-not $Thumbprint -and $env:HEXAL_SIGN_THUMBPRINT) { $Thumbprint = $env:HEXAL_SIGN_THUMBPRINT }

if (-not $CertPath -and -not $Thumbprint) {
    Write-Warning "Aucun certificat Authenticode configuré (HEXAL_SIGN_PFX / HEXAL_SIGN_THUMBPRINT)."
    Write-Warning "Le fichier reste NON SIGNÉ : $Fichier"
    Write-Warning "Consultez docs/securite/signature-smartscreen.md pour obtenir et configurer un certificat officiel."
    exit 2
}

# Locate signtool.exe from Windows SDK
$signtool = Get-Command signtool.exe -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source
if (-not $signtool) {
    $kitRoot = "C:\Program Files (x86)\Windows Kits\10\bin"
    if (Test-Path $kitRoot) {
        $signtool = Get-ChildItem $kitRoot -Recurse -Filter "signtool.exe" -ErrorAction SilentlyContinue |
            Where-Object { $_.FullName -match "\\x64\\signtool\.exe$" } |
            Sort-Object FullName -Descending |
            Select-Object -First 1 -ExpandProperty FullName
    }
}
if (-not $signtool) {
    throw "signtool.exe (Windows 10/11 SDK) introuvable. Installez le composant Windows SDK Signing Tools."
}

$argsSign = @("sign", "/fd", "SHA256", "/tr", $TimestampUrl, "/td", "SHA256", "/d", $Description, "/du", $Url)
if ($CertPath) {
    if (-not (Test-Path $CertPath)) { throw "Certificat PFX introuvable : $CertPath" }
    $argsSign += @("/f", $CertPath)
    if ($CertPassword) { $argsSign += @("/p", $CertPassword) }
} elseif ($Thumbprint) {
    $argsSign += @("/sha1", $Thumbprint)
}
$argsSign += $Fichier

Write-Host "Signature Authenticode SHA-256 + RFC 3161 : $Fichier" -ForegroundColor Cyan
& $signtool @argsSign
if ($LASTEXITCODE -ne 0) {
    throw "Échec de signtool.exe (code $LASTEXITCODE)."
}

# Mandatory post-sign verification
& $signtool verify /pa /v $Fichier | Out-Null
if ($LASTEXITCODE -ne 0) {
    throw "La vérification Authenticode (/pa) a échoué pour $Fichier."
}

$sig = Get-AuthenticodeSignature $Fichier
Write-Host "Signature vérifiée : Statut=$($sig.Status), Sujet=$($sig.SignerCertificate.Subject)" -ForegroundColor Green
exit 0
