pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: queueScreen
    readonly property Design ui: Design { followZoom: queueScreen.visible }
    readonly property var cover:win.coverJob
    readonly property bool drawing:!!cover&&cover.stage!=="queued"
    spacing:win.compactHeight?5:win.shortWindow?9:14
    // A long list of loaded workers and a pending cover must leave room
    // for a job and its controls. Only scroll the stats when necessary.
    Flickable {
        id:resourcesView
        Layout.fillWidth:true
        implicitHeight:summary.implicitHeight
        Layout.maximumHeight:Math.max(summary.resourceHeight,queueScreen.height-actions.implicitHeight-
            (covers.visible?covers.implicitHeight+queueScreen.spacing:0)-2*queueScreen.spacing-ui.px(108))
        clip:true
        boundsBehavior:Flickable.StopAtBounds
        contentHeight:summary.implicitHeight
        contentWidth:width
        ScrollBar.vertical:ScrollBar {policy:resourcesView.contentHeight>resourcesView.height?ScrollBar.AlwaysOn:ScrollBar.AlwaysOff}
        QueueStats {id:summary;width:parent.width}
    }
    RowLayout {
        id:actions
        Layout.fillWidth:true
        Txt {
            Layout.fillWidth:true;color:ui.muted
            text:!win.jobs.length&&!win.paused&&!queueScreen.cover?"":win.paused?(win.running?qsTr("Pausing after this track"):
                queueScreen.drawing?qsTr("Pausing after this cover"):qsTr("Queue paused")):
                win.pending.length?qsTr("%Ln tracks in queue","",win.pending.length):
                queueScreen.cover?qsTr("Cover art"):qsTr("No pending tracks")
        }
        Btn {
            objectName:"queueControls";symbol:"activity"
            active:!!win.warm.model
            hint:qsTr("Model controls")
            text:queueScreen.width>ui.px(785)?(win.warm.model?ui.model(win.warm.model):hint):""
            onClicked:modelControls.show()
        }
        Btn {
            objectName:"queueUsage"
            symbol:"chart-column";hint:qsTr("API usage")
            text:queueScreen.width>ui.px(645)?qsTr("API usage"):""
            onClicked:usageDialog.show()
        }
        Btn {
            objectName:"queuePause"
            text:win.paused?qsTr("Resume queue"):qsTr("Pause queue")
            symbol:win.paused?"play":"pause"
            visible:win.pending.length>0 || win.paused || !!queueScreen.cover
            kind:win.paused?"primary":"outline"
            onClicked:{
                if(!win.paused){backend.request({op:"pause",paused:true});return}
                const first=win.pending.find(j=>j.state==="queued")
                win.checkDevices([first?.recipe.model||queueScreen.cover?.model],()=>backend.request({op:"pause",paused:false}))
            }
        }
        Btn {
            objectName:"queueCleanup"
            symbol:"trash-2";hint:qsTr("Clear queues and logs")
            text:queueScreen.width>ui.px(650)?qsTr("Clear…"):""
            onClicked:cleanupDialog.show()
        }
    }
    Rectangle {
        id:covers
        objectName:"queuedCovers"
        visible:!!queueScreen.cover
        Layout.fillWidth:true;implicitHeight:ui.px(win.compactHeight?60:74)
        color:ui.selected;radius:ui.radius
        RowLayout {
            anchors.fill:parent;anchors.margins:ui.px(win.compactHeight?7:12);spacing:ui.px(10)
            Glyph {name:"image";tint:ui.active;edge:ui.px(24)}
            ColumnLayout {
                Layout.fillWidth:true;spacing:ui.px(4)
                Txt {
                    Layout.fillWidth:true;font.weight:Font.DemiBold
                    text:queueScreen.cover?ui.model(queueScreen.cover.model)+"  ·  "+(win.trackMap[queueScreen.cover.track]?.meta.title||qsTr("Cover art")):""
                }
                Txt {
                    Layout.fillWidth:true;font.pixelSize:ui.sm;color:ui.active
                    text:!queueScreen.cover?"":(queueScreen.drawing?
                        ui.stage(queueScreen.cover.stage)+"  "+Math.floor(100*queueScreen.cover.progress)+"%":
                        win.paused?qsTr("Queue paused"):qsTr("Waiting for music"))+
                        "  ·  "+qsTr("%Ln covers left","",queueScreen.cover.count)
                }
            }
            Btn {
                objectName:"skipCover";kind:"outline";text:qsTr("Skip cover")
                onClicked:if(queueScreen.cover)backend.request({op:"cancelCovers",track:queueScreen.cover.track})
            }
            Btn {
                visible:(queueScreen.cover?.count||0)>1;symbol:"x";hint:qsTr("Cancel all covers")
                onClicked:win.ask(qsTr("Cancel all covers?"),qsTr("This stops the current cover and clears waiting covers. Your music is safe."),
                    qsTr("Cancel all covers"),()=>backend.request({op:"cancelCovers"}))
            }
        }
    }
    ListView {
        id: queueList
        objectName:"queueList"
        Layout.fillWidth:true;Layout.fillHeight:true
        spacing:3;clip:true
        boundsBehavior:Flickable.StopAtBounds
        ScrollBar.vertical:ScrollBar{}
        model:queueScreen.visible?win.jobs:[]
        delegate:JobRow {
            required property var modelData
            required property int index
            objectName:"job"+index
            job:modelData
            clock:summary.clock
            width:queueList.width
        }
        Empty {
            anchors.fill:parent;visible:!win.jobs.length&&!queueScreen.cover
            symbol:"layers";heading:qsTr("Your queue is empty")
            explanation:qsTr("Choose a track count in Studio. Each take renders in turn and appears in your library as soon as it finishes.")
            action:qsTr("Go to Studio")
            onClicked:win.go("studio")
        }
    }
}
