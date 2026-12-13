# Guide graphique — Qt Quick / QML (HEXAL 2.0.0)

En complément de Qt Widgets, HEXAL 2.0.0 intègre **Qt Quick / QML** (Qt 6 Declarative) pour créer des interfaces fluides, modernes, adaptatives et animées, tout en gardant **toute la logique métier en HEXAL**.

---

## 1. Deux modes d'intégration

### Mode A — Fenêtre Qt Quick autonome (`interface.creer_vue_qml`)

Idéal pour des applications 100 % déclaratives ou interactives :

```hexal
importer interface

variable qml = """
import QtQuick

Rectangle {
    width: 640; height: 360; color: "#141824"
    property int score: 0
    function ajouter(n) { score += n; return score }

    Column {
        anchors.centerIn: parent; spacing: 16
        Text { text: "Score : " + score; color: "#e6edf7"; font.pixelSize: 28; font.bold: true }
        Rectangle {
            width: 200; height: 48; radius: 10; color: "#4f7cff"
            Text { anchors.centerIn: parent; text: "+10 points"; color: "white"; font.bold: true }
            MouseArea { anchors.fill: parent; onClicked: hexal.emettre("clic_plus", 10) }
        }
    }
}
"""

variable vue = interface.creer_vue_qml(
    source = qml,
    titre = "HEXAL Qt Quick",
    largeur = 640,
    hauteur = 360
)

vue.connecter_signal("clic_plus", fonction(points)
    variable total = vue.appeler_qml("ajouter", points)
    afficher("Nouveau score :", total)
fin)

interface.lancer()
```

`source` accepte aussi bien un **chemin vers un fichier `.qml`** (ex. `"ressources/styles/vue.qml"`) qu'une **chaîne QML en ligne**.

### Mode B — Composant Qt Quick embarqué dans une fenêtre Qt Widgets (`interface.widget_qml`)

Vous pouvez intégrer une bannière animée ou un tableau de bord QML directement à l'intérieur d'un layout Qt Widgets (voir `applications/hexal_dashboard/src/principal.hex`) :

```hexal
variable banniere = interface.widget_qml(
    source = "ressources/styles/banniere.qml",
    largeur = 880,
    hauteur = 110
)
fenetre.ajouter(banniere)
```

---

## 2. Communication bidirectionnelle (`HexalQmlBridge`)

Chaque vue ou widget QML reçoit automatiquement un objet de contexte global **`hexal`** côté QML :

### Depuis HEXAL vers QML
- `vue.definir_propriete(nom, valeur)` : met à jour la propriété sur l'objet racine QML **et** dans le pont `hexal` (entiers, décimaux, booléens, textes, listes, dictionnaires convertis automatiquement en `QVariant`).
- `vue.obtenir_propriete(nom)` : lit une propriété de l'objet racine QML ou du pont `hexal`.
- `vue.appeler_qml(methode, [arg1], [arg2])` : appelle une fonction JavaScript définie sur l'objet racine QML et récupère sa valeur de retour convertie en valeur HEXAL.
- `vue.est_pret()` : renvoie `vrai` si la scène QML est chargée sans erreur.

### Depuis QML vers HEXAL
- Côté QML, émettez un signal nommé avec une charge utile optionnelle :
  ```qml
  hexal.emettre("changement_filtre", "mensuel")
  ```
- Côté HEXAL, abonnez un callback :
  ```hexal
  vue.connecter_signal("changement_filtre", fonction(valeur)
      afficher("Filtre sélectionné :", valeur)
  fin)
  ```
- Côté QML, vous pouvez également lire ou modifier une donnée partagée via `hexal.obtenir("cle")` et `hexal.definir("cle", valeur)`.

---

## 3. Modèle de projet Qt Quick

Générez instantanément un projet Qt Quick structuré avec :

```powershell
hexal nouveau MonAppQuick --modele quick
cd MonAppQuick
hexal src\principal.hex
```

Voir aussi le tutoriel exécutable `exemples/tutoriels/21_qt_quick_qml.hex` et l'application hybride `applications/hexal_dashboard/`.
