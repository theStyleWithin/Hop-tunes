import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A program the person just picked was refused only because it is not marked as a program yet (a browser download has no "run" permission).
// The button is the person's yes: nothing is changed before it, and it changes only that one file (hop.makeRunnable).
Rectangle {
    id: offer
    objectName: "runnableOffer"
    property string result: ""
    visible: hop.notRunnableName !== "" || result !== ""
    implicitHeight: col.implicitHeight + 20
    radius: 10; color: Theme.panel; border { width: 1; color: Theme.border }
    Connections { target: hop; function onNotRunnableChanged() { if (hop.notRunnableName !== "") offer.result = "" } }
    ColumnLayout {
        id: col
        anchors { fill: parent; margins: 10 }
        spacing: 8
        Label {
            objectName: "runnableText"
            visible: hop.notRunnableName !== ""
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            text: "“" + hop.notRunnableName + "” is a program, but it is not marked as one yet (files from a browser usually are not). mark it as a program? that lets only you run that one file, and nothing else is changed."
            color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(14) }
        }
        Flow {
            visible: hop.notRunnableName !== ""
            Layout.fillWidth: true; spacing: 10
            PlainButton { objectName: "runnableMark"; text: "mark it as a program"; implicitHeight: 36; onClicked: offer.result = hop.makeRunnable() }
            PlainButton { objectName: "runnableNo"; text: "not now"; implicitHeight: 36; onClicked: { hop.dismissRunnable(); offer.result = "" } }
        }
        Label {
            objectName: "runnableResult"
            visible: offer.result !== ""
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            text: offer.result
            color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) }
            MouseArea { anchors.fill: parent; onClicked: offer.result = "" }
        }
    }
}
