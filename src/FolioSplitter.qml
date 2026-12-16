import QtQuick

// The line between two parts of the window, dragged to make one of them
// wider or narrower; a double-click puts it back. One pixel wide in the
// layout, it takes the mouse a few pixels either side of the line.
Item {
    id: handle
    // The width it sets, and which way dragging grows it: 1 for the part
    // left of the line, -1 for the part right of it.
    property real value
    property real minimum: 120
    property real maximum: 800
    property int direction: 1
    signal moved(real value)
    signal reset()

    implicitWidth: 1
    z: 10

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        width: area.pressed || area.containsMouse ? 2 : 1
        height: parent.height
        color: Qt.alpha(theme.foreground, area.pressed ? 0.45 : area.containsMouse ? 0.3 : 0.12)
    }
    MouseArea {
        id: area
        anchors.fill: parent
        anchors.leftMargin: -4
        anchors.rightMargin: -4
        hoverEnabled: true
        cursorShape: Qt.SplitHCursor
        preventStealing: true
        property real startX: 0
        property real startValue: 0
        onPressed: (mouse) => {
            startX = mapToItem(null, mouse.x, 0).x
            startValue = handle.value
        }
        onPositionChanged: (mouse) => {
            if (!pressed)
                return
            const moved = startValue + handle.direction * (mapToItem(null, mouse.x, 0).x - startX)
            handle.moved(Math.round(Math.max(handle.minimum, Math.min(handle.maximum, moved))))
        }
        onDoubleClicked: handle.reset()
    }
}
