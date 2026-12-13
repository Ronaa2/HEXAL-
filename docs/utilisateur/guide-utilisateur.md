# Guide Utilisateur Complet — HEXAL 2.0.0

Ce guide vous accompagne de votre tout premier programme console jusqu'aux applications graphiques Qt 6 et aux exécutables natifs autonomes.

---

## 1. Présentation et premier programme

HEXAL combine une syntaxe française lisible (inspirée de l'ergonomie de Python) avec un **typage statique inféré** et un **compilateur natif x86-64 autonome**.

Créez un fichier `bonjour.hex` :

```hexal
# Mon premier programme HEXAL
afficher("Bonjour HEXAL !")
```

Exécutez-le immédiatement ou compilez-le en exécutable autonome :

```powershell
# Exécution directe (VM HEXAL IR)
hexal lancer bonjour.hex

# Vérification syntaxique et de types sans exécution
hexal verifier bonjour.hex

# Compilation en exécutable Windows x86-64 natif (sans C++ ni Visual Studio)
hexal compiler bonjour.hex -o bonjour.exe
.\bonjour.exe
```

---

## 2. Variables, constantes et types de données

### Déclaration et inférence

```hexal
variable nom: texte = "Aaron"       # type explicite
variable age = 16                   # type inféré : entier
variable prix: decimal = 19.99      # virgule flottante IEEE 754 (64 bits)
variable score: nombre = 15         # accepte entier et decimal
variable actif: booleen = vrai      # vrai ou faux
variable rien: nul = nul            # absence de valeur
variable libre: auto = "flexible"   # typage graduel dynamique

constante PI: decimal = 3.14159265  # immuable (toute réaffectation est refusée)
```

### Types optionnels (`T?`) et alias (`type`)

```hexal
variable resultat: entier? = nul
afficher(resultat ?? 0)   # 0 (coalescence nulle)
resultat = 42
afficher(resultat ?? 0)   # 42

type Identifiant = entier
variable user_id: Identifiant = 1001
```

### Conversions explicites et littéraux

```hexal
variable hex_val = 0xFF        # 255
variable bin_val = 0b1010      # 10
variable million = 1_000_000   # 1000000

variable n = entier("42")      # 42
variable d = decimal("3.14")   # 3.14
variable s = texte(123)        # "123"
variable b = booleen(0)        # faux
afficher(type_de(n))           # "entier"
```

### Chaînes formatées (`f"..."`) et chaînes multilignes (`"""..."""`)

```hexal
variable ville = "Paris"
variable temp = 22
afficher(f"Il fait {temp} °C à {ville} (demain : {temp + 2} °C).")

variable poeme = """
Ligne 1
Ligne 2
"""
```

---

## 3. Opérateurs

- **Arithmétiques** : `+`, `-`, `*`, `/` (division décimale), `//` (division entière), `%` (modulo), `**` (puissance, associative à droite : `2 ** 3 ** 2 == 512`).
- **Chaînes et listes** : `+` (concaténation), `*` (répétition : `"ha" * 3 == "hahaha"`, `[0] * 3 == [0, 0, 0]`).
- **Comparaisons** : `==`, `!=`, `<`, `<=`, `>`, `>=`, `dans`, `pas dans`.
- **Logiques (court-circuit)** : `et`, `ou`, `non` (ou `!`).
- **Coalescence** : `a ?? b` (renvoie `a` si `a != nul`, sinon `b`).
- **Affectation composée** : `=`, `+=`, `-=`, `*=`, `/=`, `//=`, `%=`, `**=`. Le mot-clé historique `affecter x = 10` est également supporté.
- **Expression ternaire** : `variable msg = "Majeur" si age >= 18 sinon "Mineur"`.

---

## 4. Structures de contrôle

### Conditions `si / sinon si / sinon / fin`

```hexal
si note >= 16 alors
    afficher("Très bien")
sinon si note >= 12 alors
    afficher("Bien")
sinon
    afficher("À renforcer")
fin
```

### Correspondance de motifs `selon / cas / defaut / fin`

```hexal
selon commande
    cas "aide", "h" alors
        afficher("Affichage de l'aide")
    cas "quitter" alors
        afficher("Au revoir")
    defaut
        afficher("Commande inconnue")
fin
```

### Boucles (`repeter`, `tantque`, `pour`)

```hexal
# Répéter N fois
repeter 3 fois
    afficher("HEXAL")
fin

# Tant que
variable i = 0
tantque i < 5 faire
    i += 1
    si i == 3 alors continuer fin
    si i == 5 alors arreter fin
    afficher(i)
fin

# Pour chaque élément
pour fruit dans ["pomme", "poire", "cerise"] faire
    afficher(fruit)
fin

# Pour compteur (bornes inclusives, pas optionnel positif ou négatif)
pour k de 1 a 10 pas 2 faire
    afficher(k)
fin
```

---

## 5. Fonctions, lambdas et fermetures

```hexal
# Fonction typée avec valeurs par défaut et retour explicite
fonction saluer(nom: texte, poli: booleen = vrai) -> texte
    si poli alors
        retourner f"Bonjour {nom} !"
    fin
    retourner f"Salut {nom}"
fin

# Appels positionnels ou nommés
afficher(saluer("Aaron"))
afficher(saluer(nom = "Aaron", poli = faux))

# Fonctions anonymes (lambdas)
variable carre = (x) => x * x
afficher(carre(9))

# Fermeture (closure) capturant une variable locale mutable
fonction creer_compteur(depart: entier)
    variable n = depart
    retourner fonction() -> entier
        n += 1
        retourner n
    fin
fin
variable c = creer_compteur(10)
afficher(c(), c())  # 11 12

# Fonction générique
fonction identite<T>(x: T) -> T
    retourner x
fin
```

---

## 6. Collections

### Listes et découpage (slicing)

```hexal
variable notes: liste<entier> = [12, 18, 15, 20, 9]
afficher(notes[0], notes[-1])      # 12 9
afficher(notes[1:4])               # [18, 15, 20]
afficher(notes[::-1])              # [9, 20, 15, 18, 12]

notes.ajouter(17)
variable bonnes = notes.filtrer((n) => n >= 15)
variable doubles = bonnes.transformer((n) => n * 2)
variable somme_tot = bonnes.reduire((acc, x) => acc + x, 0)
```

### Dictionnaires, tuples et ensembles

```hexal
variable profil: dictionnaire<texte, auto> = {"nom": "Aaron", "age": 16}
profil["langage"] = "HEXAL"
afficher(profil.obtenir("ville", "Inconnue"))

pour (cle, val) dans profil.paires() faire
    afficher(f"{cle} => {val}")
fin

variable coord = (48.8566, 2.3522)
variable (lat, lon) = coord

variable a = #{1, 2, 3}
variable b = #{3, 4, 5}
afficher(a.union(b), a.intersection(b), a.difference(b))
```

---

## 7. Programmation orientée objet

HEXAL prend en charge les **classes**, **constructeurs**, **encapsulation (`public`/`prive`)**, **héritage (`herite`)**, **`super`**, **polymorphisme**, **interfaces (`interface`/`implemente`)**, **structures (`structure`)** et **énumérations (`enumeration`)** :

```hexal
interface Affichable
    fonction decrire() -> texte
fin

classe Animal implemente Affichable
    public nom: texte = ""
    prive energie: entier = 100

    constructeur(nom: texte)
        moi.nom = nom
    fin

    fonction decrire() -> texte
        retourner f"Animal({moi.nom})"
    fin
fin

classe Chien herite Animal
    constructeur(nom: texte)
        super(nom)
    fin

    fonction decrire() -> texte
        retourner f"Chien({moi.nom})"
    fin
fin

structure Point
    x: decimal = 0.0
    y: decimal = 0.0
fin

enumeration Statut
    EnAttente
    Termine(duree: entier)
fin
```

---

## 8. Gestion des erreurs et exceptions

```hexal
essayer
    variable r = 10 / 0
attraper err: ErreurDivisionZero
    afficher("Division impossible :", err.message)
    afficher(err.trace)
attraper err
    afficher("Autre erreur :", err.type, err.message)
enfin
    afficher("Nettoyage systématique.")
fin

# Lever une exception personnalisée
si age < 0 alors
    lever ErreurValeur("L'âge ne peut pas être négatif.")
fin
```

---

## 9. Modules, projets et paquets

```hexal
importer math
importer fichiers comme f
depuis math importer racine, PI
```

### Créer et construire un projet complet

```powershell
hexal nouveau mon_projet
cd mon_projet
hexal lancer src/principal.hex
hexal construire
.\dist\mon_projet.exe
hexal tester
```

### Installer un paquet local ou une bibliothèque

```powershell
hexal installer ..\ma_bibliotheque
```

Le manifeste `hexal.toml` et le fichier verrou `hexal.lock` sont mis à jour automatiquement, et le paquet est installé dans `paquets_hexal/`.

---

## 10. Compilation native, débogage et optimisation

- **Mode Release (défaut)** : `hexal compiler app.hex -o app.exe --release` (active toutes les passes d'optimisation HEXAL IR : repliement de constantes, simplifications algébriques, élimination de code mort et nettoyage de sauts).
- **Mode Debug** : `hexal compiler app.hex -o app_debug.exe --debug` (désactive les optimisations IR et conserve le marquage debug).
- **Inspection IR & Assembleur x86-64** :
  ```powershell
  hexal compiler app.hex --emettre-ir --emettre-asm
  ```
- **Formatage automatique** :
  ```powershell
  hexal formater app.hex
  hexal formater app.hex --verifier
  ```
- **Exécution directe en une commande (HEXAL 2.0)** :
  ```powershell
  hexal mon_programme.hex
  ```
- **Génération de projets (7 modèles)** :
  ```powershell
  hexal nouveau MonApp --modele widgets        # Application Qt 6 Widgets
  hexal nouveau MonAppQuick --modele quick     # Application Qt Quick / QML
  hexal nouveau MonServeur --modele serveur    # Serveur HTTP
  ```
- **Packaging distribuable (`hexal publier`)** :
  ```powershell
  hexal publier                                # Compile en release + déploie ressources et DLL Qt si nécessaire
  hexal nettoyer                               # Supprime dist/ et les artefacts temporaires
  ```
- **Programmation asynchrone (`asynchrone` / `attendre`)** :
  ```hexal
  asynchrone fonction calculer(n: entier) -> entier
      retourner n * n
  fin
  variable t = calculer(12)
  afficher("Résultat :", attendre t)
  ```
- **Interfaces graphiques Qt 6** : consultez le [Guide Qt Widgets](../graphique/guide-qt-widgets.md), le [Guide Qt Quick / QML](../graphique/guide-qt-quick.md) et le [Guide Thèmes & Animations](../graphique/guide-animations-themes.md).
- **Débogage pas à pas dans VS Code** : posez un point d'arrêt et appuyez sur `F5` (serveur DAP `hexal dap`). Consultez le [Guide Débogueur & Packaging](../outils/guide-debogueur-packaging.md).
- **Cross-cibles** :
  ```powershell
  hexal compiler app.hex --cible windows-x64 -o app.exe
  hexal compiler app.hex --cible linux-x64   -o app.elf
  hexal compiler app.hex --cible macos-x64   -o app.macho
  ```
