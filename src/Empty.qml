import QtQuick

Item {
    id: blank
    property string symbol: "music-2"
    property string heading: ""
    property string explanation: ""
    property string action: ""
    signal clicked()
    Column {
        id:message
        anchors.centerIn: parent
        spacing: ui.px(9)
        width: Math.max(0,Math.min(blank.width-20,450))
        // Reserve the action first. Keep the description's wrapping width
        // stable even while it is hidden so resizing cannot toggle it in a loop.
        readonly property real requiredHeight:title.height+(button.visible?button.height+spacing:0)
        Rectangle {
            visible: blank.height>=message.requiredHeight+height+message.spacing+
                     (detail.visible?detail.height+message.spacing:0)
            anchors.horizontalCenter: parent.horizontalCenter
            implicitWidth: ui.px(56); implicitHeight: width; radius: width/2
            color: ui.selected
            Glyph { anchors.centerIn: parent; name: blank.symbol; edge: ui.px(24); tint: ui.active }
        }
        Txt {
            id:title
            width:parent.width; horizontalAlignment:Text.AlignHCenter
            font.pixelSize:ui.px(18);font.weight:Font.DemiBold
            text:blank.heading
        }
        Txt {
            id:detail
            visible:!!text && blank.height>=message.requiredHeight+height+message.spacing
            width:parent.width; horizontalAlignment:Text.AlignHCenter
            wrapMode: Text.Wrap
            color:ui.muted; text:blank.explanation
        }
        Btn {
            id:button
            objectName:"emptyAction"
            anchors.horizontalCenter: parent.horizontalCenter
            width:Math.min(parent.width,implicitWidth)
            visible:!!text && blank.height>=title.height+height+message.spacing
            text:blank.action; kind:"outline";onClicked:blank.clicked()
        }
    }
}
