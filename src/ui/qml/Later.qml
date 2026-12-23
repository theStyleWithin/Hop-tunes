// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick

// "Do this a moment from now, once": a one-shot timer that belongs to the item it is declared in. Unlike Qt.callLater, the call can never
// arrive after the item (and what it points at) has gone: the timer goes with it. Asking again before it fires replaces the pending call.
Timer {
    id: t
    property var action: null
    interval: 0; repeat: false
    function run(fn) { action = fn; restart() }
    onTriggered: { const a = action; action = null; if (a) a() }
}
