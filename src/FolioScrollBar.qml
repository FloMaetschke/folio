import QtQuick
import QtQuick.Controls

// A scroll bar that always shows while there is something to scroll.
ScrollBar {
    id: bar
    padding: 3
    // With nothing to scroll it isn't there at all, so it doesn't catch
    // presses meant for what's under it.
    visible: size < 1
    contentItem: Rectangle {
        implicitWidth: 8
        implicitHeight: 8
        radius: Math.min(4, theme.radius)
        color: Qt.alpha(theme.foreground, bar.pressed ? 0.6 : (bar.active || bar.hovered ? 0.45 : 0.28))
        visible: bar.size < 1
    }
    background: null
    // Material fades the bar in and out of its active state; drop that.
    transitions: []
}
