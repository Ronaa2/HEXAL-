# Installer l'extension HEXAL 1.0.0 dans Visual Studio Code

## Sous Windows

1. Fermez Visual Studio Code (recommandé).
2. Double-cliquez sur `vscode-hexal\installer-extension.bat` (ou lancez-le depuis PowerShell).
3. Relancez Visual Studio Code et ouvrez un fichier `.hex`.
4. Dans la palette (`Ctrl+Shift+P`), exécutez `HEXAL : choisir hexal.exe` et sélectionnez `hexal.exe` (si `hexal.exe` n'est pas déjà dans le `PATH`).

> Aucun Visual Studio ni compilateur C++ n'est nécessaire pour compiler depuis VS Code : HEXAL 1.0.0 génère directement des exécutables natifs Windows x86-64.

## Sous Linux / macOS

```bash
bash vscode-hexal/installer-extension.sh
```

## Vérification

Dans un terminal :

```powershell
code --list-extensions | Select-String hexal
```

Vous devez voir `hexal-project.hexal-language`.
