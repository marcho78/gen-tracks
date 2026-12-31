import QtQuick

Item {
    id: icon
    property string name: ""
    property color tint: ui.soft
    property bool solid: false
    property int edge: 18
    implicitWidth: edge
    implicitHeight: edge
    Image {
        anchors.fill: parent
        // Share the raster across zoom steps. Changing sourceSize reloads
        // the SVG synchronously, even if only the layout changed.
        readonly property int raster: icon.edge<=32 ? 72 : icon.edge<=64 ? 144 : icon.edge*3
        sourceSize: Qt.size(raster,raster)
        fillMode: Image.PreserveAspectFit
        source: icon.name.length ? "image://mark/" + icon.name + "/" + String(icon.tint).slice(-6) + (icon.solid ? "/fill" : "") : ""
        smooth: true
        mipmap: true
    }
}
