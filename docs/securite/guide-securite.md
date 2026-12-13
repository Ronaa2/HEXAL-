# Guide Sécurité, Analyse Statique et Intégrité — HEXAL 3.0.0

La sécurité est intégrée nativement dans l'ensemble de la chaîne HEXAL 3.0.0 : analyse statique, gestion mémoire ARC avec vérification d'indices, vérification SHA-256 des dépendances et des distributions, et contrôle des permissions pour les agents IA (MCP).

---

## 1. Analyseur Statique de Sécurité (`hexal securite analyser`)

```powershell
# Analyser un fichier ou un projet entier
hexal securite analyser .
hexal securite analyser src/principal.hex --format json
```

Le code de sortie vaut `1` si au moins un risque de niveau **Critique** ou **Haut** est détecté (prêt pour les pipelines CI/CD).

| Code | Niveau | Détection | Remédiation recommandée |
|---|---|---|---|
| `SEC001` | Critique | Secret ou clé API codé en dur (`sk-...`, `ghp_...`, `cle_api`, `mot_de_passe`, `jwt_secret`) | Lire via `auth.secret_env("NOM_VAR")`. |
| `SEC002` | Haut | Commande système construite dynamiquement (`systeme.executer` / `processus.executer` avec concaténation/f-string) | Passer une liste d'arguments séparés ou valider strictement l'entrée. |
| `SEC003` | Haut | Requête SQL construite par concaténation/interpolation | Utiliser des requêtes paramétrées `?` avec `base_de_donnees.executer(sql, [params])`. |
| `SEC004` | Moyen | Appel HTTP non chiffré (`http://`) vers un hôte externe non local | Utiliser `https://` avec vérification TLS. |
| `SEC005` | Information | Appel de bibliothèque native `ffi.charger` | Auditer l'origine, le hash SHA-256 et les types de l'appel FFI. |
| `SEC006` | Moyen | Motif de traversée de chemin (`../` ou `..\`) dans une opération fichier | Normaliser et vérifier que le chemin reste dans le dossier autorisé. |
| `SEC007` | Bas | Bloc `attraper` vide masquant une exception potentielle | Journaliser ou traiter explicitement l'erreur. |

---

## 2. Intégrité des Dépendances (`hexal.lock` & SHA-256)

- Lors de `hexal installer <paquet>`, HEXAL calcule automatiquement l'empreinte **SHA-256** de l'arborescence complète du paquet et l'enregistre dans `hexal.lock`.
- Vérifiez à tout moment que vos dépendances n'ont pas été altérées :
  ```powershell
  hexal dependances
  hexal dependances --format json
  hexal supprimer <nom_paquet>
  ```

---

## 3. Intégrité et Signature des Distributions (`hexal publier`)

Chaque exécution de `hexal publier` :
1. Détecte automatiquement les dépendances réellement importées (Console = 0 DLL, Qt 2D = `hexal_qt6.dll` uniquement, 3D = ajoute `hexal_3d.dll` uniquement si `graphique3d` est importé).
2. Génère `manifeste_distribution.json` contenant la taille et le **SHA-256** de chaque fichier distribué.
3. N'annonce `"signe": true` **que** si une signature Authenticode réelle a réussi via `--certificat <mon_cert.pfx>`.
4. Vérification indépendante chez le destinataire :
   ```powershell
   hexal verifier-integrite dist/MonApp
   ```
