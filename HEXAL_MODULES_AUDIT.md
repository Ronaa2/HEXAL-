# Audit officiel des modules standard HEXAL 3.0.3

> Généré automatiquement depuis l'exécution réelle de `hexal modules verifier` sur **Windows x86_64**.

## Synthèse de fiabilité

- **Modules officiels inventoriés** : 31 (calculés directement depuis `ModuleResolver::modulesStandards()`)
- **Stables** : 31 / 31
- **Partiellement validés** : 0
- **Indisponibles** : 0
- **Défectueux** : 0
- **Fuites mémoire ARC détectées** : 0

## Matrice de fiabilité par module

| Module | Fonctions | Import | Fonctions & Méthodes | Erreurs | Mémoire ARC | Durée | Dépendance | Plateformes | État |
|---|---:|---|---|---|---|---:|---|---|---|
| `math` | 36 | OK | OK | OK | OK (0 résiduel / 76 allocs) | 67 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `texte` | 18 | OK | OK | OK | OK (0 résiduel / 145 allocs) | 55 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `fichiers` | 25 | OK | OK | OK | OK (0 résiduel / 156 allocs) | 89 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `systeme` | 21 | OK | OK | OK | OK (0 résiduel / 107 allocs) | 74 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `reseau` | 24 | OK | OK | OK | OK (0 résiduel / 253 allocs) | 106 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `json` | 4 | OK | OK | OK | OK (0 résiduel / 145 allocs) | 59 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `regex` | 6 | OK | OK | OK | OK (0 résiduel / 68 allocs) | 52 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `crypto` | 10 | OK | OK | OK | OK (0 résiduel / 54 allocs) | 58 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `journal` | 6 | OK | OK | OK | OK (0 résiduel / 94 allocs) | 78 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `compression` | 5 | OK | OK | OK | OK (0 résiduel / 106 allocs) | 66 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `tests` | 4 | OK | OK | OK | OK (0 résiduel / 22 allocs) | 53 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `concurrence` | 22 | OK | OK | OK | OK (0 résiduel / 108 allocs) | 65 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `interface` | 58 | OK | OK | OK | OK (0 résiduel / 195 allocs) | 143 ms | hexal_qt6 + Qt 6 | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `fenetres` | 13 | OK | OK | OK | OK (0 résiduel / 106 allocs) | 104 ms | hexal_qt6 + Qt 6 | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `notifications` | 2 | OK | OK | OK | OK (0 résiduel / 18 allocs) | 101 ms | hexal_qt6 + Qt 6 | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `presse_papiers` | 5 | OK | OK | OK | OK (0 résiduel / 20 allocs) | 98 ms | hexal_qt6 + Qt 6 | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `audio` | 3 | OK | OK | OK | OK (0 résiduel / 14 allocs) | 427 ms | hexal_qt6 + Qt 6 | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `images` | 10 | OK | OK | OK | OK (0 résiduel / 107 allocs) | 111 ms | hexal_qt6 + Qt 6 | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `graphique` | 4 | OK | OK | OK | OK (0 résiduel / 127 allocs) | 125 ms | hexal_qt6 + Qt 6 | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `base_de_donnees` | 2 | OK | OK | OK | OK (0 résiduel / 71 allocs) | 105 ms | hexal_qt6 + Qt 6 | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `temps` | 11 | OK | OK | OK | OK (0 résiduel / 52 allocs) | 74 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `processus` | 5 | OK | OK | OK | OK (0 résiduel / 181 allocs) | 291 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `ffi` | 3 | OK | OK | OK | OK (0 résiduel / 47 allocs) | 58 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `serveur` | 4 | OK | OK | OK | OK (0 résiduel / 322 allocs) | 80 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `auth` | 7 | OK | OK | OK | OK (0 résiduel / 146 allocs) | 55 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `xml` | 4 | OK | OK | OK | OK (0 résiduel / 92 allocs) | 56 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `ia` | 11 | OK | OK | OK | OK (0 résiduel / 302 allocs) | 110 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `graphique3d` | 4 | OK | OK | OK | OK (0 résiduel / 278 allocs) | 202 ms | hexal_3d + Qt 6 OpenGL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `evenements` | 2 | OK | OK | OK | OK (0 résiduel / 101 allocs) | 58 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `configuration` | 4 | OK | OK | OK | OK (0 résiduel / 228 allocs) | 58 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |
| `serialisation` | 7 | OK | OK | OK | OK (0 résiduel / 129 allocs) | 59 ms | Runtime natif HEXAL | Windows x64, Linux x64, macOS ARM64 | **Stable** |

## Fiches détaillées par module

### `math` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 36
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 76 allocations, 76 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `texte` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 18
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 145 allocations, 145 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `fichiers` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 25
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 156 allocations, 156 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `systeme` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 21
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 107 allocations, 107 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `reseau` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 24
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 253 allocations, 253 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `json` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 4
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 145 allocations, 145 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `regex` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 6
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 68 allocations, 68 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `crypto` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 10
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 54 allocations, 54 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `journal` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 6
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 94 allocations, 94 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `compression` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 5
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 106 allocations, 106 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `tests` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 4
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 22 allocations, 22 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `concurrence` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 22
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 108 allocations, 108 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `interface` — Stable

- **Version** : 3.0.3
- **Dépendance native** : hexal_qt6 + Qt 6
- **Fonctions publiques enregistrées** : 58
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 195 allocations, 195 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `fenetres` — Stable

- **Version** : 3.0.3
- **Dépendance native** : hexal_qt6 + Qt 6
- **Fonctions publiques enregistrées** : 13
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 106 allocations, 106 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `notifications` — Stable

- **Version** : 3.0.3
- **Dépendance native** : hexal_qt6 + Qt 6
- **Fonctions publiques enregistrées** : 2
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 18 allocations, 18 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `presse_papiers` — Stable

- **Version** : 3.0.3
- **Dépendance native** : hexal_qt6 + Qt 6
- **Fonctions publiques enregistrées** : 5
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 20 allocations, 20 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `audio` — Stable

- **Version** : 3.0.3
- **Dépendance native** : hexal_qt6 + Qt 6
- **Fonctions publiques enregistrées** : 3
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 14 allocations, 14 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `images` — Stable

- **Version** : 3.0.3
- **Dépendance native** : hexal_qt6 + Qt 6
- **Fonctions publiques enregistrées** : 10
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 107 allocations, 107 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `graphique` — Stable

- **Version** : 3.0.3
- **Dépendance native** : hexal_qt6 + Qt 6
- **Fonctions publiques enregistrées** : 4
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 127 allocations, 127 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `base_de_donnees` — Stable

- **Version** : 3.0.3
- **Dépendance native** : hexal_qt6 + Qt 6
- **Fonctions publiques enregistrées** : 2
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 71 allocations, 71 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `temps` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 11
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 52 allocations, 52 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `processus` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 5
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 181 allocations, 181 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `ffi` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 3
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 47 allocations, 47 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `serveur` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 4
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 322 allocations, 322 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `auth` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 7
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 146 allocations, 146 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `xml` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 4
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 92 allocations, 92 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `ia` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 11
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 302 allocations, 302 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `graphique3d` — Stable

- **Version** : 3.0.3
- **Dépendance native** : hexal_3d + Qt 6 OpenGL
- **Fonctions publiques enregistrées** : 4
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 278 allocations, 278 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `evenements` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 2
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 101 allocations, 101 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `configuration` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 4
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 228 allocations, 228 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

### `serialisation` — Stable

- **Version** : 3.0.3
- **Dépendance native** : Runtime natif HEXAL
- **Fonctions publiques enregistrées** : 7
- **Compatibilité VM & compilation native** : VM IR validée ; compilation native x86-64 autonome disponible
- **Mémoire ARC** : 129 allocations, 129 libérations, 0 objet(s) résiduel(s)
- **Résultat d'audit** : Certifié (0 objet résiduel ARC)

