# Glossaire officiel français de HEXAL 3.1.0

Ce glossaire définit la terminologie française officielle utilisée de manière cohérente dans le compilateur, le runtime, la CLI, les diagnostics, l'installateur et la documentation HEXAL.

Les sigles techniques internationaux standards (`HTTP`, `HTTPS`, `JSON`, `TOML`, `YAML`, `XML`, `SQL`, `SQLite`, `API`, `REST`, `JWT`, `OAuth 2.0`, `TCP`, `UDP`, `DNS`, `TLS`, `GPU`, `OpenGL`, `Qt 6`, `QML`, `LSP`, `DAP`, `MCP`, `ABI`, `ARC`, `RAII`, `CRC32`, `SHA-256`, `PATH`, `PE`, `ELF`, `Mach-O`) sont conservés tels quels.

| Terme officiel HEXAL (FR) | Équivalent technique courant | Définition |
|---|---|---|
| **Affectation** | Assignment | Opération consistant à stocker une valeur dans une variable ou un attribut (`=`, `+=`, etc.). |
| **Analyse sémantique** | Semantic analysis | Phase du compilateur vérifiant les types, portées, interfaces, ressources et règles statiques. |
| **Arbre syntaxique abstrait (AST)** | Abstract Syntax Tree | Représentation structurée du programme exportable via `hexal ast`. |
| **Arité** | Arity | Nombre de paramètres attendus par une fonction ou une macro. |
| **Avertissement** | Warning (`Wxxxx`) | Diagnostic signalant un risque qualité, ressource ou concurrence sans bloquer la compilation. |
| **Backend natif** | Native codegen backend | Générateur de code machine x86-64 autonome produisant des exécutables sans C++. |
| **Bus d'événements** | Event bus | Mécanisme `evenements` permettant déclaration, abonnement, émission et isolation d'erreurs. |
| **Canal (borné / non borné)** | Bounded / unbounded channel | File thread-safe `concurrence.creer_canal(capacite)` pour échanger des messages entre tâches. |
| **Code mort** | Dead / unreachable code | Instructions inaccessibles après `retourner`, `lever`, `arreter` ou `continuer` (`W3106`). |
| **Comptage de références (ARC)** | Automatic Reference Counting | Stratégie mémoire atomique libérant immédiatement les objets dès que leur compteur tombe à 0. |
| **Contre-pression** | Backpressure | Mécanisme d'un canal borné bloquant l'émetteur lorsque sa capacité est atteinte. |
| **Correspondance de motifs** | Pattern matching | Instruction `selon` / `cas` avec déstructuration de variantes/tuples, jokers `_` et gardes `si`. |
| **Couverture de code** | Code coverage | Pourcentage réel de lignes exécutables effectivement parcourues pendant `hexal tester --couverture`. |
| **Déballage** | Unwrapping | Extraction de la valeur interne d'un `Resultat` ou d'une `Option` (`.deballer()`, `.deballer_ou()`). |
| **Diagnostic** | Compiler diagnostic | Message structuré (code, titre, cause, suggestion, solution, JSON) produit par HEXAL. |
| **Énumération** | Tagged union / Enum | Type algébrique `enumeration` dont chaque variante peut porter des champs typés. |
| **Exhaustivité** | Exhaustiveness | Vérification qu'un bloc `selon` traite toutes les variantes possibles (`W3104`). |
| **Fermeture** | Closure | Fonction anonyme capturant les variables de sa portée englobante. |
| **Garde** | Pattern guard | Condition booléenne supplémentaire `si <expr>` sur une branche `cas` de `selon`. |
| **Gestion déterministe (RAII)** | Deterministic resource management | Bloc `avec expr comme r faire ... fin` garantissant l'appel automatique à `r.fermer()`. |
| **Horodatage RFC 3161** | RFC 3161 timestamping | Scellement cryptographique de la date d'une signature Authenticode pour qu'elle reste valide. |
| **Inférence de types** | Type inference | Déduction automatique du type d'une variable à partir de son initialiseur. |
| **Jeton d'annulation** | Cancellation token | Objet coopératif `concurrence.jeton_annulation()` permettant d'interrompre proprement une tâche. |
| **Macro contrôlée** | Hygienic compile-time macro | Règle d'expansion AST (`macro nom(...)`) vérifiée en arité et profondeur maximale (32). |
| **Manifeste de distribution** | Distribution manifest | Fichier `manifeste_distribution.json` recensant les fichiers publiés et leurs empreintes SHA-256. |
| **Option (`Option<T>`)** | Option / Maybe type | Type natif représentant la présence (`Quelque(v)`) ou l'absence explicite (`Aucun`) d'une valeur. |
| **Ordonnanceur** | Async task scheduler | Composant runtime gérant les tâches asynchrones, délais (`avec_delai`), annulations et statistiques. |
| **Plugin** | Plugin / extension module | Module installable en espace utilisateur doté d'un manifeste `plugin.toml`, ABI et SHA-256. |
| **Portée** | Scope | Zone du programme dans laquelle une variable, constante ou fonction est visible. |
| **Rechargement à chaud** | Hot reload | Rechargement contrôlé sur modification de fichier (`hexal surveiller`, QML/QSS sous Qt 6). |
| **Résultat (`Resultat<T, E>`)** | Result type | Type natif représentant une opération réussie (`Succes(v)`) ou échouée (`Echec(err)`). |
| **Sérialisation binaire HXB1** | HXB1 versioned binary format | Format binaire compact de HEXAL 3.1 intégrant numéro de version et somme de contrôle CRC32. |
| **Signature Authenticode** | Authenticode code signing | Signature cryptographique officielle d'un exécutable Windows par certificat de confiance. |
| **Tâche asynchrone** | Async task / Future | Exécution non bloquante produite par une fonction `async` / `asynchrone` et attendue par `await` / `attendre`. |
