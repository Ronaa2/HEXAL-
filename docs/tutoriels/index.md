# 30 Tutoriels Progressifs Exécutables — HEXAL 3.0.0

Tous les tutoriels ci-dessous se trouvent dans `exemples/tutoriels/`. **Chacun des 30 tutoriels est un programme HEXAL complet, réellement vérifié et exécuté avec HEXAL 3.0.0.**

## Partie 1 — Fondamentaux, algorithmes, réseau et sécurité (Tutoriels 01 à 16)

| # | Fichier | Thème & concepts couverts | Commande rapide |
| --- | --- | --- | --- |
| 01 | `01_bonjour_variables.hex` | Premiers pas, `constante`, types statiques, f-strings, `si`/`sinon si`/`sinon` | `hexal exemples/tutoriels/01_bonjour_variables.hex` |
| 02 | `02_calculatrice.hex` | Calculatrice console, `selon`/`cas`, puissances, `lever`/`attraper ErreurDivisionZero` | `hexal exemples/tutoriels/02_calculatrice.hex` |
| 03 | `03_convertisseur.hex` | Convertisseur d'unités (°C/°F/K, km/miles/pieds), dictionnaires typés, `math.arrondi` | `hexal exemples/tutoriels/03_convertisseur.hex` |
| 04 | `04_jeu_devinettes.hex` | Jeu de devinettes (1..100), `math.graine`/`aleatoire_entier`, `tantque`, `arreter` | `hexal exemples/tutoriels/04_jeu_devinettes.hex` |
| 05 | `05_gestionnaire_taches.hex` | Gestionnaire de tâches : `classe`, `enumeration`, sérialisation `json` et `fichiers` | `hexal exemples/tutoriels/05_gestionnaire_taches.hex` |
| 06 | `06_gestionnaire_fichiers.hex` | Création/lecture/analyse de dossiers, tailles, extensions avec `fichiers` | `hexal exemples/tutoriels/06_gestionnaire_fichiers.hex` |
| 07 | `07_client_api_json.hex` | Client API REST JSON (`reseau.get` + `json.analyser`) | `hexal exemples/tutoriels/07_client_api_json.hex` |
| 08 | `08_serveur_http.hex` | Serveur HTTP multi-routes (`/`, `/statut`, 404) avec `reseau` et `concurrence` | `hexal exemples/tutoriels/08_serveur_http.hex` |
| 09 | `09_gestionnaire_contacts.hex` | Carnet de contacts : `structure`, validation d'e-mail via `regex`, filtrage | `hexal exemples/tutoriels/09_gestionnaire_contacts.hex` |
| 10 | `10_jeu_console_rpg.hex` | Jeu RPG tour par tour : `interface`, `classe`, `herite`, `super`, polymorphisme | `hexal exemples/tutoriels/10_jeu_console_rpg.hex` |
| 11 | `11_projet_modules.hex` | Projet modulaire multi-fichiers (`importer geometrie comme geo`, `depuis ... importer`) | `hexal exemples/tutoriels/11_projet_modules.hex` |
| 12 | `12_statistiques_collections.hex` | Statistiques, `filtrer`, `trier`, ensembles, dictionnaire de fréquences | `hexal exemples/tutoriels/12_statistiques_collections.hex` |
| 13 | `13_securite_crypto.hex` | Cryptographie `crypto` (SHA-256, HMAC-SHA256, UUID v4, Base64) et `compression` LZ77 | `hexal exemples/tutoriels/13_securite_crypto.hex` |
| 14 | `14_concurrence_parallele.hex` | Parallélisme multi-threads natif (`concurrence.lancer`, `attendre_tout`) | `hexal exemples/tutoriels/14_concurrence_parallele.hex` |
| 15 | `15_algorithmes_recursivite.hex` | Tri rapide (Quicksort) récursif et crible d'Ératosthène | `hexal exemples/tutoriels/15_algorithmes_recursivite.hex` |
| 16 | `16_suite_tests_hexal.hex` | Tests unitaires automatisés avec `tests.affirmer`, `affirmer_egal`, `affirmer_erreur` | `hexal exemples/tutoriels/16_suite_tests_hexal.hex` |

## Partie 2 — Graphique Qt 6, Asynchrone, Données & Système (Tutoriels 17 à 26)

| # | Fichier | Thème & concepts couverts | Commande rapide |
| --- | --- | --- | --- |
| 17 | `17_premiere_fenetre_qt.hex` | Première fenêtre native Qt 6, texte, bouton, callback `quand_clique`, compteur interactif | `hexal exemples/tutoriels/17_premiere_fenetre_qt.hex` |
| 18 | `18_layouts_formulaire_qt.hex` | Formulaire complet : `colonne`, `ligne`, `carte`, `champ_texte`, `liste_deroulante`, `case_a_cocher` | `hexal exemples/tutoriels/18_layouts_formulaire_qt.hex` |
| 19 | `19_themes_design_system.hex` | Bascule `sombre`/`clair` et création d'un thème personnalisé par dictionnaire de jetons | `hexal exemples/tutoriels/19_themes_design_system.hex` |
| 20 | `20_animations_transitions.hex` | Animations fluides (`opacite`, `geometrie`), courbes `ease_out`/`rebond`, `animer_sequence` & `animer_parallele` | `hexal exemples/tutoriels/20_animations_transitions.hex` |
| 21 | `21_qt_quick_qml.hex` | Interface déclarative **Qt Quick / QML**, propriétés, signaux `connecter_signal`, appels `appeler_qml` | `hexal exemples/tutoriels/21_qt_quick_qml.hex` |
| 22 | `22_canvas_graphiques.hex` | Dessin 2D (`graphique.creer_canvas`), graphiques barres/courbe/camembert, grille, export PNG | `hexal exemples/tutoriels/22_canvas_graphiques.hex` |
| 23 | `23_base_de_donnees_sqlite.hex` | Base de données **SQLite 3** (`base_de_donnees`), requêtes paramétrées, `debut_transaction`/`valider`/`annuler` | `hexal exemples/tutoriels/23_base_de_donnees_sqlite.hex` |
| 24 | `24_asynchrone_et_ui.hex` | `asynchrone fonction`, `attendre`, `concurrence.pool_lancer` et mise à jour UI sûre via `interface.executer_sur_ui` | `hexal exemples/tutoriels/24_asynchrone_et_ui.hex` |
| 25 | `25_systeme_images_presse_papiers.hex` | `systeme.infos_materiel`, `repertoires`, `images` (`QImage`/`QPainter`), `fichiers.metadonnees`, `presse_papiers`, `notifications` | `hexal exemples/tutoriels/25_systeme_images_presse_papiers.hex` |
| 26 | `26_temps_processus_ffi.hex` | `temps.chronometre`/`utc`/`formater`, `processus.executer`/`pid_courant`, appel natif **FFI** (`ffi.charger`) | `hexal exemples/tutoriels/26_temps_processus_ffi.hex` |

## Partie 3 — API REST, Auth JWT/OAuth2, XML, IA, 3D & Réseau Bas Niveau (Tutoriels 27 à 30)

| # | Fichier | Thème & concepts couverts | Commande rapide |
| --- | --- | --- | --- |
| 27 | `27_serveur_rest_auth_jwt.hex` | Serveur API REST (`serveur`), routes `:id`, middlewares, JWT HS256 (`auth`), client `reseau` 3.0 | `hexal exemples/tutoriels/27_serveur_rest_auth_jwt.hex` |
| 28 | `28_xml_et_client_ia.hex` | Analyse/sérialisation XML 1.0 (`xml`), conversations & outils `ia`, requêtes OpenAI/Gemini/Anthropic, flux SSE | `hexal exemples/tutoriels/28_xml_et_client_ia.hex` |
| 29 | `29_scene_3d_interactive.hex` | Scène 3D OpenGL (`graphique3d`), cube, sphère, particules, lumière, caméra, capture PNG | `hexal exemples/tutoriels/29_scene_3d_interactive.hex` |
| 30 | `30_securite_et_diagnostics.hex` | OAuth 2.0 PKCE S256 (`auth.pkce_generer`), masquage de secrets, DNS, sockets TCP & UDP natifs | `hexal exemples/tutoriels/30_securite_et_diagnostics.hex` |

## Compiler un tutoriel en exécutable natif

```powershell
# Exécutable console 100 % autonome (0 DLL)
hexal compiler exemples\tutoriels\10_jeu_console_rpg.hex -o rpg.exe
.\rpg.exe

# Exécutable graphique Qt 6
hexal compiler exemples\tutoriels\17_premiere_fenetre_qt.hex -o fenetre.exe
.\fenetre.exe
```
