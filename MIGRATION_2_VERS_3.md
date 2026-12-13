# Guide de Migration — HEXAL 2.0.0 vers HEXAL 3.0.0

**HEXAL 3.0.0 est 100 % rétrocompatible avec les programmes HEXAL 0.5, 1.0 et 2.0.**  
Aucune modification obligatoire n'est requise sur vos projets existants : tous les programmes de non-régression 1.0 et 2.0 continuent de compiler et de s'exécuter sans changement.

---

## Nouveautés immédiatement exploitables

### 1. Diagnostics multilingues & corrections automatiques
- Tous les diagnostics affichent désormais un code unique, une catégorie, une explication pédagogique, une action et un lien de documentation.
- Activez l'anglais, l'espagnol ou l'allemand via `--langue en|es|de` ou `HEXAL_LANG=en`.
- Prévisualisez et appliquez les corrections sûres :
  ```powershell
  hexal corriger src/principal.hex
  hexal corriger src/principal.hex --appliquer
  ```

### 2. Nouveau client réseau 3.0, serveur REST, JWT/OAuth2, XML & IA
- Les réponses HTTP `reseau.get(...)` exposent désormais directement `reponse.succes`, `reponse.statut`, `reponse.erreur`, `reponse.json()`, `reponse.texte()`, tout en conservant la compatibilité complète avec `reponse["statut"]` et `reponse["corps"]`.
- Nouveaux verbes et options nommées : `patch`, `head`, `options`, `params`, `cookies`, `json`, `formulaire`, `multipart`, `timeout_ms`, `retries`, `lever_erreur`.
- 4 nouveaux modules réseau/IA : `serveur` (API REST + middlewares + `:param`), `auth` (JWT HS256, OAuth 2.0 PKCE S256), `xml` (XML 1.0), `ia` (conversations, outils, requêtes OpenAI/Gemini/Anthropic/Ollama, SSE, client MCP).

### 3. Moteur 3D modulaire optionnel (`graphique3d`)
- `importer graphique3d` charge dynamiquement `hexal_3d.dll` (`libhexal_3d.so` / `.dylib`) uniquement lorsqu'il est importé.
- Vos applications console et 2D ne subissent aucun surcoût ni aucune dépendance 3D supplémentaire.

### 4. Outils AI-Native, Sécurité & Distribution intelligente
- Export machine-readable : `hexal analyser`, `hexal ast`, `hexal types`, `hexal diagnostics`, `hexal documentation` (`--format json`).
- Serveur MCP officiel : `hexal mcp --racine <projet>`.
- Audit statique de sécurité : `hexal securite analyser`.
- Diagnostic complet : `hexal diagnostic`.
- Cache incrémental de compilation : activé par défaut dans `.hexal_cache/` (`--sans-cache` pour forcer une recompilation complète).
- `hexal publier` génère automatiquement `manifeste_distribution.json` avec les empreintes SHA-256 de tous les fichiers distribués, vérifiables via `hexal verifier-integrite dist/<app>`.

### 5. Mise à jour depuis une installation Windows 2.0.0
Lancez simplement `HEXAL-3.0.0-Setup.exe` : il détecte automatiquement l'installation existante dans `%LOCALAPPDATA%\HEXAL`, met à jour le compilateur, Qt 6 et le moteur 3D, conserve vos entrées `PATH` sans doublons et met à jour l'extension VS Code vers `3.0.0`.
