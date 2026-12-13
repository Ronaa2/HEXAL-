# Catalogue des Erreurs, Avertissements et Corrections — HEXAL 3.0.0

HEXAL 3.0.0 fournit des diagnostics structurés en **4 langues** (`fr` par défaut, `en`, `es`, `de`) avec des **codes invariables**, un extrait de code souligné, une explication pédagogique, une suggestion orthographique intelligente et un lien de documentation.

## Changer la langue ou exporter en JSON

```powershell
hexal verifier mon_fichier.hex --langue fr
hexal verifier mon_fichier.hex --langue en
hexal diagnostics mon_fichier.hex --format json --langue fr
hexal corriger mon_fichier.hex            # Affiche le diff sans modifier le fichier
hexal corriger mon_fichier.hex --appliquer
```

---

## Codes d'erreur de compilation

| Code | Catégorie | Titre (FR) | Cause fréquente & action |
|---|---|---|---|
| `E1001` | Lexique | Chaîne non terminée | Guillemet fermant manquant ; ajoutez `"` ou utilisez `"""..."""`. |
| `E1002` | Lexique | Nombre invalide | Littéral numérique mal formé (`42`, `3.14`, `0xFF`, `0b1010`). |
| `E1003` | Lexique | Caractère inconnu | Symbole hors syntaxe HEXAL. |
| `E2001` | Syntaxique | Erreur de syntaxe | Mot-clé (`alors`, `faire`, `fin`) ou délimiteur manquant. |
| `E3001` | Typage | Type inconnu | Type annoté introuvable ; suggestion automatique par Levenshtein UTF-8. |
| `E3003` | Typage | Type d'initialisation incompatible | Valeur incompatible avec l'annotation statique. |
| `E3004` | Portée | Variable non déclarée | Affectation à une variable absente ; suggestion orthographique + `DiagFix`. |
| `E3005` | Immutabilité | Constante non modifiable | Tentative de réaffectation d'une `constante`. |
| `E3006` | Typage | Affectation de type incompatible | Nouvelle valeur incompatible avec le type statique de la variable. |
| `E3007` | Encapsulation | Accès privé interdit | Accès externe à un champ ou une méthode `prive`. |
| `E3013` | Contrôle de flux | Instruction hors boucle | `arreter` ou `continuer` utilisé hors de `pour`/`tantque`/`repeter`. |
| `E3019` | POO / Interfaces | Interface non implémentée | Méthode exigée par une `interface` manquante dans la classe. |
| `E3020` | Modules | Symbole absent du module | Symbole inexistant dans `depuis X importer Y` (+ suggestion). |
| `E3021` | Portée | Variable introuvable | Identifiant non déclaré (+ suggestion insensible aux accents, ex. `resultat` → `résultat`). |
| `E3029` | Modules | Membre de module introuvable | Fonction ou constante absente du module standard (+ suggestion). |
| `E3031` | Portée | Fonction ou classe introuvable | Appel à un symbole non déclaré (+ suggestion). |
| `E3032` | Appels | Nombre d'arguments incorrect | Trop peu ou trop d'arguments lors d'un appel. |
| `E3034` | Typage | Argument de type incompatible | Type d'argument incompatible avec le paramètre attendu. |
| `E3101` | Modules | Importation circulaire | Cycle d'importations entre modules locaux. |
| `E3103` | Modules | Module introuvable | Module standard, local ou paquet inexistant. |

## Avertissements qualité (`W31xx`)

| Code | Gravité | Description |
|---|---|---|
| `W3101` | Avertissement | Variable locale déclarée mais jamais utilisée (préfixez par `_` si intentionnel). |
| `W3102` | Avertissement | Bloc `attraper` vide avalant silencieusement les exceptions. |
| `W3103` | Avertissement | Appel d'une fonction `asynchrone` sans `attendre` ni conservation de la tâche. |

## Diagnostics de sécurité (`SEC001..SEC007`)

Détectés par `hexal securite analyser` — voir le [Guide Sécurité](../securite/guide-securite.md).
