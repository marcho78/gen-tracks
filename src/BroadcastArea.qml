pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Modal {
    id:dialog
    objectName:"broadcastArea"
    required property var feed
    property point start:Qt.point(0,0)
    property point end:Qt.point(0,0)
    readonly property real ratio:feed.screenWidth/Math.max(1,feed.screenHeight)
    readonly property rect region:Qt.rect(Math.min(start.x,end.x),Math.min(start.y,end.y),
        Math.abs(end.x-start.x),Math.abs(end.y-start.y))
    readonly property int pixelsWide:Math.floor((region.x+region.width)*feed.screenWidth)-Math.ceil(region.x*feed.screenWidth)
    readonly property int pixelsHigh:Math.floor((region.y+region.height)*feed.screenHeight)-Math.ceil(region.y*feed.screenHeight)
    heading:qsTr("Draw the broadcast area")
    confirmText:qsTr("Use area")
    targetWidth:Math.min(win.width-32,ui.px(1260))
    canAccept:feed.hasScreen&&pixelsWide>=16&&pixelsHigh>=16&&!feed.onAir
    function select(){
        const r=feed.crop
        start=Qt.point(r.x,r.y)
        end=Qt.point(r.x+r.width,r.y+r.height)
        feed.previewArea(true)
        open()
    }
    onAccepted:if(feed.setCrop(region))close()
    onClosed:{
        feed.previewArea(false)
        if(feed.mode==="area"&&!feed.ready&&feed.sharing)feed.release()
    }
    Connections {
        target:dialog.feed
        function onChanged(){if(dialog.visible&&!dialog.feed.hasScreen)dialog.close()}
    }
    RowLayout {
        id:instructions
        Layout.fillWidth:true
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap
            color:ui.soft
            text:qsTr("Drag across the preview. Only pixels inside your selection will be sent.")
        }
        Txt {
            color:dialog.canAccept?ui.active:ui.muted
            text:Math.max(0,dialog.pixelsWide)+" × "+Math.max(0,dialog.pixelsHigh)
            font.family:"Adwaita Mono"
        }
    }
    Item {
        Layout.fillWidth:true
        Layout.preferredHeight:Math.min(Math.max(1,dialog.maxBodyHeight-instructions.implicitHeight-dialog.gap),
                                        width/Math.max(.01,dialog.ratio))
        LayoutMirroring.enabled:false;LayoutMirroring.childrenInherit:true
        Item {
            id:screen
            anchors.centerIn:parent
            height:parent.height;width:height*dialog.ratio
            Item {anchors.fill:parent;Component.onCompleted:dialog.feed.display(this,true)}
            Rectangle {width:parent.width;height:box.y;color:"#9c03040c"}
            Rectangle {width:box.x;y:box.y;height:box.height;color:"#9c03040c"}
            Rectangle {x:box.x+box.width;width:parent.width-x;y:box.y;height:box.height;color:"#9c03040c"}
            Rectangle {y:box.y+box.height;height:parent.height-y;width:parent.width;color:"#9c03040c"}
            Rectangle {
                id:box
                x:dialog.region.x*screen.width;y:dialog.region.y*screen.height
                width:dialog.region.width*screen.width;height:dialog.region.height*screen.height
                color:"transparent"
                border.width:2;border.color:dialog.canAccept?"#87ffdd":"#ffffff"
            }
            MouseArea {
                objectName:"areaSelection"
                anchors.fill:parent;preventStealing:true
                cursorShape:Qt.CrossCursor
                function pointFor(e){return Qt.point(Math.min(1,Math.max(0,e.x/width)),Math.min(1,Math.max(0,e.y/height)))}
                onPressed:e=>{dialog.start=pointFor(e);dialog.end=dialog.start}
                onPositionChanged:e=>{if(pressed)dialog.end=pointFor(e)}
                onReleased:e=>dialog.end=pointFor(e)
            }
        }
    }
}
