# HEXAL 3.0.0 — The Intelligent Native Development Ecosystem

**HEXAL 3.0.0** est un langage de programmation généraliste moderne à syntaxe française, conçu aussi bien pour les développeurs humains que pour la collaboration native avec les agents d'intelligence artificielle.

- **Compilateur natif indépendant x86-64** : aucune génération intermédiaire de C++, aucune dépendance à Visual Studio, MSVC, GCC, Clang, LLVM, Python ou CMake pour l'utilisateur final.
- **Installateur Windows autonome** (`HEXAL-3.0.0-Setup.exe`) : embarque le compilateur, le runtime, Qt 6, le moteur 3D OpenGL, la documentation et l'extension VS Code ; configure `PATH`, `HEXAL_HOME`, l'association `.hex` et se désinstalle proprement.
- **Système de diagnostics multilingues exceptionnels (`fr` par défaut, `en`, `es`, `de`)** : explications pédagogiques, extraits soulignés, suggestions orthographiques intelligentes (Levenshtein UTF-8) et outil `hexal corriger` avec aperçu diff avant toute écriture.
- **Écosystème AI-Native & Serveur MCP officiel** : `hexal mcp` (10 outils + 3 ressources avec contrôle strict des permissions `--racine`, `--lecture-seule`, `--sans-execution`), exports JSON versionnés `3.0.0` (`analyser`, `ast`, `types`, `diagnostics`, `documentation`), contexte canonique `docs/ai/HEXAL_AI_CONTEXT.md`.
- **28 modules standard réels** : console, HTTP/HTTPS complet (`GET`/`POST`/`PUT`/`PATCH`/`DELETE`/`HEAD`/`OPTIONS`, params, cookies, formulaires, multipart, timeout, retries), WebSocket, TCP/UDP/DNS, serveur API REST (`serveur`), authentification JWT HS256 & OAuth 2.0 PKCE S256 (`auth`), XML 1.0 (`xml`), connecteurs IA & SSE (`ia`), Qt 6 Widgets + Qt Quick/QML (`interface`), SQLite 3 (`base_de_donnees`), et **moteur 3D OpenGL modulaire optionnel (`graphique3d`)**.
- **Sécurité intégrée** : analyseur statique `hexal securite analyser` (`SEC001..SEC007`), verrouillage SHA-256 des dépendances (`hexal.lock`), et distribution intelligente `hexal publier` avec vérification d'intégrité `manifeste_distribution.json`.
- **100 % rétrocompatible** avec HEXAL 0.5, 1.0 et 2.0.

---

## Démarrage rapide

```powershell
# Vérifier l'installation et les composants disponibles
hexal version
hexal diagnostic

# Exécuter directement un programme HEXAL
hexal exemples/bonjour.hex

# Créer, compiler et distribuer un projet
hexal nouveau MonApp --modele widgets
cd MonApp
hexal construire
hexal publier
```

### Premier programme HEXAL

```hexal
# bonjour.hex
variable nom: texte = "Développeur"

fonction saluer(qui: texte) -> texte
    retourner f"Bonjour {qui}, bienvenue dans HEXAL 3.0 !"
fin

afficher(saluer(nom))
```

### API REST + JWT en 15 lignes

```hexal
importer serveur
importer auth

variable app = serveur.creer()
app.get("/api/bonjour/:nom", fonction(req)
    retourner serveur.reponse_json({"message": "Bonjour " + req["params"]["nom"]})
fin)
app.lancer(port = 8080)
```

### Scène 3D modulaire (`graphique3d`)

```hexal
importer graphique3d

variable scene = graphique3d.creer_scene(titre = "Mon Cube 3D")
variable cube = scene.creer_cube(1.5, "#579BFF")
cube.animer_rotation(15.0, 45.0, 0.0)
scene.ajouter(cube)
scene.lancer()
```

---

## Documentation complète

- **Français** :
  - [Index de la documentation](docs/index.md)
  - [Guide d'installation et désinstallation](INSTALLATION.md)
  - [Guide de migration HEXAL 2.0 → 3.0](MIGRATION_2_VERS_3.md)
  - [30 tutoriels progressifs exécutables](docs/tutoriels/index.md)
  - [Catalogue complet des erreurs et suggestions](docs/erreurs/catalogue-erreurs.md)
  - [Guide Réseau, API REST, JWT/OAuth2 et XML](docs/reseau/guide-api-rest-auth.md)
  - [Guide Moteur 3D OpenGL (`graphique3d`)](docs/graphique/guide-3d.md)
  - [Guide Sécurité & Distribution](docs/securite/guide-securite.md)
  - [Référence technique complète](docs/reference/reference-technique.md)
- **Intelligence Artificielle & MCP** :
  - [Contexte canonique pour agents IA (`HEXAL_AI_CONTEXT.md`)](docs/ai/HEXAL_AI_CONTEXT.md)
  - [Guide du serveur MCP officiel (`hexal mcp`)](docs/ai/MCP_GUIDE.md)
  - [Intégrations Claude, Gemini, Copilot et ChatGPT](docs/ai/INTEGRATIONS_IA.md)
- **English Documentation** :
  - [English Overview](docs/en/README.md) · [Installation](docs/en/INSTALL.md) · [Language Guide](docs/en/LANGUAGE_GUIDE.md) · [AI & MCP](docs/en/AI_AND_MCP.md)
- **Projet** :
  - [Journal des modifications (`CHANGELOG.md`)](CHANGELOG.md) · [Contribuer (`CONTRIBUER.md`)](CONTRIBUER.md)
