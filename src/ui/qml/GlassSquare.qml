// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick

// One square of glass, as the apps grid draws it: flat and dark with a soft edge on the dark look, the glass bubble on the light look.
Item {
    id: root
    property string look: Theme.light ? "light" : "dark"
    Item {
        visible: root.look === "dark"
        anchors.fill: parent
        Rectangle { y: 3; width: parent.width; height: parent.height; radius: width * 0.2; color: "#0d0e10"; opacity: 0.7 }   // its soft shadow
        Rectangle {
            anchors.fill: parent; radius: width * 0.2
            gradient: Gradient { GradientStop { position: 0.0; color: "#26272b" } GradientStop { position: 1.0; color: "#1d1e22" } }
            border { width: 1.5; color: "#313238" }
            Rectangle { anchors.fill: parent; anchors.margins: parent.width * 0.05; radius: parent.radius * 0.8; color: "transparent"; border { width: 1; color: "#2b2c31" } }
        }
    }
    Rectangle { visible: root.look === "light"; y: 4; width: parent.width; height: parent.height; radius: width * 0.2; color: "#26202428" }   // a soft shadow under the glass
    Image {
        anchors.fill: parent
        visible: root.look === "light"
        source: "qrc:/images/app-tile.png"
        sourceSize.width: parent.width * 2; sourceSize.height: parent.height * 2
        smooth: true; mipmap: true
    }
}
