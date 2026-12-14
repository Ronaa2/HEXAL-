# Confiance Windows, Defender, SmartScreen et Signature Authenticode

Ce document explique de manière **transparente et honnête** comment HEXAL 3.1.0 améliore la confiance de ses distributions Windows tout en respectant intégralement les protections de Windows Defender et Microsoft SmartScreen.

> **Engagement strict** : HEXAL ne désactive jamais Windows Defender ni SmartScreen, ne modifie aucun paramètre de sécurité de Windows, n'emploie aucune technique d'obfuscation ou de contournement, et **ne prétend jamais qu'un binaire est signé lorsqu'aucun certificat réel n'a été utilisé**.

---

## 1. Pourquoi Windows SmartScreen peut afficher un avertissement ?

Sous Windows 10 et 11, SmartScreen évalue deux critères pour tout exécutable téléchargé depuis Internet :
1. **Signature numérique Authenticode** délivrée par une autorité de certification (CA) reconnue par Windows (DigiCert, Sectigo, GlobalSign, SSL.com, Azure Trusted Signing).
2. **Réputation historique** du certificat et du binaire (notamment nombre de téléchargements sans incident et présence dans les publications officielles GitHub Releases).

Un installateur nouvellement compilé **sans certificat commercial** — même 100 % open-source et sans code malveillant — déclenche normalement l'écran bleu *« Windows a protégé votre ordinateur »*. **La disparition complète de cet avertissement ne peut pas être garantie sans certificat Authenticode valide et réputation suffisante.**

---

## 2. Mesures déjà intégrées dans HEXAL 3.1.0

1. **Manifeste Win32 `asInvoker` intégré** (`installer/asInvoker.manifest`) :
   - Déclare explicitement à Windows que `hexal.exe` et `HEXAL-3.1.0-Setup.exe` s'exécutent avec les privilèges utilisateur standards (sans UAC ni élévation administrateur).
   - Évite l'heuristique Windows *Installer Detection* qui exigeait auparavant un terminal administrateur.
2. **Métadonnées Win32 `VERSIONINFO` complètes et icône officielle** (`installer/hexal_cli.rc`, `installer/hexal_setup.rc`, `installer/hexal.ico`) :
   - Éditeur (`Projet HEXAL`), nom de produit, description française, version `3.1.0.0`, nom original du fichier.
3. **Intégrité cryptographique SHA-256 systématique** :
   - Chaque distribution officielle inclut `SHA256SUMS.txt` et `manifeste_distribution.json`.
   - Vérification en une commande PowerShell :
     ```powershell
     Get-FileHash .\HEXAL-3.1.0-Setup.exe -Algorithm SHA256
     Get-Content .\SHA256SUMS.txt
     ```
   - Vérification d'un dossier publié par `hexal publier` :
     ```powershell
     hexal verifier-distribution .\dist\MonApplication
     ```
4. **Script de signature Authenticode + horodatage RFC 3161 prêt pour la production** :
   - [`packaging/windows/signer-authenticode.ps1`](../../packaging/windows/signer-authenticode.ps1) utilise `signtool.exe` (Windows SDK) avec hachage `SHA256`, serveur d'horodatage RFC 3161 (`/tr http://timestamp.digicert.com /td SHA256`) et vérification post-signature obligatoire (`signtool verify /pa`).
5. **Publication transparente depuis GitHub Releases** :
   - Workflow dédié [`.github/workflows/release.yml`](../../.github/workflows/release.yml) construisant les paquets depuis les sources publiques versionnées et publiant les empreintes SHA-256.

---

## 3. Comment obtenir et configurer un certificat de signature officiel

### Option A — Microsoft Azure Trusted Signing (recommandée pour projets modernes)
1. Créer un compte Azure Trusted Signing et valider votre identité (individuelle ou organisation).
2. Créer un profil de certificat *Public Trust*.
3. Intégrer l'action officielle `azure/trusted-signing-action` dans `.github/workflows/release.yml`.

### Option B — Certificat Authenticode OV ou EV (DigiCert, Sectigo, SSL.com, GlobalSign)
1. Acquérir un certificat *Code Signing* (OV ou EV — les certificats EV ou Azure Trusted Signing bâtissent une réputation SmartScreen plus rapidement).
2. Depuis juin 2023, la clé privée doit être stockée sur un jeton matériel FIPS 140-2 (HSM / YubiKey) ou un coffre HSM cloud (Azure Key Vault, DigiCert KeyLocker, SSL.com eSigner).
3. Pour signer localement avec un fichier PFX (test/entreprise) ou une empreinte du magasin Windows :
   ```powershell
   # Via empreinte du magasin de certificats Windows (recommandé avec clé matérielle)
   powershell -NoProfile -ExecutionPolicy Bypass -File packaging\windows\signer-authenticode.ps1 `
       -Fichier distribution\windows\HEXAL-3.1.0-Setup.exe `
       -Thumbprint "<EMPREINTE_SHA1_CERTIFICAT>"

   # Ou lors de la construction de l'installateur
   powershell -NoProfile -ExecutionPolicy Bypass -File packaging\windows\construire-installateur-autonome.ps1 `
       -CertPath "C:\chemin\vers\certificat.pfx" `
       -CertPassword "<mot_de_passe>"
   ```
4. En CI GitHub Actions, stocker le certificat encodé en Base64 dans les secrets du dépôt (`HEXAL_SIGN_PFX_B64` et `HEXAL_SIGN_PASSWORD`) : le workflow `.github/workflows/release.yml` signera automatiquement `hexal.exe`, `hexal_qt6.dll`, `hexal_3d.dll` et `HEXAL-3.1.0-Setup.exe` uniquement si ces secrets sont présents.

### Option C — Soumission volontaire à Microsoft Security Intelligence
Une fois votre release publiée sur GitHub Releases, vous pouvez soumettre l'installateur sur le portail officiel *Microsoft Security Intelligence — Submit a file for malware analysis* (catégorie *Software developer*) pour accélérer l'analyse légitime.

---

## 4. Vérifier si un binaire HEXAL est signé

```powershell
Get-AuthenticodeSignature .\HEXAL-3.1.0-Setup.exe | Format-List Status, StatusMessage, SignerCertificate, TimeStamperCertificate
```

- Si `Status : Valid`, le binaire est authentiquement signé et horodaté.
- Si `Status : NotSigned`, le binaire est une distribution communautaire non signée : vérifiez son empreinte `SHA-256` contre `SHA256SUMS.txt` publié dans GitHub Releases.
