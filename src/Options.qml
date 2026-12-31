pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: menu
    objectName: "options"
    property var choices: []
    property var choose: null
    property var pending: null
    property var parentItems: []
    property int parentIndex: -1
    readonly property bool inGroup: parentIndex>=0
    property Item anchorItem: null
    property real requestedWidth: 0
    property bool alignToEnd: false
    readonly property bool compact: win.compactHeight
    readonly property int rowHeight: ui.barHeight(compact?34:37)
    function showSubtitle(entry) {
        return !!entry.sub && !(compact && entry.summary!==undefined && !entry.disabled)
    }
    function heightFor(entry) {
        return entry.line ? (compact?7:11) : showSubtitle(entry) ? ui.px(compact?46:56) : rowHeight
    }
    parent: Overlay.overlay
    padding: 6
    modal: true
    dim: false
    focus: true
    closePolicy: inGroup ? Popup.CloseOnPressOutside : Popup.CloseOnEscape | Popup.CloseOnPressOutside
    // Qt's Material exit animation restores focus to the anchor after 220 ms.
    // Always finish that handoff before another dialog can take input.
    enter: Transition {
        NumberAnimation {property:"opacity";from:0;to:1;duration:ui.ms(90)}
    }
    exit: Transition {}
    onClosed: {
        anchorItem=null
        const run=pending
        pending=null
        if(run)run()
    }
    function show(anchor, entries, callback, desired, alignEnd) {
        pending=null
        anchorItem=anchor
        requestedWidth=(desired||ui.px(210))/ui.scale
        alignToEnd=!!alignEnd
        parentIndex=-1
        parentItems=[]
        choices=entries
        choose=callback
        place()
        open()
        list.currentIndex=Math.max(0,entries.findIndex(entry=>entry.selected))
        list.forceActiveFocus()
        reveal()
    }
    function reveal() {
        if(list.currentIndex>=0)list.positionViewAtIndex(list.currentIndex,ListView.Contain)
    }
    function place() {
        const anchor=anchorItem
        if(!anchor||!anchor.visible){close();return}
        const pt=anchor.mapToItem(Overlay.overlay,0,0)
        const margin=compact?8:12
        const gap=6
        const below=win.height-pt.y-anchor.height-gap-margin
        const above=pt.y-gap-margin
        const right=win.width-pt.x-anchor.width-gap-margin
        const left=pt.x-gap-margin
        const h=choices.reduce((sum,entry)=>sum+heightFor(entry),2*padding)
        width=Math.min(win.width-2*margin,Math.max(ui.px(requestedWidth),anchor.width))
        // A long grouped menu can use the full height. When neither side
        // fits at larger text sizes, center it instead of cropping the list.
        const root=inGroup?parentItems:choices
        const beside=h>Math.max(below,above)&&Math.max(left,right)>=width
        const tall=beside||(h>Math.max(below,above)&&root.some(e=>e.items))
        const limit=tall?win.height-2*margin:Math.max(above,below)
        height=Math.min(h,Math.max(rowHeight+2*padding,limit),ui.px(560),win.height-2*margin)
        if(tall&&!beside){
            x=Math.round((win.width-width)/2)
            y=Math.round((win.height-height)/2)
            return
        }
        const edge=beside?(right>=left?anchor.width+gap:-width-gap):((alignToEnd!==win.rtl)?anchor.width-width:0)
        const top=beside?pt.y+(anchor.height-height)/2:
            below<height&&above>below?pt.y-height-gap:pt.y+anchor.height+gap
        x=Math.max(margin,Math.min(win.width-width-margin,pt.x+edge))
        y=Math.max(margin,Math.min(win.height-height-margin,top))
    }
    function reflow() {
        if(!visible)return
        place()
        list.forceLayout()
        Qt.callLater(reveal)
    }
    Connections {
        target:win
        enabled:menu.visible
        function onWidthChanged(){menu.reflow()}
        function onHeightChanged(){menu.reflow()}
    }
    Connections {
        target:menu.anchorItem
        enabled:menu.visible
        function onXChanged(){Qt.callLater(menu.reflow)}
        function onYChanged(){Qt.callLater(menu.reflow)}
        function onWidthChanged(){Qt.callLater(menu.reflow)}
        function onHeightChanged(){Qt.callLater(menu.reflow)}
        function onVisibleChanged(){Qt.callLater(menu.reflow)}
    }
    function openGroup(index) {
        const entry=choices[index]
        if(!entry?.items||entry.disabled)return
        parentItems=choices
        parentIndex=index
        choices=[{back:true,label:entry.label,icon:win.rtl?"arrow-right":"arrow-left"},{line:true}].concat(entry.items)
        place()
        list.currentIndex=2
        list.positionViewAtBeginning()
        list.forceActiveFocus()
    }
    function back() {
        if(!inGroup){close();return}
        choices=parentItems
        list.currentIndex=parentIndex
        parentItems=[]
        parentIndex=-1
        place()
        reveal()
        list.forceActiveFocus()
    }
    function step(offset){
        if(!choices.length)return
        let next=list.currentIndex
        for(let n=0;n<choices.length;++n) {
            next=(next+offset+choices.length)%choices.length
            if(!choices[next].disabled&&!choices[next].line){
                list.currentIndex=next
                list.positionViewAtIndex(next,ListView.Contain)
                return
            }
        }
    }
    function pick(index) {
        let item=choices[index]
        if(!item||item.line||item.disabled) return
        if(item.back){back();return}
        if(item.items){openGroup(index);return}
        const fn=choose
        if(fn)pending=()=>fn(item.key,index)
        close()
    }
    background: Rectangle {
        radius: ui.panel
        color: ui.modal
        border.color: ui.border
    }
    contentItem: ListView {
        id: list
        clip: true
        LayoutMirroring.enabled: win.rtl
        LayoutMirroring.childrenInherit: true
        model: menu.choices
        Keys.onUpPressed: menu.step(-1)
        Keys.onDownPressed: menu.step(1)
        Keys.onLeftPressed: win.rtl?menu.openGroup(currentIndex):menu.back()
        Keys.onRightPressed: win.rtl?menu.back():menu.openGroup(currentIndex)
        Keys.onEscapePressed: menu.back()
        boundsBehavior: Flickable.StopAtBounds
        Keys.onReturnPressed: menu.pick(currentIndex)
        Keys.onEnterPressed: menu.pick(currentIndex)
        Keys.onSpacePressed: menu.pick(currentIndex)
        ScrollBar.vertical: ScrollBar { width:6;policy:list.contentHeight>list.height?ScrollBar.AlwaysOn:ScrollBar.AlwaysOff }
        delegate: AbstractButton {
            id: row
            required property var modelData
            required property int index
            objectName: modelData.back ? "menuBack" : "choice"+index
            width: list.width
            height: menu.heightFor(modelData)
            padding: 0
            enabled: !modelData.disabled && !modelData.line
            hoverEnabled: true
            opacity: modelData.disabled ? 0.4 : 1
            Accessible.name: modelData.label || ""
            Accessible.description: modelData.sub || ""
            ToolTip.visible: hovered && !!modelData.sub && (!menu.showSubtitle(modelData)||subtitle.truncated)
            ToolTip.text: modelData.sub || ""
            ToolTip.delay: 650
            onClicked: menu.pick(index)
            onHoveredChanged: if (hovered && !modelData.disabled && !modelData.line) list.currentIndex=index
            HoverHandler { cursorShape: row.modelData.disabled || row.modelData.line ? Qt.ArrowCursor : Qt.PointingHandCursor }
            background: Rectangle {
                radius: Math.min(4,ui.radius)
                color: !row.modelData.line && row.index===list.currentIndex ? ui.hover : "transparent"
                Divider { anchors.centerIn: parent; width: parent.width-14; visible: !!row.modelData.line }
            }
            contentItem: RowLayout {
                spacing: 10
                Item { implicitWidth: 1 }
                Glyph {
                    visible: !!row.modelData.icon
                    name: row.modelData.icon||""
                    tint: row.modelData.danger ? ui.danger : row.modelData.color||ui.soft
                    edge: ui.px(17)
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Txt {
                        Layout.fillWidth: true
                        text: row.modelData.label||""
                        color: row.modelData.danger ? ui.danger : row.modelData.selected || row.modelData.back ? ui.active : ui.ink
                        font.weight: row.modelData.selected || row.modelData.back ? Font.DemiBold : Font.Medium
                    }
                    Txt {
                        id:subtitle
                        Layout.fillWidth: true
                        text: row.modelData.sub||""
                        visible: menu.showSubtitle(row.modelData)
                        font.pixelSize: ui.sm; color: ui.muted
                    }
                }
                Txt {
                    visible:menu.compact&&!!text&&!menu.showSubtitle(row.modelData)
                    text:row.modelData.summary||""
                    color:ui.muted;font.pixelSize:ui.sm
                }
                Glyph { visible: !!row.modelData.items; name: win.rtl?"chevron-left":"chevron-right"; tint: ui.muted; edge: ui.px(16) }
                Glyph {
                    visible:!!row.modelData.selected||(menu.compact&&!!row.modelData.summary)
                    name:row.modelData.selected?"check":"";tint:ui.active;edge:ui.px(16)
                }
                Item { implicitWidth: 1 }
            }
        }
    }
}
