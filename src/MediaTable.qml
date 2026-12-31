pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: table
    readonly property alias trackView:rows
    required property var desk
    spacing:0
    readonly property bool all:collection.rows.length>0&&collection.rows.length===desk.selected.length
    readonly property var checked:new Set(desk.selected)
    readonly property bool assigning:desk.mediaKind==="speech"&&desk.scope==="active"
    Rectangle {
        id:badge
        parent:win.contentItem
        z:500
        property int voiceId:0
        visible:Drag.active
        Drag.keys:["gen-tracks-speech"]
        Drag.hotSpot.x:width/2;Drag.hotSpot.y:height/2
        color:ui.modal;border.color:ui.active;radius:ui.radius
        implicitWidth:ui.px(188);implicitHeight:ui.px(34)
        Txt {
            anchors.fill:parent;anchors.margins:ui.px(8)
            font.pixelSize:ui.sm;color:ui.active
            text:win.findTrack(badge.voiceId)?.meta.title||""
        }
    }
    readonly property real available:width/ui.px(100)*100
    readonly property var fields:[
        {key:"album",label:qsTr("Album"),size:130,min:1100},
        {key:"genre",label:qsTr("Genre"),size:112,min:816},
        {key:"playlist",label:qsTr("Playlists"),size:119,min:646},
        {key:"model",label:qsTr("Source"),size:96,min:710},
        {key:"format",label:qsTr("Format"),size:82,min:943},
        {key:"duration",label:qsTr("Length"),size:82,min:0},
        {key:"bytes",label:qsTr("Size"),size:94,min:0},
        {key:"added",label:qsTr("Added"),size:110,min:1280}
    ]
    // Replacing the array rebuilds the headers and every row's cells.
    // Only do that when a column actually appears or disappears.
    readonly property int breakpoint:{
        let limit=0
        for(const field of fields)if(field.min<=available)limit=Math.max(limit,field.min)
        return limit
    }
    readonly property var columns:fields.filter(field=>field.min<=breakpoint)
    function columnWidth(field){return ui.px(field.key==="playlist"&&available>=965?142:field.size)}
    function reset(){rows.positionViewAtBeginning()}
    function value(t,key){
        if(key==="playlist")return desk.names[t.id]||""
        if(key==="duration")return ui.time(t.duration)
        if(key==="bytes")return desk.size(t.bytes||0)
        if(key==="model")return t.source==="stem"?qsTr("Stem"):t.source==="edit"?qsTr("Edit"):ui.model(t.recipe.model)
        if(key==="format")return t.format
        if(key==="added")return new Date(t.added).toLocaleDateString(Qt.locale(),Locale.ShortFormat)
        return t.meta[key]
    }
    component Header:AbstractButton {
        id:head
        required property string fieldKey
        objectName:"mediaSort"+fieldKey
        readonly property bool active:table.desk.sortBy===fieldKey
        hoverEnabled:true
        Accessible.name:text
        padding:0
        Layout.fillHeight:true
        onClicked:table.desk.sort(fieldKey)
        Keys.onReturnPressed:click()
        HoverHandler{cursorShape:Qt.PointingHandCursor}
        contentItem:RowLayout{
            spacing:ui.px(5)
            Txt {
                text:head.text;font.weight:Font.DemiBold;font.pixelSize:ui.px(12)
                color:head.active?ui.active:head.hovered||head.visualFocus?ui.ink:ui.muted
                Layout.maximumWidth:Math.max(4,head.width-ui.px(head.active?22:9))
            }
            Glyph {
                visible:head.active
                name:table.desk.descending?"arrow-down":"arrow-up";tint:ui.active;edge:ui.px(13)
            }
            Item{Layout.fillWidth:true}
        }
    }
    Rectangle {
        Layout.fillWidth:true;implicitHeight:ui.px(40)
        color:ui.alpha(ui.ink,0.035);radius:ui.radius
        RowLayout {
            anchors.fill:parent;anchors.rightMargin:ui.px(6);spacing:0
            Btn {
                objectName:"mediaSelectAll"
                symbol:table.all?"square-check-big":table.desk.hasSelection?"minus":"square"
                hint:table.all?qsTr("Clear selection"):qsTr("Select all")
                active:table.desk.hasSelection
                enabled:collection.rows.length>0
                Layout.preferredWidth:ui.px(44);iconSize:ui.px(16)
                onClicked:if(table.all)collection.endSelection();else collection.selectAll()
            }
            Header {fieldKey:"title";text:qsTr("Title");Layout.fillWidth:true;Layout.leftMargin:ui.px(table.assigning?29:3)}
            Repeater {
                model:table.columns
                delegate:Header {
                    required property var modelData
                    fieldKey:modelData.key;text:modelData.label;Layout.preferredWidth:table.columnWidth(modelData)
                }
            }
            Btn {
                objectName:"mediaSort";symbol:"arrow-down-wide-narrow";hint:qsTr("Sort tracks");Layout.preferredWidth:ui.px(42)
                onClicked:{
                    const entries=[["added",qsTr("Added")],["title",qsTr("Title")],["artist",qsTr("Artist")],["album",qsTr("Album")],
                        ["genre",qsTr("Genre")],["playlist",qsTr("Playlists")],["model",qsTr("Source")],["format",qsTr("Format")],
                        ["duration",qsTr("Length")],["bytes",qsTr("Size")]]
                    options.show(this,entries.map(e=>({key:e[0],label:e[1],selected:table.desk.sortBy===e[0],
                        icon:table.desk.sortBy===e[0]?table.desk.descending?"arrow-down":"arrow-up":""})),
                        k=>table.desk.sort(k),ui.px(207),true)
                }
            }
        }
    }
    Item {
        Layout.fillWidth:true;Layout.fillHeight:true
        Empty {
            anchors.fill:parent
            visible:collection.rows.length===0
            symbol:win.tracks.length?"search":"files"
            heading:win.tracks.length?qsTr("No matches"):qsTr("Your tracks will appear here")
            explanation:win.tracks.length?qsTr("Try another filter or clear your search."):qsTr("Generate a track or drag audio files into this window.")
            action:win.tracks.length?qsTr("Clear filters"):qsTr("Import audio")
            onClicked:if(win.tracks.length){collection.reset();search.clear()}else backend.importFiles()
        }
        TrackListView {
            id:rows
            objectName:"mediaTable"
            anchors.fill:parent
            cacheBuffer:192
            entries:collection.stableRows
            ScrollBar.vertical:ScrollBar{width:6}
            delegate:Rectangle {
                id:line
                required property int index
                required property var modelData
                readonly property var track:win.trackMap[modelData.id]||modelData
                readonly property bool chosen:table.checked.has(track.id)
                readonly property bool current:player.idNow===track.id
                readonly property string issue:table.desk.issues[track.id]||""
                objectName:"mediaRow"+index
                width:rows.width;height:ui.px(62+6*win.density)
                color:chosen?ui.selected:hover.hovered?ui.hover:"transparent"
                HoverHandler{id:hover}
                MouseArea {
                    anchors.fill:parent
                    acceptedButtons:Qt.LeftButton|Qt.RightButton
                    onClicked:e=>{
                        if(e.button===Qt.RightButton)win.trackMenu(more,line.track)
                        else table.desk.choose(line.track.id,e.modifiers)
                    }
                    onDoubleClicked:e=>{if(e.button===Qt.LeftButton&&!line.track.meta.trashed)editor.show(line.track)}
                }
                RowLayout {
                    anchors.fill:parent;anchors.rightMargin:ui.px(6);spacing:0
                    Btn {
                        objectName:"mediaCheck"+line.index
                        Layout.preferredWidth:ui.px(44)
                        hint:line.track.meta.title;symbol:line.chosen?"square-check-big":"square"
                        iconSize:ui.px(16);ink:line.chosen?ui.active:ui.muted
                        Accessible.role:Accessible.CheckBox;Accessible.checked:line.chosen
                        onClicked:table.desk.choose(line.track.id,0,true)
                        MouseArea {
                            anchors.fill:parent;cursorShape:Qt.PointingHandCursor
                            onClicked:e=>table.desk.choose(line.track.id,e.modifiers,true)
                        }
                    }
                    MouseArea {
                        id:grip
                        objectName:"speechGrip"+line.index
                        Layout.preferredWidth:ui.px(26);Layout.fillHeight:true
                        visible:table.assigning&&line.track.meta.kind==="speech"
                        preventStealing:true
                        cursorShape:pressed?Qt.ClosedHandCursor:Qt.OpenHandCursor
                        hoverEnabled:true
                        ToolTip.visible:containsMouse&&!pressed;ToolTip.delay:430
                        ToolTip.text:qsTr("Drag speech to a pad")
                        Glyph {anchors.centerIn:parent;name:"grip-vertical";tint:grip.containsMouse?ui.active:ui.faint}
                        function moveBadge(){
                            const p=mapToItem(badge.parent,mouseX,mouseY)
                            badge.x=p.x-badge.width/2;badge.y=p.y-badge.height/2
                        }
                        onPressed:{
                            badge.voiceId=line.track.id
                            moveBadge()
                            badge.Drag.active=true
                        }
                        onPositionChanged:if(pressed)moveBadge()
                        onReleased:{moveBadge();badge.Drag.drop()}
                        onCanceled:badge.Drag.cancel()
                    }
                    RowLayout {
                        Layout.fillWidth:true;Layout.leftMargin:ui.px(3);Layout.rightMargin:ui.px(15)
                        spacing:ui.px(11)
                        Cover {
                            edge:ui.px(38);cover:line.track.meta.cover;custom:line.track.meta.artwork||""
                            Btn {
                                objectName:"mediaPlay"+line.index
                                anchors.fill:parent
                                enabled:!line.track.meta.trashed&&!["missing","unavailable"].includes(line.issue)
                                symbol:line.current&&player.playing?"pause":"play";solid:true
                                fill:"#99111114";ink:"white";iconSize:ui.px(15)
                                opacity:enabled&&(line.current||hover.hovered||visualFocus)?1:0
                                hint:line.current&&player.playing?qsTr("Pause"):qsTr("Play")
                                onClicked:player.toggle(line.track,collection.rows)
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth:true;spacing:ui.px(4)
                            Txt {
                                Layout.fillWidth:true
                                text:line.track.meta.title;font.weight:Font.DemiBold
                                color:line.current?ui.active:ui.ink
                            }
                            Txt {
                                Layout.fillWidth:true;font.pixelSize:ui.sm
                                text:line.issue?table.desk.statusLabel(line.issue):line.track.meta.artist||line.track.path.split("/").pop()
                                color:line.issue?ui.orange:ui.muted
                            }
                        }
                    }
                    Repeater {
                        model:table.columns
                        delegate:Item {
                            id:cell
                            required property var modelData
                            Layout.preferredWidth:table.columnWidth(modelData)
                            Layout.fillHeight:true
                            Txt {
                                id:cellText
                                anchors.fill:parent;anchors.rightMargin:ui.px(11)
                                text:table.value(line.track,cell.modelData.key)||"—"
                                color:text==="—"?ui.faint:ui.soft;font.pixelSize:ui.px(13)
                                HoverHandler{id:cellHover}
                                ToolTip.visible:cellHover.hovered&&truncated
                                ToolTip.text:text;ToolTip.delay:400
                            }
                        }
                    }
                    Btn {
                        id:more;objectName:"mediaMore"+line.index
                        Layout.preferredWidth:ui.px(42);symbol:"ellipsis";hint:qsTr("More options")
                        onClicked:win.trackMenu(this,line.track)
                    }
                }
                Divider{anchors.bottom:parent.bottom;width:parent.width}
            }
        }
    }
}
