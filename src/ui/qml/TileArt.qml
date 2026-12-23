// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick

// The picture on a menu tile, framed: it first fills the window the way a crop would, then `zoom` (1 to 4) magnifies it and `panX`/`panY` (-1 to 1)
// slide it within what spills over the edges. The tile and the editor draw it with this one item, so what the person lines up is what the tile shows.
Item {
    id: root
    property url source
    property double zoom: 1.0
    property double panX: 0.0
    property double panY: 0.0
    property bool fit: false              // a picture that is not a cover (an app icon): shown whole, centred
    readonly property bool ready: img.status === Image.Ready
    // how far the picture spills over each side (in pixels) at the current zoom
    readonly property real spillX: Math.max(0, (img.width - width) / 2)
    readonly property real spillY: Math.max(0, (img.height - height) / 2)
    clip: true

    Image {
        id: img
        source: root.source
        asynchronous: true; cache: false; smooth: true; mipmap: true
        sourceSize.width: 1200; sourceSize.height: 1200
        readonly property real base: implicitWidth > 0 && implicitHeight > 0
            ? (root.fit ? Math.min(root.width / implicitWidth, root.height / implicitHeight) : Math.max(root.width / implicitWidth, root.height / implicitHeight))
            : 1
        width: implicitWidth * base * (root.fit ? 1 : root.zoom)
        height: implicitHeight * base * (root.fit ? 1 : root.zoom)
        x: (root.width - width) / 2 - (root.fit ? 0 : root.panX) * root.spillX
        y: (root.height - height) / 2 - (root.fit ? 0 : root.panY) * root.spillY
    }
}
