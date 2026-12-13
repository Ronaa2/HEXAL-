import QtQuick

Rectangle {
    width: 680
    height: 76
    radius: 12
    gradient: Gradient {
        orientation: Gradient.Horizontal
        GradientStop { position: 0.0; color: "#2563eb" }
        GradientStop { position: 1.0; color: "#7c3aed" }
    }
    property string statut: "Système opérationnel · HEXAL 2.0 Qt Quick"
    property int actualisations: 1

    Row {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 16

        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text {
                text: "HEXAL Analytics Studio"
                color: "#ffffff"
                font.pixelSize: 18
                font.bold: true
            }
            Text {
                text: statut + " (cycle #" + actualisations + ")"
                color: "#dbeafe"
                font.pixelSize: 12
            }
        }

        Item { width: 40; height: 1 }

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 148
            height: 36
            radius: 8
            color: "#ffffff"
            Text {
                anchors.centerIn: parent
                text: "Actualiser (QML)"
                color: "#1e3a8a"
                font.bold: true
                font.pixelSize: 12
            }
            MouseArea {
                anchors.fill: parent
                onClicked: hexal.emettre("actualiser_depuis_qml", actualisations + 1)
            }
        }
    }
}
