# Guide graphique — Qt Widgets & Layouts (HEXAL 2.0.0)

Le module standard `interface` expose les composants natifs **Qt 6 Widgets** directement depuis HEXAL, sans écrire une seule ligne de C++ ni de JavaScript. Les fenêtres, polices, menus et boîtes de dialogue s'intègrent nativement à l'OS.

---

## 1. Cycle de vie d'une application graphique

```hexal
importer interface

variable fenetre = interface.creer_fenetre(
    titre = "Mon logiciel",
    largeur = 960,
    hauteur = 600,
    theme = "sombre"
)

variable titre = interface.texte("Bonjour Qt 6 depuis HEXAL !", taille = 16, gras = vrai)
variable bouton = interface.bouton("Action")

bouton.quand_clique(fonction()
    titre.definir_texte("Action déclenchée !")
fin)

fenetre.ajouter(titre)
fenetre.ajouter(bouton)

# Démarre la boucle d'événements native Qt 6
interface.lancer()
```

### Fonctions globales de cycle de vie
- `interface.version_qt()` → version Qt 6 chargée (ex. `"6.8.3"`).
- `interface.creer_fenetre(titre, largeur, hauteur, theme, icone, redimensionnable)` → `QMainWindow` prêt à l'emploi.
- `interface.creer_fenetre_secondaire(titre, largeur, hauteur, modal, theme)` → dialogue secondaire (`afficher()` ou `executer_modal()`).
- `interface.lancer()` → démarre la boucle d'événements Qt et renvoie le code de sortie entier.
- `interface.quitter(code = 0)` → ferme proprement l'application graphique.
- `interface.traiter_evenements()` → traite les événements en attente sans bloquer.
- `interface.minuteur(ms, fonction, unique = faux)` → crée un `QTimer` (`.demarrer()`, `.arreter()`, `.est_actif()`).
- `interface.differe(ms, fonction)` → exécute un callback une seule fois sur le thread UI après `ms` millisecondes.
- `interface.executer_sur_ui(fonction)` → planifie un callback de manière thread-safe depuis un thread secondaire vers le thread graphique Qt.

---

## 2. Système de mise en page (Layouts)

Évitez les coordonnées fixes : composez vos écrans avec des conteneurs adaptatifs redimensionnables automatiquement :

| Constructeur | Rôle | Méthodes principales |
| --- | --- | --- |
| `interface.colonne(espacement, marges)` | Empilement vertical (`QVBoxLayout`) | `ajouter(w, etirement)`, `ajouter_etirement(f)`, `definir_espacement(px)`, `definir_marges(g, h, d, b)` |
| `interface.ligne(espacement, marges)` | Alignement horizontal (`QHBoxLayout`) | `ajouter(w, etirement)`, `ajouter_etirement(f)`, `definir_espacement(px)`, `definir_marges(...)` |
| `interface.grille(espacement, marges)` | Grille 2D (`QGridLayout`) | `ajouter_grille(w, ligne, colonne, lignes=1, colonnes=1)` |
| `interface.conteneur(direction, espacement, marges)` | Panneau générique (`"vertical"` ou `"horizontal"`) | `ajouter(w)`, `definir_style(...)` |
| `interface.carte(titre)` | Carte stylisée avec bordure et arrondis (`QFrame#hx_carte`) | `ajouter(w)`, `definir_ombre(...)` |
| `interface.zone_defilement()` | Conteneur scrollable (`QScrollArea`) | `ajouter(contenu)` |
| `interface.pile_vues()` | Navigation entre pages empilées (`QStackedWidget`) | `ajouter(page)`, `definir_page(index)`, `page_courante()`, `nombre_pages()` |
| `interface.separateur_redimensionnable(orientation)` | Volet divisé redimensionnable (`QSplitter`) | `ajouter(panneau)` |

---

## 3. Catalogue complet des composants Qt Widgets

### Textes, boutons et formulaires
- `interface.texte(texte, taille, gras, couleur, alignement)` — `definir_texte`, `obtenir_texte`, `definir_police`, `definir_alignement`.
- `interface.bouton(texte, icone, style)` — `quand_clique(fn)`, `cliquer()`, `definir_texte`, `obtenir_texte`, `definir_actif`.
- `interface.champ_texte(placeholder, texte, mot_de_passe)` — `obtenir_texte`, `definir_texte`, `obtenir_valeur`, `definir_valeur`, `definir_placeholder`, `definir_mot_de_passe`, `definir_lecture_seule`, `quand_change(fn)`, `quand_valide(fn)`.
- `interface.zone_texte(placeholder, texte, lecture_seule)` — `obtenir_texte`, `definir_texte`, `ajouter_ligne`, `chercher(texte)`, `quand_change(fn)`, `vider`.
- `interface.case_a_cocher(texte, coche)` — `obtenir_valeur()`, `definir_valeur(bool)`, `quand_change(fn)`.
- `interface.bouton_radio(texte, coche)` — `obtenir_valeur()`, `definir_valeur(bool)`, `quand_change(fn)`.
- `interface.liste_deroulante(elements)` — `ajouter_element`, `definir_elements`, `selection()`, `indice_selection()`, `obtenir_valeur()`, `quand_change(fn)`.
- `interface.compteur(min, max, valeur)` — `obtenir_valeur()`, `definir_valeur(v)`, `quand_change(fn)`.
- `interface.slider(min, max, valeur, orientation)` — `obtenir_valeur()`, `definir_valeur(v)`, `definir_plage(min, max)`, `quand_change(fn)`.
- `interface.barre_progression(min, max, valeur)` — `obtenir_valeur()`, `definir_valeur(v)`.
- `interface.selecteur_date(date)` — `obtenir_valeur()` (ISO `AAAA-MM-JJ`), `definir_valeur(iso)`.
- `interface.separateur(orientation)` — ligne horizontale ou verticale.
- `interface.image(chemin, largeur, hauteur)` — `definir_image(chemin, largeur, hauteur)`.

### Vues structurées et navigation
- `interface.onglets()` — `ajouter_onglet(widget, titre)`, `definir_index(i)`, `index_courant()`, `fermer_onglet(i)`, `quand_change(fn)`.
- `interface.liste(elements)` — `ajouter_element(txt)`, `supprimer_element(i)`, `vider()`, `selection()`, `index_selection()`, `nombre()`, `quand_selectionne(fn)`, `quand_double_clique(fn)`.
- `interface.tableau(colonnes)` — `definir_colonnes(liste)`, `ajouter_ligne(valeurs)`, `definir_cellule(l, c, txt)`, `obtenir_cellule(l, c)`, `vider()`, `nombre_lignes()`, `ligne_selectionnee()`, `selectionner_ligne(l)`, `quand_selectionne(fn)`, `quand_double_clique(fn)`.
- `interface.arborescence(entete)` — `definir_entete(titre)`, `ajouter_noeud(texte, parent)`, `vider()`, `selection()`, `quand_selectionne(fn)`.

### Menus, barre d'outils et barre de statut (`QMainWindow`)
- `fenetre.barre_menus()` → `barre.ajouter_menu("Fichier")` → `menu.ajouter_action("Enregistrer", fn, "Ctrl+S")`, `menu.ajouter_separateur()`.
- `fenetre.ajouter_barre_outils("Outils")` → `barre.ajouter_action(texte, fn, raccourci)`, `barre.ajouter(widget)`, `barre.ajouter_separateur()`.
- `fenetre.definir_statut(message, duree_ms)`.

---

## 4. Boîtes de dialogue natives OS

- `interface.dialogue_info(titre, message)`
- `interface.dialogue_avertissement(titre, message)`
- `interface.dialogue_erreur(titre, message)`
- `interface.dialogue_confirmation(titre, message)` → `booleen`
- `interface.dialogue_texte(titre, message, defaut)` → `texte`
- `interface.dialogue_fichier_ouvrir(titre, dossier, filtre)` → `texte`
- `interface.dialogue_fichier_enregistrer(titre, dossier, filtre)` → `texte`
- `interface.dialogue_dossier(titre, dossier)` → `texte`

---

## 5. Raccourcis clavier, glisser-déposer et accessibilité

- **Raccourcis** : `fenetre.raccourci("Ctrl+S", fonction() sauvegarder() fin)`.
- **Glisser-déposer** : `zone.activer_glisser_deposer(fonction(chemins) ... fin)` (reçoit la liste des chemins de fichiers déposés).
- **Accessibilité** : `bouton.definir_accessibilite("Enregistrer", "Sauvegarde le document courant sur disque")`.
- **Gestion système de fenêtre (`importer fenetres`)** : `fenetres.minimiser(f)`, `maximiser(f)`, `restaurer(f)`, `plein_ecran(f)`, `centrer(f)`, `definir_opacite(f, 0.92)`, `definir_icone(f, chemin)`, `definir_sans_bordure(f, vrai)`, `focus(f)`, `taille_ecran()`, `liste_ecrans()`.

Voir aussi les tutoriels exécutables `17_premiere_fenetre_qt.hex`, `18_layouts_formulaire_qt.hex`, `22_canvas_graphiques.hex` et les 4 applications complètes dans `applications/`.
