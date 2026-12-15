# Guide du Serveur MCP Officiel HEXAL 3.0.3 (`hexal mcp`)

HEXAL 3.0.3 inclut un serveur **Model Context Protocol (MCP `2024-11-05`)** natif sur `stdin`/`stdout` (JSON-RPC 2.0, 1 message JSON par ligne), directement intégré dans l'exécutable `hexal`.

---

## 1. Lancement et Sécurité

```powershell
# Mode standard confiné au projet courant
hexal mcp --racine "C:\MesProjets\MonApp"

# Mode audit sécurisé (aucune écriture, aucune exécution de code)
hexal mcp --racine "C:\MesProjets\MonApp" --lecture-seule --sans-execution

# Timeout strict d'exécution (en secondes)
hexal mcp --racine "C:\MesProjets\MonApp" --timeout 10
```

### Garanties de Sécurité Appliquées par le Serveur MCP

1. **Confinement strict des chemins (`--racine`)** : tout chemin contenant `..` ou résolvant hors de `--racine` est rejeté avec erreur JSON-RPC `-32001`.
2. **Contrôle des permissions d'écriture (`--lecture-seule`)** : bloque `hexal_compile` et `hexal_create_project`.
3. **Contrôle d'exécution (`--sans-execution`)** : bloque `hexal_run` et `hexal_test`.
4. **Timeout de processus (`--timeout`)** : interrompt les sous-processus bloquants.
5. **Aucun accès shell arbitraire** : les arguments sont transmis directement à l'exécutable `hexal` sans passer par un interpréteur shell dangereux.

---

## 2. Catalogue des 10 Outils MCP

| Outil | Description | Paramètres clés | Permission requise |
|---|---|---|---|
| `hexal_project_inspect` | Inspecte la structure d'un projet HEXAL (`hexal.toml`, sources, modules) | `dossier` (optionnel) | Lecture |
| `hexal_compile` | Compile un fichier `.hex` en binaire natif x86-64 | `fichier`, `sortie`, `mode` (`release`/`debug`) | Écriture |
| `hexal_run` | Exécute un programme `.hex` | `fichier`, `arguments` | Exécution |
| `hexal_test` | Exécute la suite de tests HEXAL | `cible` (optionnel) | Exécution |
| `hexal_analyze` | Retourne AST, types, diagnostics et rapport sécurité JSON | `fichier`, `langue` | Lecture |
| `hexal_get_diagnostics` | Retourne uniquement les diagnostics localisés + suggestions | `fichier`, `langue` (`fr`/`en`/`es`/`de`) | Lecture |
| `hexal_get_documentation` | Retourne la documentation JSON de la bibliothèque standard | `module` (optionnel) | Lecture |
| `hexal_list_modules` | Liste les 31 modules standard disponibles | *(aucun)* | Lecture |
| `hexal_inspect_function` | Inspecte la signature exacte d'une fonction standard ou locale | `nom`, `module` ou `fichier` | Lecture |
| `hexal_create_project` | Crée un nouveau projet HEXAL depuis un modèle officiel | `nom`, `modele`, `dossier` | Écriture |

---

## 3. Ressources MCP

Les clients compatibles peuvent lire :
- `hexal://modules` (`application/json`) — Liste et documentation des 31 modules standard.
- `hexal://errors` (`application/json`) — Catalogue complet des codes d'erreur multilingues.
- `hexal://context` (`text/markdown`) — Résumé opérationnel pour agents IA.

---

## 4. Appeler `hexal mcp` depuis un Programme HEXAL

Le module standard `ia` inclut un client MCP natif (`ia.mcp_appeler`) :

```hexal
importer ia

variable rep = ia.mcp_appeler("hexal mcp --lecture-seule", "hexal_list_modules", {})
afficher(rep["result"])
```
