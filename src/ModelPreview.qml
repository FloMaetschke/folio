import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick3D
import QtQuick3D.Helpers
import Folio

// A glTF or GLB model to turn around: drag to orbit, scroll to zoom,
// double-click to frame it again. The file is read off the UI thread; while
// it is, a spinner and a bar show how far it has come. Stepping on to
// another file drops the read at once, and a new one starts only once the
// cursor rests. The "i" in the corner shows what the file says about itself.
// Loaded by URL only when a model is shown, as Qt Quick 3D is an optional
// module.
Item {
    id: root

    property url source
    // The size line under the model; the small preview beside the list
    // leaves it to the facts below.
    property bool showSize: true
    // The file's details over the model, from the start or after a click on "i".
    property bool showInfo: true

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
        onDoubleTapped: root.frame()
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
        visible: root.showSize && root.ready
        text: root.number(root.size.x) + " × " + root.number(root.size.y) + " × " + root.number(root.size.z) + " m"
        color: theme.secondaryForeground
        size: 12
    }

    // What the file says about itself and what's in it, over the top left.
    Rectangle {
        id: infoBox
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.margins: 12
        visible: root.ready && root.showInfo && loader.info.length > 0
        width: Math.min(infoGrid.implicitWidth + 24, root.width - 24)
        height: Math.min(infoGrid.implicitHeight + 20, root.height - 24)
        radius: theme.radius > 0 ? 6 : 0
        color: Qt.alpha(theme.background, 0.82)
        border.width: 1
        border.color: Qt.alpha(theme.foreground, 0.12)
        clip: true
        GridLayout {
            id: infoGrid
            x: 12
            y: 10
            width: Math.min(implicitWidth, root.width - 48)
            columns: 2
            columnSpacing: 12
            rowSpacing: 3
            Repeater {
                model: loader.info
                delegate: FolioText {
                    required property var modelData
                    required property int index
                    Layout.row: index
                    Layout.column: 0
                    text: root.label(modelData.label)
                    color: theme.secondaryForeground
                    size: 11
                }
            }
            Repeater {
                model: loader.info
                delegate: FolioText {
                    required property var modelData
                    required property int index
                    Layout.row: index
                    Layout.column: 1
                    Layout.maximumWidth: Math.max(80, root.width * 0.45)
                    text: modelData.text
                    color: theme.foreground
                    size: 11
                    elide: Text.ElideRight
                }
            }
        }
    }

    // Shows or hides the details.
    AbstractButton {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 12
        visible: root.ready && loader.info.length > 0
        width: 26
        height: 26
        onClicked: root.showInfo = !root.showInfo
        background: Rectangle {
            radius: 13
            color: Qt.alpha(theme.foreground, parent.hovered || root.showInfo ? 0.16 : 0.08)
        }
        contentItem: FolioText {
            text: "i"
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            color: theme.foreground
            font.weight: Font.DemiBold
            size: 12
        }
        ToolTip.visible: hovered
        ToolTip.text: root.showInfo ? qsTr("Hide details") : qsTr("Show details")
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
