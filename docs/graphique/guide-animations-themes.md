# Guide Design System, Thèmes & Animations (HEXAL 2.0.0)

HEXAL 2.0.0 intègre un système de design prêt à l'emploi ainsi qu'un moteur d'animations non bloquant basé sur `QPropertyAnimation` et `QAnimationGroup`.

---

## 1. Thèmes intégrés et Design System personnalisé

### Appliquer un thème prédéfini

Deux thèmes cohérents sont fournis nativement : **`"sombre"`** (par défaut moderne) et **`"clair"`**.

```hexal
importer interface

# À la création d'une fenêtre :
variable fenetre = interface.creer_fenetre(titre = "Démo", theme = "sombre")

# Ou dynamiquement à tout moment sur toute l'application ou une fenêtre :
interface.definir_theme("clair")
fenetre.definir_theme("sombre")
```

### Créer un thème personnalisé avec des jetons de design

Passez un dictionnaire de variables de design à `interface.definir_theme(...)` ou `fenetre.definir_theme(...)` :

```hexal
variable theme_emeraude = {
    "fond": "#0c1b1a",
    "surface": "#122927",
    "bordure": "#1e4742",
    "texte": "#e8faf7",
    "primaire": "#10b981",
    "primaire_survol": "#34d399",
    "rayon": 12,
    "police": "Segoe UI"
}
interface.definir_theme(theme_emeraude)
```

Jetons pris en charge :
- `fond` : couleur de fond principale des fenêtres.
- `surface` : couleur des cartes (`interface.carte`), champs de saisie et tableaux.
- `bordure` : couleur des bordures et séparateurs.
- `texte` : couleur principale de la typographie.
- `primaire` / `primaire_survol` : couleur d'accent des boutons, focus et sélections.
- `rayon` : rayon des coins arrondis (en pixels).
- `police` : famille de police principale.

### Effets visuels sur n'importe quel composant

- `widget.definir_opacite(0.85)` — transparence (`0.0` à `1.0`).
- `widget.definir_ombre(flou = 20, x = 0, y = 6, couleur = "#55000000")` — ombre portée (`QGraphicsDropShadowEffect`).
- `widget.definir_coins(rayon = 12)` — arrondi des bordures.
- `widget.definir_police(famille = "Consolas", taille = 12, gras = vrai)` — typographie.
- `widget.definir_style("background-color: #26314c; color: white; padding: 10px;")` — feuille de style QSS complète.

---

## 2. Moteur d'animations natif

Les animations s'exécutent dans la boucle d'événements Qt sans bloquer le thread principal.

### Animer une propriété

```hexal
variable anim = bouton.animer(
    propriete = "opacite",
    debut = 0.2,
    valeur = 1.0,
    duree = 350,
    courbe = "ease_out",
    quand_termine = fonction()
        afficher("Animation terminée !")
    fin
)
```

### Propriétés animables
- `"opacite"` : fondu entrant/sortant fluide (`QGraphicsOpacityEffect` ou opacité de fenêtre).
- `"geometrie"` : translation et redimensionnement combinés (`[x, y, largeur, hauteur]`).
- `"taille"` : redimensionnement animé (`[largeur, hauteur]`).
- `"position"` : déplacement 2D (`[x, y]`).
- `"x"` / `"y"` : translation horizontale ou verticale.
- `"couleur"` : interpolation fluide de couleur de fond (`"#4f7cff"` → `"#22c55e"`).

### Courbes d'accélération (`courbe`)
- `"lineaire"`
- `"ease_in"` (`InCubic`)
- `"ease_out"` (`OutCubic`)
- `"ease_in_out"` (`InOutCubic`)
- `"rebond"` (`OutBounce`)
- `"elastique"` (`OutElastic`)
- `"retour"` (`OutBack`)

### Contrôle d'une animation
Chaque appel à `animer(...)` renvoie un handle d'animation doté des méthodes :
- `anim.demarrer()`
- `anim.pauser()`
- `anim.reprendre()`
- `anim.arreter()`
- `anim.est_en_cours()` → `booleen`
- `anim.definir_boucles(n)` (`-1` pour infini)
- `anim.quand_termine(fn)`

### Séquences et groupes parallèles

Passez `auto_demarrer = faux` pour préparer des animations puis combinez-les :

```hexal
variable a1 = carte.animer(propriete = "opacite", debut = 0.2, valeur = 1.0, duree = 220, auto_demarrer = faux)
variable a2 = bouton.animer(propriete = "couleur", debut = "#4f7cff", valeur = "#22c55e", duree = 260, auto_demarrer = faux)

# En séquence (l'une après l'autre) :
variable seq = interface.animer_sequence([a1, a2])

# Ou simultanément :
variable par = interface.animer_parallele([a1, a2])
```

Voir les tutoriels exécutables `19_themes_design_system.hex` et `20_animations_transitions.hex`.
