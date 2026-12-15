# Référence Technique Complète — HEXAL 2.0.0

## 1. Grammaire formelle (EBNF)

```ebnf
programme      ::= { instruction fin_ligne } ;
fin_ligne      ::= '\n' | ';' ;

instruction    ::= var_decl
                 | affectation
                 | si_stmt
                 | repeter_stmt
                 | tantque_stmt
                 | pour_stmt
                 | selon_stmt
                 | fonction_stmt
                 | classe_stmt
                 | structure_stmt
                 | interface_stmt
                 | enum_stmt
                 | type_alias
                 | essayer_stmt
                 | lever_stmt
                 | importer_stmt
                 | 'retourner' [ expression ]
                 | 'arreter'
                 | 'continuer'
                 | expression ;

var_decl       ::= ('variable' | 'constante') (ident [':' type_expr] | '(' ident {',' ident} ')') '=' expression ;
affectation    ::= ['affecter'] lvalue ('='|'+='|'-='|'*='|'/='|'//='|'%='|'**=') expression ;
si_stmt        ::= 'si' expression 'alors' bloc { ('sinonsi' | 'sinon' 'si') expression 'alors' bloc } [ 'sinon' bloc ] 'fin' ;
repeter_stmt   ::= 'repeter' expression 'fois' bloc 'fin' ;
tantque_stmt   ::= 'tantque' expression 'faire' bloc 'fin' ;
pour_stmt      ::= 'pour' ( '(' ident {',' ident} ')' 'dans' expression
                          | ['chaque'] ident ('dans' expression | 'de' expression ('a'|'à') expression ['pas' expression]) )
                   'faire' bloc 'fin' ;
selon_stmt     ::= 'selon' expression { 'cas' expression {',' expression} ['alors'|':'] bloc } [ 'defaut' ['alors'|':'] bloc ] 'fin' ;
fonction_stmt  ::= ['asynchrone'] 'fonction' ident [generiques] '(' [params] ')' ['->' type_expr] bloc 'fin' ;
classe_stmt    ::= 'classe' ident [generiques] ['herite' ident] ['implemente' ident {',' ident}] { membre_classe } 'fin' ;
structure_stmt ::= 'structure' ident [generiques] { membre_struct } 'fin' ;
interface_stmt ::= 'interface' ident { 'fonction' ident '(' [params] ')' ['->' type_expr] } 'fin' ;
(* Note HEXAL 2.0 : le mot-clé `interface` est contextuel ; `interface.lancer()` reste une expression valide. *)
enum_stmt      ::= 'enumeration' ident { ident ['(' [params] ')'] [','] } 'fin' ;
essayer_stmt   ::= 'essayer' bloc { 'attraper' [ident [':' ident]] bloc } [ 'enfin' bloc ] 'fin' ;
lever_stmt     ::= 'lever' expression ;
importer_stmt  ::= 'importer' mod_path ['comme' ident]
                 | 'depuis' mod_path 'importer' ident ['comme' ident] {',' ident ['comme' ident]} ;

type_expr      ::= ident ['<' type_expr {',' type_expr} '>'] ['?'] ;
```

## 2. Mots-clés

- **Déclarations** : `variable`, `constante`, `affecter`, `fonction`, `classe`, `structure`, `interface`, `enumeration`, `constructeur`, `type`, `public`, `prive`, `herite`, `implemente`.
- **Contrôle** : `si`, `alors`, `sinon`, `sinonsi`, `fin`, `repeter`, `fois`, `tantque`, `faire`, `pour`, `chaque`, `de`, `a`, `pas`, `dans`, `selon`, `cas`, `defaut`, `arreter`, `continuer`, `retourner`.
- **Exceptions** : `essayer`, `attraper`, `enfin`, `lever`.
- **Modules** : `importer`, `depuis`, `comme`.
- **Logique et constantes** : `et`, `ou`, `non`, `vrai`, `faux`, `nul`, `moi`, `super`.

## 3. Priorités opératoires (du plus faible au plus fort)

| Niveau | Opérateurs | Associativité |
| --- | --- | --- |
| 1 | `a si cond sinon b` | Droite |
| 2 | `ou` | Gauche |
| 3 | `et` | Gauche |
| 4 | `non`, `!` | Droite (unaire) |
| 5 | `==`, `!=`, `<`, `<=`, `>`, `>=`, `dans`, `pas dans` | Gauche |
| 6 | `??` | Gauche |
| 7 | `+`, `-` | Gauche |
| 8 | `*`, `/`, `//`, `%` | Gauche |
| 9 | `-x`, `+x` | Droite (unaire) |
| 10 | `**` | Droite |
| 11 | `a(args)`, `a[i]`, `a[d:f:p]`, `a.membre` | Gauche |

## 4. Système de types

| Type | Représentation interne | Alias | Notes |
| --- | --- | --- | --- |
| `entier` | `int64_t` (64 bits signé) | `int` | Exact, fast-path natif x86-64 |
| `decimal` | `double` (IEEE 754 64 bits) | `flottant` | Promu automatiquement depuis `entier` |
| `nombre` | `entier` ou `decimal` | — | Supertype numérique |
| `texte` | `HxString` UTF-8 immuable | `chaine` | Indexation et `longueur()` par points de code |
| `booleen` | `vrai` / `faux` | `bool` | Fast-path natif x86-64 |
| `liste` / `liste<T>` | Tableau dynamique `HxList` | — | Mutable, slicing, méthodes fonctionnelles |
| `dictionnaire` / `dictionnaire<K,V>` | Table ordonnée `HxDict` | `dico` | Préserve l'ordre d'insertion |
| `tuple` / `tuple<...>` | Séquence immuable `HxTuple` | — | Déstructurable |
| `ensemble` / `ensemble<T>` | Ensemble unique `HxSet` | — | Opérations ensemblistes |
| `T?` / `optionnel<T>` | `T` ou `nul` | — | Compatible avec `nul` et `??` |
| `nul` | Valeur vide unique | — | Retour par défaut des fonctions |
| `auto` | Typage graduel | `tout` | Vérifié à l'exécution |

## 5. Fonctions natives globales

`afficher(...)`, `afficher_sans_saut(...)`, `saisir([invite])`, `longueur(x)`, `texte(x)`, `entier(x)`, `decimal(x)`, `nombre(x)`, `booleen(x)`, `liste([it])`, `tuple([it])`, `ensemble([it])`, `ajouter(cible, val)`, `plage(n | a,b | a,b,pas)`, `type_de(x)`, `est_instance(obj, Classe)`, `abs(x)`, `min(...)`, `max(...)`, `somme(l)`, `trier(l, [cmp])`, `inverser(x)`, `enumerer(it)`, `zipper(a, b)`, `tout(it)`, `au_moins_un(it)`, `affirmer(cond, [msg])`.

Constructeurs d'erreurs globaux : `Erreur`, `ErreurType`, `ErreurValeur`, `ErreurIndice`, `ErreurCle`, `ErreurDivisionZero`, `ErreurFichier`, `ErreurReseau`, `ErreurSysteme`, `ErreurFormat`, `ErreurAssertion`, `ErreurAttribut`.

### Méthodes intégrées des types de base

- **`texte`** : `.longueur()`, `.majuscules()`, `.minuscules()`, `.nettoyer()`, `.nettoyer_gauche()`, `.nettoyer_droite()`, `.contient(s)`, `.commence_par(p)`, `.finit_par(p)`, `.trouver(s)`, `.remplacer(a, b)`, `.decouper([sep])`, `.joindre(liste)`, `.caracteres()`, `.inverser()`, `.est_numerique()`, `.formater(...)`.
- **`liste`** : `.longueur()`, `.ajouter(x)`, `.inserer(i, x)`, `.retirer(i)`, `.depiler()`, `.supprimer(x)`, `.contient(x)`, `.indice(x)`, `.vider()`, `.copier()`, `.inverser()`, `.trier([cmp])`, `.joindre([sep])`, `.filtrer(fn)`, `.transformer(fn)`, `.reduire(fn, init)`.
- **`dictionnaire`** : `.longueur()`, `.obtenir(cle, [def])`, `.contient(cle)`, `.supprimer(cle)`, `.cles()`, `.valeurs()`, `.paires()`, `.fusionner(autre)`, `.copier()`, `.vider()`.
- **`ensemble`** : `.longueur()`, `.ajouter(x)`, `.supprimer(x)`, `.contient(x)`, `.union(autre)`, `.intersection(autre)`, `.difference(autre)`, `.vider()`.
- **`tuple`** : `.longueur()`, `.contient(x)`.
- **`Erreur`** : attributs `.type`, `.message`, `.fichier`, `.ligne`, `.trace`.

## 6. Référence des 31 modules de la bibliothèque standard

> Consultez [`HEXAL_MODULES_AUDIT.md`](../../HEXAL_MODULES_AUDIT.md) ou exécutez `hexal modules verifier` pour la matrice de fiabilité générée automatiquement à partir des tests réels.

### Modules fondamentaux, données et réseau (12 modules enrichis)
- **`math`** : `PI`, `E`, `TAU`, `INFINI`, `racine`, `puissance`, `abs`, `arrondi`, `plancher`, `plafond`, `tronquer`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `log`, `log10`, `log2`, `exp`, `min`, `max`, `borner`, `pgcd`, `ppcm`, `est_nan`, `est_infini`, `graine`, `aleatoire`, `aleatoire_entier`, `aleatoire_choix`, `melanger`, `degres`, `radians`.
- **`texte`** : `majuscules`, `minuscules`, `titre`, `nettoyer`, `rechercher`, `remplacer`, `decouper`, `joindre`, `contient`, `commence_par`, `finit_par`, `inverser`, `repeter`, `remplir_gauche`, `remplir_droite`, `code_unicode`, `depuis_unicode`, `formater`.
- **`fichiers`** : `lire`, `lire_lignes`, `ecrire`, `ajouter`, `existe`, `est_fichier`, `est_dossier`, `supprimer`, `creer_dossier`, `supprimer_dossier`, `lister`, `copier`, `deplacer`, `taille`, `joindre_chemin`, `nom_fichier`, `dossier_parent`, `extension`, `chemin_absolu`, `metadonnees`, `lire_octets`, `ecrire_octets`, `surveiller`, `lire_async`, `ecrire_async`.
- **`systeme`** : `arguments`, `env`, `definir_env`, `os`, `architecture`, `dossier_courant`, `changer_dossier`, `quitter`, `dormir`, `horodatage`, `horodatage_ms`, `date_heure`, `executer`, `infos_materiel`, `utilisateur`, `repertoires`, `pid`, `permissions`, `definir_permissions`, `stats_memoire`, `collecter_cycles`.
- **`reseau`** : `get`, `post`, `put`, `patch`, `supprimer`, `head`, `options`, `requete` (options `params`, `cookies`, `entetes`, `json`, `formulaire`, `multipart`, `timeout_ms`, `retries`, `lever_erreur` ; réponses `.succes`, `.statut`, `.erreur`, `.json()`, `.texte()`), `get_async`, `post_async`, `telecharger`, `ws_connecter`, `ws_envoyer`, `ws_recevoir`, `ws_fermer`, `tcp_connecter`, `tcp_ecouter`, `udp_creer`, `resoudre_dns`, `creer_serveur_http`, `port_serveur`, `servir_une_requete`, `fermer_serveur`, `ecouter_http`.
- **`json`** : `analyser`, `serialiser`, `lire_fichier`, `ecrire_fichier`.
- **`regex`** : `correspond`, `chercher`, `trouver_tout`, `groupes`, `remplacer`, `decouper`.
- **`crypto`** : `sha256`, `sha512`, `hmac_sha256`, `jeton_aleatoire`, `uuid4`, `base64_encoder`, `base64_decoder`, `hex_encoder`, `hex_decoder`, `comparer_constant`.
- **`journal`** : `configurer`, `deboguer`, `info`, `avertir`, `erreur`, `critique`.
- **`compression`** : `compresser`, `decompresser`, `crc32`, `compresser_fichier`, `decompresser_fichier`.
- **`tests`** : `affirmer`, `affirmer_egal`, `affirmer_different`, `affirmer_erreur`.
- **`concurrence`** : `lancer`, `attendre`, `attendre_tout`, `attendre_delai`, `annuler`, `est_annulee`, `est_terminee`, `pool_lancer`, `creer_verrou`, `verrouiller`, `deverrouiller`, `creer_canal`, `envoyer`, `recevoir`.

### Nouveaux modules HEXAL 2.0 (11 modules graphiques, médias, SQL & OS)
- **`interface`** : `version_qt`, `creer_fenetre`, `creer_fenetre_secondaire`, `lancer`, `quitter`, `traiter_evenements`, `executer_sur_ui`, `minuteur`, `differe`, `definir_theme`, `definir_style`, `surveiller_style`, `colonne`, `ligne`, `grille`, `conteneur`, `panneau`, `carte`, `zone_defilement`, `pile_vues`, `separateur_redimensionnable`, `texte`, `bouton`, `champ_texte`, `zone_texte`, `case_a_cocher`, `bouton_radio`, `liste_deroulante`, `onglets`, `barre_outils`, `barre_menus`, `menu`, `tableau`, `liste`, `arborescence`, `image`, `separateur`, `barre_progression`, `slider`, `curseur`, `selecteur_date`, `compteur`, `dialogue_info`, `dialogue_avertissement`, `dialogue_erreur`, `dialogue_confirmation`, `dialogue_texte`, `dialogue_fichier_ouvrir`, `dialogue_fichier_enregistrer`, `dialogue_dossier`, `animer_sequence`, `animer_parallele`, `creer_vue_qml`, `widget_qml`, `viewport_3d`.
- **`fenetres`** : `minimiser`, `maximiser`, `restaurer`, `plein_ecran`, `normal`, `definir_opacite`, `definir_titre`, `definir_icone`, `definir_sans_bordure`, `centrer`, `focus`, `taille_ecran`, `liste_ecrans`.
- **`notifications`** : `est_disponible`, `envoyer`.
- **`presse_papiers`** : `copier`, `lire`, `vider`, `contient_texte`, `copier_image`.
- **`audio`** : `bip`, `jouer_son`, `creer_lecteur`.
- **`images`** : `creer`, `charger`, `sauvegarder`, `largeur`, `hauteur`, `redimensionner`, `rogner`, `pivoter`, `niveaux_gris`, `inverser_couleurs` (+ méthodes `.pixel`, `.definir_pixel`, `.dessiner_rect`, `.dessiner_cercle`, `.dessiner_texte`).
- **`graphique`** : `creer_canvas`, `graphique_barres`, `graphique_ligne`, `graphique_camembert` (+ méthodes `.effacer`, `.rectangle`, `.cercle`, `.ligne`, `.texte`, `.exporter_png`, `.mettre_a_jour_barres`, `.mettre_a_jour_ligne`, `.mettre_a_jour_camembert`).
- **`base_de_donnees`** : `pilotes`, `ouvrir` (+ méthodes `.executer`, `.requete`, `.debut_transaction`, `.valider`, `.annuler`, `.tables`, `.fermer`).
- **`temps`** : `horodatage`, `horodatage_ms`, `monotone_ms`, `chronometre`, `utc`, `dormir`, `maintenant`, `composants`, `formater`, `ajouter_jours`, `difference_secondes`.
- **`processus`** : `pid_courant`, `executer`, `executer_args`, `lancer`, `terminer`.
- **`ffi`** : `charger`, `charger_extension`, `version_abi`.

### Nouveaux modules HEXAL 3.0 (5 modules REST, Auth, XML, IA & 3D)
- **`serveur`** : `creer`, `reponse_json`, `reponse_texte`, `reponse_erreur` (+ méthodes `.route`, `.get`, `.post`, `.put`, `.patch`, `.supprimer`, `.utiliser`, `.gestionnaire_erreur`, `.ecouter`, `.lancer`, `.servir_une`, `.port`, `.fermer`).
- **`auth`** : `jwt_creer`, `jwt_verifier`, `jwt_decoder`, `pkce_generer`, `oauth2_url_autorisation`, `secret_env`, `masquer_secret`.
- **`xml`** : `analyser`, `serialiser`, `chercher`, `chercher_tout`.
- **`ia`** : `message`, `conversation`, `outil`, `construire_requete_openai`, `construire_requete_gemini`, `construire_requete_anthropic`, `appeler_openai`, `appeler_gemini`, `appeler_ollama`, `analyser_flux_sse`, `mcp_appeler`.
- **`graphique3d`** *(modulaire optionnel via `hexal_3d.dll` / `libhexal_3d.so`)* : `version_moteur`, `vecteur3`, `creer_scene`, `creer_scene_reference` (+ méthodes `creer_camera`, `obtenir_camera`, `creer_lumiere`, `creer_cube`, `creer_sphere`, `creer_plan`, `creer_cylindre`, `charger_modele`, `creer_particules`, `ajouter`, `supprimer`, `vider`, `widget`, `viewport`, `afficher_grille`, `afficher_axes`, `definir_fond`, `activer_controles_orbite`, `quand_mise_a_jour`, `quand_touche`, `avancer`, `capturer_image`, `statistiques`, `diagnostic_rendu`, `differe`, `lancer`).

### Modules Écosystème HEXAL 3.0.2 / 3.1 (3 modules Événements, Configuration & Sérialisation)
- **`evenements`** : `creer_bus`, `bus_global` (+ méthodes `.declarer`, `.abonner`, `.abonner_une_fois`, `.desabonner`, `.emettre`, `.nombre_abonnes`, `.historique`, `.vider`).
- **`configuration`** : `analyser_toml`, `serialiser_toml`, `charger`, `valider`.
- **`serialisation`** : `vers_json`, `depuis_json`, `vers_toml`, `depuis_toml`, `encoder_binaire`, `decoder_binaire`, `valider_schema`.

## 7. Codes d'erreur, avertissements et sécurité

| Code | Phase | Signification |
| --- | --- | --- |
| `E1001` | Lexer | Chaîne de caractères non terminée |
| `E1002` | Lexer | Littéral numérique invalide |
| `E1003` | Lexer | Caractère inconnu |
| `E2001`–`E2010` | Parser | Jeton ou mot-clé attendu, cible d'affectation invalide, expression attendue |
| `E3001` | Sema | Type HEXAL inconnu |
| `E3002`–`E3003` | Sema | Valeur par défaut ou initialisation de type incompatible |
| `E3004`–`E3006` | Sema | Variable non déclarée, modification d'une `constante`, affectation incompatible |
| `E3007` | Sema | Accès interdit à un attribut ou une méthode `prive` |
| `E3008`–`E3012` | Sema | Type invalide dans condition `si`/`tantque` ou bornes de boucle |
| `E3013`–`E3016` | Sema | `arreter`/`continuer` hors boucle, `retourner` hors fonction ou type retour incompatible |
| `E3017`–`E3019` | Sema | Classe parente ou interface inconnue, méthode d'interface non implémentée |
| `E3020`–`E3038` | Sema | Membre de module inconnu, identifiant inconnu, opérandes incompatibles, arité incorrecte, `super` invalide, valeur/module non appelable (`E3037`), membre/méthode introuvable (`E3038`) |
| `E3101`–`E3103` | Modules | Importation circulaire, fichier illisible, module introuvable |
| `W3101`–`W3108`, `O3101` | Qualité | Variable inutilisée, `attraper` vide, `async` non attendu, `selon` non exhaustif, ressource non fermée, code mort, import inutilisé, concurrence, concaténation en boucle |
| `SEC001`–`SEC007` | Sécurité | Secrets en dur, injection commande/SQL, HTTP non chiffré, FFI, traversée de chemin, `attraper` vide |

## 7b. Commandes CLI HEXAL 3.0

`hexal <fichier.hex>`, `lancer`, `verifier [--langue fr|en|es|de]`, `compiler [-o] [--debug|--release] [--sans-cache] [--cible]`, `construire`, `publier [--format dossier|zip] [--certificat]`, `verifier-integrite <dist>`, `nouveau <nom> [--modele ...]`, `tester`, `formater`, `corriger [--appliquer] [--oui]`, `diagnostic [--format json]`, `analyser`, `ast`, `types`, `diagnostics`, `documentation [--module]`, `securite analyser`, `installer`, `dependances`, `supprimer`, `mettre-a-jour`, `nettoyer`, `lsp`, `dap`, `mcp [--racine] [--lecture-seule] [--sans-execution] [--timeout]`, `version`, `aide`.

## 8. Format officiel `hexal.toml` et paquets

```toml
[projet]
nom = "mon_projet"
version = "0.1.0"
description = "Description du projet"
auteur = "Nom"
point_entree = "src/principal.hex"
type = "executable" # ou "bibliotheque"

[compilation]
optimisation = "release" # ou "debug"
cible = "windows-x64"    # windows-x64, linux-x64, macos-x64

[dependances]
ma_lib = { chemin = "../ma_lib", version = ">=0.1.0" }
```

Contraintes de versions SemVer prises en charge : `=1.0.0`, `>=1.0.0`, `<=2.0.0`, `>1.0.0`, `<2.0.0`, `^1.2.0`, `*`. Les paquets résolus sont copiés dans `paquets_hexal/<nom>/` et consignés dans `hexal.lock`.
