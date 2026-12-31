pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    readonly property var names:Object.keys(win.albums).sort((a,b)=>a.localeCompare(b))
    id: pageRoot
    readonly property Design ui: Design { followZoom: pageRoot.visible }
    Empty {
        visible:pageRoot.names.length===0
        anchors.fill:parent
        symbol:"disc-album"
        heading:qsTr("No albums yet")
        explanation:qsTr("Select tracks in your library, then choose Create album.")
        action:qsTr("All tracks")
        onClicked:win.go("all")
    }
    GridView {
        id: albumsGrid
        anchors.fill:parent
        clip:true
        property int gap:ui.px(20+4*win.density)
        cellWidth:Math.floor(width/Math.max(2,Math.round(width/ui.px(234+30*win.density))))
        cellHeight:cellWidth+ui.px(60)
        model:pageRoot.names
        ScrollBar.vertical:ScrollBar{}
        delegate: Item {
            id: albumCard
            required property string modelData
            required property int index
            readonly property var entries:win.albums[modelData]||[]
            width:albumsGrid.cellWidth;height:albumsGrid.cellHeight
            ColumnLayout {
                anchors.left:parent.left;anchors.top:parent.top
                width:albumCard.width-albumsGrid.gap
                spacing:8
                Cover {
                    id:art
                    edge:Math.max(1,Math.round(albumCard.width-albumsGrid.gap))
                    meta:albumCard.entries.length?albumCard.entries[0].meta:null
                }
                Txt {
                    Layout.fillWidth:true
                    text:albumCard.modelData;font.pixelSize:ui.px(16);font.weight:Font.DemiBold
                }
                Txt {
                    Layout.fillWidth:true;color:ui.muted;font.pixelSize:ui.sm
                    text:qsTr("%Ln tracks","",albumCard.entries.length)+"  ·  "+ui.time(albumCard.entries.reduce((n,t)=>n+t.duration,0))
                }
            }
            Btn {
                objectName:"album"+albumCard.index
                anchors.fill:parent;anchors.rightMargin:albumsGrid.gap;anchors.bottomMargin:ui.px(12)
                hint:albumCard.modelData
                onClicked:win.openAlbum(albumCard.modelData)
            }
        }
    }
}
