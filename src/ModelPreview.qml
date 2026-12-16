import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import QtQuick3D
import QtQuick3D.Helpers
import Folio

// A glTF or GLB model to turn around: drag to orbit, scroll to zoom,
// double-click for the whole screen and back. The file is read off the UI thread; while
// it is, a spinner and a bar show how far it has come. Stepping on to
// another file drops the read at once, and a new one starts only once the
// cursor rests. What the file says about itself is in details, for the
// facts beside it.
// Loaded by URL only when a model is shown, as Qt Quick 3D is an optional
// module.
Item {
    id: root

    property url source
    // The size line under the model; the small preview beside the list
    // leaves it to the facts below.
    property bool showSize: true
    // What the file says about itself and what's in it, as label and value
    // in turn, for the facts under the preview.
    readonly property var details: {
        translator.language
        if (!ready)
            return []
        const rows = [qsTr("Size"), sizeLine.text]
        for (const row of loader.info)
            rows.push(label(row.label), row.text)
        return rows
    }

    readonly property bool loading: loader.status === ModelLoader.Loading
    readonly property bool failed: loader.status === ModelLoader.Error
    readonly property bool ready: loader.status === ModelLoader.Ready
    readonly property vector3d size: ready ? loader.maximum.minus(loader.minimum) : Qt.vector3d(0, 0, 0)

    function number(v) { return v >= 10 ? v.toFixed(1) : v >= 1 ? v.toFixed(2) : v.toFixed(3) }
    function label(text) {
        switch (text) {
        case "Made with": return qsTr("Made with")
        case "Copyright": return qsTr("Copyright")
        case "Extensions": return qsTr("Extensions")
        case "Vertices": return qsTr("Vertices")
        case "Triangles": return qsTr("Triangles")
        case "Meshes": return qsTr("Meshes")
        case "Materials": return qsTr("Materials")
        case "Textures": return qsTr("Textures")
        case "Animations": return qsTr("Animations")
        case "Skins": return qsTr("Skins")
        default: return text
        }
    }

    // Puts the whole model in view from a little above and to the side.
    function frame() {
        if (loader.status !== ModelLoader.Ready)
            return
        const low = loader.minimum
        const high = loader.maximum
        const radius = Math.max(high.minus(low).length() / 2, 0.0001)
        origin.position = low.plus(high).times(0.5)
        origin.eulerRotation = Qt.vector3d(-20, 30, 0)
        const distance = radius / Math.sin(camera.fieldOfView * Math.PI / 360) * 0.9
        camera.position = Qt.vector3d(0, 0, distance)
        camera.clipNear = distance / 1000
        camera.clipFar = distance * 100
    }

    // Quick steps through a folder only pass over a model: the read starts
    // once the source has stayed put for a moment, and a change drops the
    // one under way right away.
    onSourceChanged: {
        loader.source = ""
        settle.restart()
    }
    Timer {
        id: settle
        interval: 150
        onTriggered: loader.source = root.source
    }
    Component.onCompleted: settle.restart()

    ModelLoader {
        id: loader
        holder: parts
        onStatusChanged: if (status === ModelLoader.Ready) root.frame()
    }

    // Everything shown, moved over the whole window, and the window made
    // full screen, by a double click; another one (or Escape) puts it back.
    property bool full: false
    property int windowedVisibility: Window.Windowed
    onFullChanged: {
        const window = root.Window.window
        if (!window)
            return
        if (full) {
            windowedVisibility = window.visibility
            window.visibility = Window.FullScreen
        } else if (window.visibility === Window.FullScreen) {
            window.visibility = windowedVisibility
        }
    }
    Component.onDestruction: full = false
    Shortcut {
        enabled: root.full
        sequence: "Escape"
        onActivated: root.full = false
    }

    Rectangle {
        id: stage
        parent: root.full && root.Window.window ? root.Window.window.contentItem : root
        anchors.fill: parent
        z: root.full ? 1000 : 0
        color: root.full ? theme.background : "transparent"

        // Full screen, nothing reaches the files under it: presses, the
        // wheel and hovering all stop here. Dragging and the wheel over the
        // model are still taken by the camera above this; a double click
        // here goes back.
        MouseArea {
            anchors.fill: parent
            enabled: root.full
            acceptedButtons: Qt.AllButtons
            hoverEnabled: true
            preventStealing: false
            onWheel: wheel => wheel.accepted = true
            onDoubleClicked: root.full = false
        }

        View3D {
            id: view
            anchors.fill: parent
            anchors.bottomMargin: sizeLine.visible ? sizeLine.height + 8 : 0
            environment: SceneEnvironment {
                backgroundMode: SceneEnvironment.Transparent
                antialiasingMode: SceneEnvironment.MSAA
                antialiasingQuality: SceneEnvironment.High
                // Soft light from all around, so materials read as they would
                // in an engine, plus one light for shape.
                lightProbe: Texture { textureData: ProceduralSkyTextureData { } }
                probeExposure: 1.3
            }

            Node {
                id: origin
                PerspectiveCamera {
                    id: camera
                    fieldOfView: 40
                }
            }

            DirectionalLight {
                eulerRotation: Qt.vector3d(-40, -35, 0)
                brightness: 1.2
            }

            Node { id: parts }
            Repeater3D {
                model: loader.parts
                delegate: Model {
                    required property var modelData
                    geometry: modelData.geometry
                    Texture {
                        id: colorMap
                        textureData: modelData.texture
                    }
                    materials: PrincipledMaterial {
                        baseColor: modelData.color
                        baseColorMap: modelData.texture ? colorMap : null
                        metalness: modelData.metalness
                        roughness: modelData.roughness
                        alphaMode: modelData.color.a < 1 ? PrincipledMaterial.Blend : PrincipledMaterial.Opaque
                        // Scans and generated meshes often face some triangles
                        // inward; both sides drawn, they read whole.
                        cullMode: Material.NoCulling
                    }
                }
            }
        }

        OrbitCameraController {
            anchors.fill: view
            origin: origin
            camera: camera
            // Panning would lose the model; orbit and zoom are enough to look.
            panEnabled: false
        }

        TapHandler {
            onDoubleTapped: root.full = !root.full
        }

        // Reading: a spinner, and a bar once there's something to measure.
        ColumnLayout {
            anchors.centerIn: parent
            visible: root.loading
            spacing: 12
            BusyIndicator {
                Layout.alignment: Qt.AlignHCenter
                running: root.loading
            }
            ProgressBar {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: Math.min(240, root.width - 48)
                from: 0
                to: 1
                value: loader.progress
                indeterminate: loader.progress <= 0
            }
        }

        FolioText {
            id: sizeLine
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            visible: (root.showSize || root.full) && root.ready
            text: root.number(root.size.x) + " × " + root.number(root.size.y) + " × " + root.number(root.size.z) + " m"
            color: theme.secondaryForeground
            size: 12
        }

        FolioText {
            anchors.centerIn: parent
            width: parent.width - 48
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            visible: root.failed
            text: qsTr("This model can't be shown.") + (loader.errorString ? "\n" + loader.errorString : "")
            color: theme.secondaryForeground
        }
    }
}
