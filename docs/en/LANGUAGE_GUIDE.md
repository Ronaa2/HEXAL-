# HEXAL 3.0.0 — Language & Standard Library Quick Guide

HEXAL uses French keywords with Python-inspired ergonomics and gradual static typing:

```hexal
variable nom: texte = "World"
constante VERSION: texte = "3.0.0"

fonction saluer(qui: texte) -> texte
    retourner f"Hello {qui} from HEXAL {VERSION}!"
fin

si longueur(nom) > 0 alors
    afficher(saluer(nom))
sinon
    afficher("Empty")
fin
```

## Core CLI Commands

| Command | Description |
|---|---|
| `hexal main.hex` | Run directly in the ARC VM |
| `hexal compiler main.hex` | Compile to native x86-64 executable (incremental SHA-256 cache) |
| `hexal verifier main.hex --langue en` | Type-check and display English diagnostics |
| `hexal corriger main.hex` | Preview safe auto-fixes (`--appliquer` to write) |
| `hexal diagnostic` | Inspect installation, PATH, Qt 6, 3D OpenGL, VS Code, LSP/DAP/MCP |
| `hexal nouveau MyApp --modele widgets` | Scaffold a runnable project (`console`, `widgets`, `quick`, `api`, `serveur`, `bibliotheque`, `multiplateforme`) |
| `hexal construire` / `hexal publier` | Build project / package minimal distributable with SHA-256 manifest |
| `hexal securite analyser .` | Run static security audit (`SEC001..SEC007`) |
| `hexal tester` | Run automated test suite |

## The 28 Standard Modules

- **Core**: `math`, `texte`, `json`, `xml`, `regex`, `temps`
- **System & Data**: `fichiers`, `systeme`, `processus`, `concurrence`, `journal`, `compression`, `crypto`, `tests`, `ffi`, `base_de_donnees`
- **Networking & Auth**: `reseau`, `serveur`, `auth`
- **AI**: `ia`
- **GUI & Media (Qt 6)**: `interface`, `fenetres`, `notifications`, `presse_papiers`, `audio`, `images`, `graphique`
- **3D (Modular OpenGL)**: `graphique3d`

Query exact function signatures anytime via:
```powershell
hexal documentation --module reseau --format json
```
