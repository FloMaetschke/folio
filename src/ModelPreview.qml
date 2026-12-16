import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import QtQuick3D.AssetUtils

// A glTF or GLB model to turn around: drag to orbit, scroll to zoom,
// double-click to frame it again. Its size shows underneath. Loaded by URL
// only when a model is shown, as Qt Quick 3D is an optional module.
Item {
    id: root

    property url source
    // The size line under the model; the small preview beside the list
    // leaves it to the facts below.
    property bool showSize: true
    readonly property bool failed: loader.status === RuntimeLoader.Error
    readonly property bool ready: loader.status === RuntimeLoader.Success
    // The model's extent in the scene, from its parts once their geometry
    // is in (the loader's own bounds stay empty).
    property bool framed: false
    property vector3d low: Qt.vector3d(0, 0, 0)
    property vector3d high: Qt.vector3d(0, 0, 0)
    readonly property vector3d size: framed ? high.minus(low) : Qt.vector3d(0, 0, 0)

    function number(v) { return v >= 10 ? v.toFixed(1) : v >= 1 ? v.toFixed(2) : v.toFixed(3) }

    function parts(node, found) {
        for (let i = 0; i < node.children.length; ++i) {
            const child = node.children[i]
            if (child.bounds !== undefined && child.mapPositionToScene !== undefined)
                found.push(child)
            parts(child, found)
        }
        return found
    }
    function measure() {
        let lo = null
        let hi = null
        for (const part of parts(loader, [])) {
            const a = part.bounds.minimum
            const b = part.bounds.maximum
            if (a.x === 0 && a.y === 0 && a.z === 0 && b.x === 0 && b.y === 0 && b.z === 0)
                continue
            for (const x of [a.x, b.x]) for (const y of [a.y, b.y]) for (const z of [a.z, b.z]) {
                const p = part.mapPositionToScene(Qt.vector3d(x, y, z))
                lo = lo ? Qt.vector3d(Math.min(lo.x, p.x), Math.min(lo.y, p.y), Math.min(lo.z, p.z)) : p
                hi = hi ? Qt.vector3d(Math.max(hi.x, p.x), Math.max(hi.y, p.y), Math.max(hi.z, p.z)) : p
            }
        }
        if (!lo)
            return false
        low = lo
        high = hi
        return true
    }

    // Scans and generated meshes often face some triangles inward; both
    // sides drawn, they read whole.
    function showBothSides() {
        for (const part of parts(loader, [])) {
            if (!part.materials)
                continue
            for (let i = 0; i < part.materials.length; ++i)
                if (part.materials[i] && part.materials[i].cullMode !== undefined)
                    part.materials[i].cullMode = Material.NoCulling
        }
    }

    // Puts the whole model in view from a little above and to the side.
    function frame() {
        if (!framed)
            return
        const radius = Math.max(high.minus(low).length() / 2, 0.0001)
        origin.position = low.plus(high).times(0.5)
        origin.eulerRotation = Qt.vector3d(-20, 30, 0)
        const distance = radius / Math.sin(camera.fieldOfView * Math.PI / 360) * 0.9
        camera.position = Qt.vector3d(0, 0, distance)
        camera.clipNear = distance / 1000
        camera.clipFar = distance * 100
    }
    // The parts' geometry arrives a frame or two after loading.
    Timer {
        id: measuring
        interval: 50
        repeat: true
        property int tries: 0
        onTriggered: {
            if (root.measure()) {
                stop()
                root.showBothSides()
                root.framed = true
                root.frame()
            } else if (++tries > 100) {
                stop()
            }
        }
    }
    function start() {
        framed = false
        measuring.tries = 0
        if (loader.status === RuntimeLoader.Success)
            measuring.restart()
        else
            measuring.stop()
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

        RuntimeLoader {
            id: loader
            source: root.source
            onStatusChanged: root.start()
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

    FolioText {
        id: sizeLine
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        visible: root.showSize && root.framed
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
