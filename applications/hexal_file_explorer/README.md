# HEXAL Explorer 3D

**HEXAL Explorer 3D 3.2.0** est une application de gestion de fichiers native écrite en HEXAL 3.1. Elle réutilise les extensions Qt 6 et OpenGL du dépôt, sans ajouter de dépendance logicielle à l'écosystème HEXAL.

## Fonctionnalités

- Navigation dans les dossiers du système, par chemin et par raccourcis Accueil, Bureau, Documents et Téléchargements.
- Tableau avec nom, type, taille lisible et extension.
- Filtrage instantané des éléments du dossier courant.
- Inspecteur des métadonnées et des permissions.
- Aperçu du contenu texte pour les formats courants, limité à 180 Ko pour préserver la réactivité.
- Création de fichiers et dossiers, copie de fichiers, renommage et déplacement de fichiers ou dossiers.
- Suppression avec confirmation explicite, y compris avertissement pour la suppression récursive d'un dossier.
- Export de la liste courante au format CSV.
- Espace 3D OpenGL : cubes pour les dossiers, sphères colorées par famille d'extensions pour les fichiers, contrôles orbitaux à la souris.
- Aperçu 3D natif des modèles Wavefront OBJ et glTF 2.0 (GLTF/GLB).
- Raccourcis : `Ctrl+R` pour actualiser et `Alt+↑` pour remonter d'un niveau.

## Pré-requis

L'application nécessite une distribution HEXAL 3.1 construite avec :
- Qt 6 (module graphique `hexal_qt6`) ;
- le moteur 3D optionnel `hexal_3d` ;
- le compilateur/runtime natif HEXAL.

L'absence de Qt 6 ou du moteur 3D empêche l'exécution de cette application. Ces composants restent optionnels pour les programmes HEXAL qui n'en ont pas besoin.

## Lancer depuis la racine du dépôt

Windows PowerShell :

```powershell
hexal applications/hexal_file_explorer/src/principal.hex
```

Linux / macOS :

```bash
./build/hexal applications/hexal_file_explorer/src/principal.hex
```

## Validation automatisée

Le mode test utilise un bac à sable temporaire et supprime uniquement celui qu'il a créé :

```powershell
hexal applications/hexal_file_explorer/src/principal.hex --auto-test
```

Le test CTest `hexal_explorer_3d` est enregistré lorsque le moteur `hexal_3d` est présent. Il vérifie la navigation de base sur le bac à sable, les opérations sur les fichiers, la recherche, l'aperçu texte, la construction d'une scène 3D et une capture PNG en mode Qt hors écran.

## Limites connues de cette version

- La copie de dossiers entiers n'est pas encore implémentée ; la duplication est réservée aux fichiers.
- La recherche porte sur les noms des éléments du dossier affiché, pas sur tout le disque ni sur le contenu des fichiers.
- Les aperçus intégrés sont textuels ; les images, PDF, vidéos et archives ne disposent pas encore de visionneuse spécialisée.
- La vue 3D représente jusqu'à 54 entrées à la fois afin de rester lisible et fluide. Elle est une vue d'organisation, pas un remplacement de la liste détaillée.
- Les opérations de suppression sont définitives et utilisent l'API système de suppression ; aucun système de corbeille/restauration n'est encore fourni.
- Les permissions sont affichées, mais leur édition n'est volontairement pas exposée dans l'interface.

## Sécurité des opérations

Les actions de création, copie, renommage et déplacement vérifient l'existence de la destination avant toute écriture afin d'éviter l'écrasement silencieux. La suppression nécessite une confirmation et signale explicitement la suppression récursive des dossiers. L'aperçu ne lit pas les fichiers texte au-delà de 180 Ko.
