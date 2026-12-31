import QtQuick

Item {
    id: art
    property var meta: null
    property bool station: false
    property int cover: meta ? meta.cover : 0
    property string custom: meta && meta.artwork ? meta.artwork : ""
    readonly property string filePart: custom && backend.status.storage
        ? "/" + encodeURIComponent(backend.status.storage + "/artwork/" + custom + ".jpg") : ""
    property int edge: 48
    property real rounding: Math.min(edge * 0.16, ui.panel)
    implicitWidth: edge
    implicitHeight: edge
    Image {
        anchors.fill: parent
        // Keep thumbnails in the same image cache entry while zooming.
        readonly property int raster: art.edge<=64 ? 128 : Math.min(art.edge*2, 620)
        sourceSize: Qt.size(raster,raster)
        source: art.station&&!art.meta?"qrc:/gen-tracks.svg":"image://cover/" + art.cover + "/" + Math.round(1000 * art.rounding / Math.max(art.edge,1)) + art.filePart
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: true
    }
}
