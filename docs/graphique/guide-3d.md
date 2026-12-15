# Guide du Moteur 3D OpenGL Modulaire (`graphique3d`) — HEXAL 3.0.2

Le module `graphique3d` est livré sous forme de bibliothèque dynamique modulaire (**`hexal_3d.dll`** sous Windows, `libhexal_3d.so` sous Linux, `libhexal_3d.dylib` sous macOS).  
Il n'est chargé **que** lorsque votre programme exécute `importer graphique3d` : les applications console et 2D n'embarquent aucune dépendance 3D.

---

## 1. Architecture du Moteur

- **Fenêtre GPU OpenGL & Viewport 3D intégré Qt 6** : basé sur `QOpenGLWidget` (`Qt6::OpenGL` / `Qt6::OpenGLWidgets`) avec VAO/VBO/EBO GPU, sélection automatique de shaders 3 niveaux (`330 core` / `300 es` / `1.20`), textures GPU (`QOpenGLTexture`), éclairage Blinn-Phong, grille + axes XYZ, HiDPI et intégration directe dans un layout Qt via `interface.viewport_3d(scene)` ou `scene.widget()`.
- **Contrôles interactifs intégrés** : rotation orbitale à la souris (glisser), zoom molette, navigation clavier (`WASD` / flèches), plus callbacks HEXAL `quand_mise_a_jour(dt)` et `quand_touche(touche)`.
- **Repli logiciel Z-buffer garanti (zéro écran noir)** : garantit un rendu 3D réel dans `paintGL()` et `scene.capturer_image("rendu.png")` même en mode hors écran (`QT_QPA_PLATFORM=offscreen`) ou sans contexte GPU matériel.
- **Chargeurs de maillages natifs** :
  - **Wavefront `.obj`** (sommets `v`, normales `vn`, faces triangles et polygones triangulés en éventail).
  - **glTF 2.0 (`.gltf` JSON + `.glb` binaire)** (décodage `POSITION` / `NORMAL` / `indices` depuis les buffers binaires ou data URI Base64).

---

## 2. API Complète de `graphique3d`

### Fonctions du module
- `graphique3d.version_moteur() -> texte`
- `graphique3d.vecteur3(x, y, z) -> liste`
- `graphique3d.creer_scene(titre = "HEXAL 3D", largeur = 960, hauteur = 600, fond = "#0d1220") -> Scene3D`
- `graphique3d.creer_scene_reference(titre = "HEXAL 3D — Scène de référence", largeur = 960, hauteur = 600) -> Scene3D` (crée une scène prête à l'emploi avec sol, cube damier, axes, grille, lumière et caméra)

### Méthodes de `Scene3D`
- `scene.creer_camera(position = [0, 2.2, 6], cible = [0, 0, 0], fov = 45.0) -> Camera3D`
- `scene.creer_lumiere(type = "directionnelle", position = [4, 8, 6], couleur = "#ffffff", intensite = 1.0) -> Lumiere3D`
- `scene.creer_cube(taille = 1.5, couleur = "#579BFF") -> Objet3D`
- `scene.creer_sphere(rayon = 1.0, segments = 20, couleur = "#22c55e") -> Objet3D`
- `scene.creer_plan(largeur = 8.0, profondeur = 8.0, couleur = "#26314c") -> Objet3D`
- `scene.creer_cylindre(rayon = 0.6, hauteur = 1.6, segments = 20, couleur = "#f59e0b") -> Objet3D`
- `scene.charger_modele(chemin) -> Objet3D` (`.obj`, `.gltf`, `.glb`)
- `scene.creer_particules(nombre = 60, couleur = "#7dd3fc", vitesse = 1.0) -> Particules3D`
- `scene.ajouter(element)` / `scene.supprimer(element)` / `scene.vider()`
- `scene.widget([w_min, h_min])` / `scene.viewport([w_min, h_min])` (ou `interface.viewport_3d(scene)`) — retourne un widget Qt 6 intégrable dans n'importe quel layout
- `scene.obtenir_camera() -> Camera3D`, `scene.afficher_grille(actif)`, `scene.afficher_axes(actif)`, `scene.definir_fond("#RRGGBB")`, `scene.redimensionner(w, h)`, `scene.actualiser()`
- `scene.activer_controles_orbite(actif = vrai)`
- `scene.quand_mise_a_jour(fonction(dt) ... fin)`
- `scene.quand_touche(fonction(touche) ... fin)`
- `scene.avancer(dt = 0.016)` — fait avancer manuellement l'animation et les particules.
- `scene.capturer_image(chemin_png) -> booleen`
- `scene.statistiques() -> dictionnaire` (`objets`, `triangles`, `lumieres`, `particules`, `images_rendues`, `opengl_actif`)
- `scene.diagnostic_rendu() -> dictionnaire` (`mode_rendu`, `opengl_actif`, `version_opengl`, `erreur_shader`, `frames_rendues`, `largeur`, `hauteur`, `objets`, `triangles`)
- `scene.differe(ms, fn)`, `scene.lancer() -> entier` / `scene.afficher()` / `scene.fermer()`

### Méthodes de `Objet3D`
- `definir_position(x, y, z)` / `obtenir_position() -> [x, y, z]`
- `definir_rotation(rx, ry, rz)` (degrés)
- `definir_echelle(sx, sy, sz)`
- `animer_rotation(vx, vy, vz)` (degrés par seconde)
- `definir_couleur("#RRGGBB")`
- `definir_materiau(brillance, metallique)`
- `definir_texture(chemin_image)` / `definir_texture_damier(c1, c2, [taille])`
- `definir_visible(vrai|faux)`
- `nombre_triangles() -> entier`

### Méthodes de `Camera3D`
- `definir_position(x, y, z)`, `regarder(x, y, z)`, `orbiter(yaw, pitch)`, `zoomer(delta)`, `definir_fov(fov)`.

---

## 3. Exemple Exécutable & Application de Démonstration

- Tutoriel 29 : `hexal exemples/tutoriels/29_scene_3d_interactive.hex`
- Application complète : `hexal applications/hexal_3d_studio/src/principal.hex`
