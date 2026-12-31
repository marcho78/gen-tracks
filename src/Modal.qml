import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: dialog
    readonly property Design ui: Design { followZoom: dialog.visible }
    default property alias elements: contents.data
    property string heading: ""
    property Item titleAccessory:null
    property string confirmText: ""
    property string cancelText: qsTr("Cancel")
    property string extraText: ""
    property string extraIcon: ""
    property string confirmIcon: ""
    property bool danger: false
    property bool canAccept: true
    property bool protect: false
    property int targetWidth: ui.px(480)
    property int gap: ui.px(13)
    property int inset: win.compactHeight?ui.barHeight(14):ui.px(23)
    readonly property int footerGap:win.compactHeight?8:ui.px(16)
    // Size previews against the window limit, independent of their own implicit height.
    readonly property int frameHeight:titleBar.implicitHeight+(footer.visible?footer.implicitHeight+footerGap:0)+2*inset+10
    readonly property int maxBodyHeight:Math.max(1,win.height-(win.compactHeight?20:40)-frameHeight)
    signal accepted()
    signal extra()
    signal dismiss()
    padding: 0
    width: Math.min(win.width-32,targetWidth)
    height: frameHeight+Math.min(maxBodyHeight,contents.implicitHeight)
    anchors.centerIn: Overlay.overlay
    parent: Overlay.overlay
    modal: true
    dim: true
    focus: true
    closePolicy: protect ? Popup.NoAutoClose : Popup.CloseOnEscape
    function requestClose() { if (protect) dismiss(); else close() }
    onAboutToShow: { win.dialogDepth++; viewport.contentY=0 }
    onClosed: win.dialogDepth = Math.max(0,win.dialogDepth-1)
    Overlay.modal: Rectangle { color: ui.light ? "#68202238" : "#a004050b" }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: ui.ms(125) }
        NumberAnimation { property: "scale"; from: 0.984; to: 1; duration: ui.ms(125); easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: ui.ms(80) } }
    background: Rectangle { color: ui.modal; border.color: ui.border; radius: ui.panel }
    contentItem: ColumnLayout {
        LayoutMirroring.enabled: win.rtl
        LayoutMirroring.childrenInherit: true
        spacing: 0
        Keys.onEscapePressed: dialog.requestClose()
        RowLayout {
            id: titleBar
            Layout.fillWidth: true
            Layout.leftMargin: dialog.inset
            Layout.rightMargin: dialog.inset-6
            Layout.topMargin: dialog.inset-5
            Layout.bottomMargin: win.compactHeight?6:12
            Txt {
                text: dialog.heading
                font.pixelSize: ui.px(21)
                font.weight: Font.Bold
                Layout.fillWidth: true
            }
            LayoutItemProxy {
                target:dialog.titleAccessory
                visible:!!target
                Layout.fillWidth:true
                Layout.maximumWidth:dialog.width*0.58
            }
            Btn { symbol: "x"; hint: qsTr("Close"); onClicked: dialog.requestClose() }
        }
        Flickable {
            id: viewport
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: width
            contentHeight: contents.implicitHeight + 2
            ScrollBar.vertical: ScrollBar { width:6;policy:viewport.contentHeight>viewport.height?ScrollBar.AlwaysOn:ScrollBar.AlwaysOff }
            ColumnLayout {
                id: contents
                x: dialog.inset
                width: viewport.width-2*dialog.inset
                spacing: dialog.gap
            }
        }
        RowLayout {
            id: footer
            Layout.fillWidth: true
            Layout.leftMargin: dialog.inset
            Layout.rightMargin: dialog.inset
            Layout.topMargin: visible ? dialog.footerGap : 0
            Layout.bottomMargin: dialog.inset
            spacing: 8
            visible: !!dialog.confirmText || !!dialog.extraText
            Btn {
                visible: !!dialog.extraText
                objectName:dialog.objectName+"Extra"
                symbol: dialog.extraIcon
                text: dialog.extraText
                onClicked: dialog.extra()
                Layout.maximumWidth: dialog.width*0.36
            }
            Item { Layout.fillWidth: true }
            Btn {
                text: dialog.cancelText; visible: !!text
                onClicked: dialog.requestClose()
                Layout.maximumWidth: dialog.width*0.32
            }
            Btn {
                objectName: dialog.objectName+"Accept"
                symbol: dialog.confirmIcon
                text: dialog.confirmText
                visible: !!text
                enabled: dialog.canAccept
                kind: dialog.danger ? "danger" : "primary"
                onClicked: dialog.accepted()
                Layout.maximumWidth: dialog.width*0.5
            }
        }
    }
}
