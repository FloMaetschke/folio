import QtQuick
import QtQuick.Controls

// A thin scroll bar that always shows while there is something to scroll.
ScrollBar {
    id: bar
    padding: 2
    contentItem: Rectangle {
        implicitWidth: 4
        implicitHeight: 4
        radius: Math.min(2, theme.radius)
        color: Qt.alpha(theme.foreground, bar.pressed ? 0.6 : (bar.active || bar.hovered ? 0.45 : 0.28))
        visible: bar.size < 1
    }
    background: null
    // Material fades the bar in and out of its active state; drop that.
    transitions: []
}
