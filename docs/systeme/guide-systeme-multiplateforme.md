# Guide Système, Asynchrone, Données, FFI & Multiplateforme (HEXAL 2.0.0)

HEXAL 2.0.0 étend fortement l'intégration système, la programmation asynchrone, la persistance de données et l'interopérabilité native.

---

## 1. Programmation asynchrone & concurrence

### `asynchrone fonction` et `attendre`

Une fonction marquée `asynchrone` démarre immédiatement son exécution dans un fil natif géré par le runtime et renvoie un handle de tâche. L'opérateur `attendre` suspend uniquement l'appelant jusqu'à obtenir la valeur de retour (ou propager une exception levée dans la tâche).

```hexal
asynchrone fonction calculer(n: entier) -> entier
    variable s = 0
    pour i de 1 a n faire s += i fin
    retourner s
fin

variable t1 = calculer(5000)
variable t2 = calculer(10000)
afficher("Résultats :", attendre t1, attendre t2)
```

### Pool de threads, délais et annulation (`importer concurrence`)
- `concurrence.pool_lancer(fn, liste_elements, [nb_threads])` : répartit le traitement sur un pool de threads natifs et renvoie la liste ordonnée des résultats.
- `concurrence.attendre_delai(tache, timeout_ms)` : attend au maximum `timeout_ms` ms (lève `ErreurDelai` en cas d'expiration).
- `concurrence.annuler(tache)` / `est_annulee(tache)` / `est_terminee(tache)`.
- `concurrence.creer_verrou()` + `verrouiller` / `deverrouiller` ; `creer_canal()` + `envoyer` / `recevoir`.

### Règle d'or avec Qt 6
Ne modifiez jamais un widget directement depuis une tâche en arrière-plan. Utilisez **`interface.executer_sur_ui(fonction() ... fin)`**, qui poste le callback via `Qt::QueuedConnection` sur le thread graphique principal.

---

## 2. Intégration système approfondie

### `systeme`
- `systeme.infos_materiel()` → `{"coeurs_cpu": 12, "memoire_totale_mo": ..., "memoire_libre_mo": ...}`.
- `systeme.utilisateur()`, `systeme.pid()`, `systeme.os()`, `systeme.architecture()`.
- `systeme.repertoires()` → `{"accueil": ..., "bureau": ..., "documents": ..., "temporaire": ..., "donnees": ...}`.
- `systeme.permissions(chemin)` → `{"lecture": vrai, "ecriture": vrai, "execution": ...}` ; `systeme.definir_permissions(chemin, lecture_seule)`.

### `fichiers`
- `fichiers.metadonnees(chemin)` → `{"taille", "modification", "est_fichier", "est_dossier", "lecture_seule"}`.
- `fichiers.lire_octets(chemin)` / `fichiers.ecrire_octets(chemin, liste_octets)`.
- `fichiers.surveiller(chemin, callback, intervalle_ms = 250)` → renvoie un observateur en arrière-plan (`.arreter()`, `.est_actif()`).
- `fichiers.lire_async(chemin)` / `fichiers.ecrire_async(chemin, contenu)` → tâches compatibles avec `attendre`.

### `processus`, `temps`, `notifications`, `presse_papiers`, `audio`
- `processus.pid_courant()`, `processus.executer(cmd)` → `{"code", "sortie"}`, `processus.lancer(cmd)` → handle (`.pid()`, `.est_en_cours()`, `.attendre()`, `.terminer()`), `processus.terminer(pid)`.
- `temps.chronometre()` → handle haute précision (`.ecoule_ms()`, `.ecoule_s()`, `.reinitialiser()`), `temps.utc()`, `temps.monotone_ms()`, `temps.formater(ts, fmt)`, `temps.composants(ts)`, `temps.dormir(ms)`.
- `notifications.est_disponible()`, `notifications.envoyer(titre, message, icone, duree)`.
- `presse_papiers.copier(texte)`, `lire()`, `vider()`, `contient_texte()`, `copier_image(img_ou_chemin)`.
- `audio.bip(frequence, duree)`, `audio.jouer_son(chemin, volume)`, `audio.creer_lecteur(chemin, volume)` (`.charger()`, `.jouer()`, `.pauser()`, `.arreter()`, `.definir_volume()`, `.position()`, `.duree()`, `.en_lecture()`).

---

## 3. Réseau asynchrone & WebSockets (`reseau`)

En plus de `get`, `post`, `put`, `supprimer`, `creer_serveur_http` et `ecouter_http` :
- `reseau.get_async(url, [entetes])` / `reseau.post_async(url, corps, [entetes])` : requêtes HTTP/HTTPS non bloquantes renvoyant des tâches `attendre`.
- `reseau.telecharger(url, destination, [entetes])` : télécharge directement vers un fichier disque.
- **WebSockets RFC 6455 (`ws://`)** : `reseau.ws_connecter(url)`, `ws_envoyer(ws, texte)`, `ws_recevoir(ws, timeout_ms)`, `ws_fermer(ws)`.

---

## 4. Base de données SQLite 3 (`base_de_donnees`), Images (`images`) et Graphiques (`graphique`)

- **`base_de_donnees`** : utilise `Qt6::Sql` (`QSQLITE`) avec requêtes préparées paramétrées (`?` ou `:nom`) et transactions ACID (`ouvrir(chemin)`, `pilotes()`, `executer(sql, params)`, `requete(sql, params)`, `debut_transaction()`, `valider()`, `annuler()`, `tables()`, `fermer()`).
- **`images`** : création, chargement, dessin `QPainter`, manipulation pixel par pixel, `redimensionner`, `rogner`, `pivoter`, `niveaux_gris`, `inverser_couleurs`, `sauvegarder`.
- **`graphique`** : `creer_canvas` (`effacer`, `rectangle`, `cercle`, `ligne`, `texte`, `exporter_png`) et widgets statistiques prêts à l'emploi (`graphique_barres`, `graphique_ligne`, `graphique_camembert`, et leurs méthodes `mettre_a_jour_*`).

---

## 5. Interopérabilité native FFI & extensions (`ffi`)

```hexal
importer ffi
variable lib = ffi.charger("kernel32.dll")
si lib.contient("GetCurrentProcessId") alors
    afficher("PID natif :", lib.appeler_i64("GetCurrentProcessId"))
fin
lib.fermer()
```

- `ffi.version_abi()` → `200` (`HX_EXT_ABI_VERSION`).
- `ffi.charger(chemin)` → handle sécurisé (`.contient(sym)`, `.appeler_i64(sym, ...)`, `.appeler_f64(sym, ...)`, `.fermer()`). Aucun pointeur brut n'est exposé au code HEXAL.
- `ffi.charger_extension(chemin_dll, [nom_module])` → charge une extension native HEXAL sans modifier ni recompiler le compilateur.

---

## 6. Architecture multiplateforme & différences OS

| Composant | Windows 10/11 x64 | Linux x64 | macOS x64 / ARM64 |
| --- | --- | --- | --- |
| Exécution VM & CLI | Validé localement | Build CMake + CI GitHub Actions | Build CMake + CI GitHub Actions |
| Code machine natif | PE32+ autonome (Win64 ABI) | Émetteur ELF64 (SysV AMD64) | Émetteur Mach-O 64 (SysV AMD64) |
| Graphique Qt 6 | `hexal_qt6.dll` (Qt 6.8.3 validé) | `libhexal_qt6.so` (CI Qt 6) | `libhexal_qt6.dylib` (CI Qt 6) |
| HTTP/HTTPS | WinHTTP natif | `curl` / sockets POSIX | `curl` / sockets POSIX |
| WebSockets / Serveur | Winsock2 | Sockets POSIX | Sockets POSIX |
| Presse-papiers console | Win32 `OpenClipboard` | Via Qt 6 `QClipboard` | Via Qt 6 `QClipboard` |
| Installateur natif | `HEXAL-2.0.0-Setup.exe` | Script `./construire-linux.sh` | Script `./construire-linux.sh` |
