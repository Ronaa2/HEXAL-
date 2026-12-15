# HEXAL Explorer 3D (HEXAL 3.0.2)

Gestionnaire de fichiers natif développé intégralement en **HEXAL 3.0.2** avec **Qt 6** et le **Viewport 3D OpenGL intégré** (`interface.viewport_3d`).

## Fonctionnalités vérifiées

- Navigation sur le système de fichiers réel, fil d'adresse, raccourcis (Accueil, Bureau, Documents, Téléchargements, Corbeille).
- **Copie récursive complète de dossiers** (`copier_dossier_recursif`) avec protection contre la copie d'un dossier dans lui-même.
- **Recherche récursive** par nom de fichier **et** par contenu texte (`rechercher_recursif`).
- **Corbeille HEXAL réversible avec Restauration** (`deplacer_vers_corbeille` / `restaurer_depuis_corbeille`) : aucune suppression définitive silencieuse.
- **Viewport 3D intégré directement dans la fenêtre Qt 6** (onglet central redimensionnable `◈ Viewport 3D Intégré`, contrôles orbite/zoom/WASD, aperçu direct des modèles `.obj`, `.gltf`, `.glb`).
- **Export CSV** et suite `--auto-test` exécutée exclusivement dans un dossier temporaire isolé (ne touche jamais aux données utilisateur).

## Lancement

```powershell
hexal applications/hexal_file_explorer/src/principal.hex
```

## Test automatisé isolé

```powershell
hexal applications/hexal_file_explorer/src/principal.hex --auto-test
```
