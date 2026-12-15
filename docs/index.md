# Documentation officielle — HEXAL 3.0.2

Bienvenue dans la documentation complète de **HEXAL 3.0.2 — Fiabilisation intégrale & Écosystème Natif Français**, langage de programmation généraliste en français doté d'un compilateur natif x86-64 indépendant, de **31 modules standard certifiés**, d'un système graphique **Qt 6**, d'un moteur **3D OpenGL modulaire avec Viewport intégré**, de **50 diagnostics** multilingues intelligents et d'un serveur **MCP** natif pour les agents IA.

## Parcours recommandés

1. **Installer, migrer et démarrer** :
   - [Guide d'installation et désinstallation](../INSTALLATION.md) (installateur Windows autonome sans admin, Linux `.deb`/`.rpm`, macOS `.dmg`, VS Code `3.0.2`)
   - [Guide de migration HEXAL 2.0 → 3.0](../MIGRATION_2_VERS_3.md)
   - [Guide utilisateur complet](utilisateur/guide-utilisateur.md)
   - [35 tutoriels progressifs exécutables](tutoriels/index.md) — console, réseau, REST/JWT, XML, IA, Qt Widgets, Qt Quick/QML, SQLite, 3D, macros, configuration, plugins
2. **Diagnostics & Qualité** :
   - [Catalogue des erreurs, suggestions et `hexal corriger`](erreurs/catalogue-erreurs.md)
   - [Guide Sécurité, `hexal securite analyser` & Distribution SHA-256](securite/guide-securite.md)
3. **Réseau, API REST, Authentification & IA** :
   - [Guide Réseau 3.0, Serveur REST, JWT/OAuth2 & XML](reseau/guide-api-rest-auth.md)
   - [Contexte IA canonique (`HEXAL_AI_CONTEXT.md`)](ai/HEXAL_AI_CONTEXT.md)
   - [Guide du serveur MCP officiel (`hexal mcp`)](ai/MCP_GUIDE.md)
   - [Intégrer HEXAL avec Claude, Gemini, Copilot et ChatGPT](ai/INTEGRATIONS_IA.md)
4. **Applications graphiques 2D & 3D** :
   - [Guide Qt Widgets & Layouts](graphique/guide-qt-widgets.md)
   - [Guide Qt Quick / QML](graphique/guide-qt-quick.md)
   - [Guide Design System, Thèmes & Animations](graphique/guide-animations-themes.md)
   - [Guide Moteur 3D OpenGL (`graphique3d`)](graphique/guide-3d.md)
5. **Système, outils & architecture interne** :
   - [Guide Système, Asynchrone, SQLite, FFI & Multiplateforme](systeme/guide-systeme-multiplateforme.md)
   - [Guide Débogueur DAP, VS Code, Packaging & Installateur](outils/guide-debogueur-packaging.md)
   - [Matrice de certification automatique des 31 modules (`HEXAL_MODULES_AUDIT.md`)](../HEXAL_MODULES_AUDIT.md)
   - [Référence technique complète (31 modules)](reference/reference-technique.md)
   - [Architecture du compilateur, HEXAL IR, backend x86-64 & runtimes](developpeur/architecture-compilateur.md)
6. **English Documentation** :
   - [English Overview](en/README.md) · [Installation](en/INSTALL.md) · [Language Guide](en/LANGUAGE_GUIDE.md) · [AI & MCP](en/AI_AND_MCP.md)

## Applications de démonstration incluses (`applications/`)

| Application | Dossier | Technologie & démonstration |
| --- | --- | --- |
| **HEXAL Calculator** | `applications/hexal_calculator` | Qt Widgets, grille, historique, thèmes clair/sombre, raccourcis clavier, animations |
| **HEXAL Notes** | `applications/hexal_notes` | Éditeur multi-onglets, menus, barre d'outils, recherche, fichiers, notifications, thèmes |
| **HEXAL Dashboard** | `applications/hexal_dashboard` | Hybride **Qt Widgets + Qt Quick/QML**, cartes KPI, graphiques, export PNG |
| **HEXAL Explorer 3D** | `applications/hexal_file_explorer` | Explorateur de fichiers natif, recherche récursive, copie de dossiers, corbeille réversible, Viewport 3D intégré Qt 6 |
| **HEXAL 3D Studio** | `applications/hexal_3d_studio` | Moteur 3D OpenGL (`graphique3d`), primitives, chargeur `.obj`, particules, caméra orbitale, capture PNG |
