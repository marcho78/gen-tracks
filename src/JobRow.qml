import QtQuick
import QtQuick.Layouts

Rectangle {
    id: row
    required property var job
    property double clock:0
    readonly property real elapsed:job.started>0&&((active&&clock>0)||job.finished>0)?
        Math.max(0,((active?clock:job.finished)-job.started)/1000):0
    readonly property var r:job.recipe
    readonly property var destination:job.playlist?win.playlists.find(p=>p.id===job.playlist):null
    readonly property bool live:job.state==="running" && backend.progress.id===job.id
    readonly property bool active:job.state==="running"||job.state==="canceling"
    readonly property bool waiting:job.state==="queued"
    readonly property bool done:job.state==="complete"
    readonly property bool failed:job.state==="failed"
    readonly property var result:job.track ? win.findTrack(job.track) : null
    readonly property real fraction:live?backend.progress.progress:job.progress
    readonly property bool mix:r.model==="dj-mix"
    readonly property string stateText:job.state==="running"?ui.stage(live?backend.progress.stage:job.stage):ui.stage(job.extra||job.stage==="needsTracks"?job.stage:job.state)
    readonly property color mark:done?ui.green:failed?ui.danger:active?ui.active:ui.muted
    height:ui.px(failed?124:active?108:81)
    color:active?ui.selected:hover.hovered?ui.hover:"transparent"
    radius:ui.radius
    HoverHandler{id:hover}
    function actions(anchor) {
        let entries=r.prompt?[{key:"use",label:qsTr("Reuse prompt"),icon:"rotate-ccw"},{key:"copy",label:qsTr("Copy prompt"),icon:"copy"}]:[]
        if(waiting&&!mix)entries.unshift({key:"next",label:qsTr("Render next"),icon:"arrow-up-to-line"})
        if(active&&job.state!=="canceling")entries.unshift({key:"stop",label:qsTr("Cancel render"),icon:"square",danger:true})
        if((waiting||active)&&job.total>1)entries.push({key:"batch",label:qsTr("Cancel remaining takes"),icon:"x",danger:true})
        if(failed)entries.push({key:"error",label:qsTr("Error details"),icon:"circle-alert"})
        if(result)entries.push({key:"track",label:qsTr("Track info"),icon:"info"})
        if(destination&&!result?.dj)entries.push({key:"target",label:destination.name,icon:"list-music"})
        if(result?.dj&&!result.meta.trashed){
            entries.unshift({key:"cues",label:qsTr("Cue points"),icon:"list-music"})
            if(win.playlists.some(p=>p.id===result.dj.playlist))
                entries.unshift({key:"playlist",label:qsTr("Playlist"),icon:"list-music"})
        }
        options.show(anchor,entries,k=>{
            if(k==="use")win.reuse(row.r,false,row.result?.dj)
            if(k==="target")win.go("playlist",row.destination.id)
            if(k==="cues")cueDialog.show(row.result)
            if(k==="playlist")win.go("playlist",row.result.dj.playlist)
            if(k==="copy"){backend.copy(row.r.prompt);win.notice(qsTr("Copied prompt"))}
            if(k==="next")backend.request({op:"next",id:row.job.id})
            if(k==="error")errorPopup.show(row.job.error,row.r.model,row.job.id)
            if(k==="track")win.inspect(row.result)
            if(k==="stop")row.stop()
            if(k==="batch")win.ask(qsTr("Cancel remaining takes?"),qsTr("The current render can finish. Waiting takes in this batch will be canceled."),
                qsTr("Cancel takes"),()=>backend.request({op:"cancelWaiting",batch:row.job.batch}))
        },ui.px(264),true)
    }
    function stop() {
        const id=job.id
        if(active)win.ask(qsTr("Cancel this render?"),accounts.lookup(r.model)?qsTr("This stops waiting for the result. The provider may keep rendering and charge for this track."):qsTr("This stops the current take. You can retry it from the queue."),qsTr("Stop render"),()=>backend.request({op:"cancel",id:id}))
        else backend.request({op:"cancel",id:id})
    }
    RowLayout {
        anchors.fill:parent;anchors.leftMargin:14;anchors.rightMargin:14
        spacing:ui.px(14)
        Rectangle {
            implicitWidth:ui.px(46);implicitHeight:width;radius:ui.radius
            color:ui.alpha(ui.modelColor(row.r.model),0.10)
            Glyph {anchors.centerIn:parent;name:ui.modelIcon(row.r.model);tint:ui.modelColor(row.r.model);edge:ui.px(22)}
            Cover {visible:!!row.result;edge:parent.width;meta:row.result?row.result.meta:null}
        }
        ColumnLayout {
            Layout.fillWidth:true
            spacing:6
            Txt {
                Layout.fillWidth:true
                text:row.result ? row.result.meta.title : row.r.title||row.r.prompt
                font.pixelSize:ui.px(15);font.weight:Font.DemiBold
            }
            Txt {
                Layout.fillWidth:true
                font.pixelSize:ui.px(13);color:ui.muted
                text:[row.destination?.name,ui.model(row.r.model),row.r.genre,ui.time(row.r.seconds),row.mix?qsTr("Continuous mix"):row.job.dj_set?qsTr("Track %1 of %2").arg(row.job.number).arg(row.job.total-1):row.job.total>1?qsTr("Take %1 of %2").arg(row.job.number).arg(row.job.total):"",
                    row.r.reference?qsTr("Reference audio"):"", row.r.seed==null?"":qsTr("Seed %1").arg(String(row.r.seed))].filter(Boolean).join("  ·  ")
            }
            Rectangle {
                visible:row.active
                Layout.fillWidth:true;implicitHeight:5;radius:3;color:ui.border;Layout.topMargin:6
                Rectangle {height:parent.height;width:parent.width*row.fraction;radius:3;color:ui.accent;Behavior on width{NumberAnimation{duration:ui.ms(170)}}}
            }
            Txt {
                visible:row.failed
                Layout.fillWidth:true
                maximumLineCount:2;wrapMode:Text.Wrap
                objectName:row.objectName+"Problem"
                property var problem:ui.failure(row.job.error,row.r.model)
                font.pixelSize:ui.sm;color:ui.danger;text:(problem.code?problem.heading:problem.help)+"  ·  "+qsTr("Details")
                TapHandler {onTapped:errorPopup.show(row.job.error,row.r.model,row.job.id)}
                HoverHandler {cursorShape:Qt.PointingHandCursor}
            }
        }
        ColumnLayout {
            spacing:5
            Layout.maximumWidth:row.width*0.24
            Txt {Layout.alignment:Qt.AlignRight;color:row.mark;text:row.stateText+(row.active?"  "+Math.floor(row.fraction*100)+"%":"");font.pixelSize:ui.px(13);font.weight:Font.DemiBold}
            Txt {
                objectName:row.objectName+"Elapsed"
                Layout.alignment:Qt.AlignRight
                visible:row.elapsed>0
                text:ui.time(row.elapsed)+(row.done&&row.elapsed>0?"  ·  "+(row.r.seconds/row.elapsed).toFixed(2)+"×":"")
                color:ui.muted;font.pixelSize:ui.sm
            }
        }
        RowLayout {
            spacing:0
            LiveButton {objectName:row.objectName+"Preview";jobId:row.job.id;compact:row.width<ui.px(720)}
            Btn {
                visible:row.waiting||row.active
                enabled:row.job.state!=="canceling"
                objectName:row.objectName+"Stop"
                hint:qsTr("Cancel render");symbol:row.active?"square":"x";iconSize:16
                onClicked:row.stop()
            }
            Btn {
                visible:!!row.job.extra
                objectName:row.objectName+"Fill"
                symbol:"list-plus";kind:"outline"
                text:qsTr("Finish set")
                onClicked:{
                    const id=row.job.id,extra=row.job.extra
                    const cloud=!!accounts.lookup(extra.model)
                    const submit=()=>backend.request({op:"finishSet",id:id,expected:extra.count,allow_cloud:cloud})
                    if(cloud)cloudConfirm.show({model:extra.model},extra.count,false,submit,false,extra.seconds)
                    else win.ask(qsTr("Finish set"),qsTr("Add %Ln tracks to fill the remaining time?","",extra.count),qsTr("Create"),submit,false)
                }
            }
            Btn {
                visible:(row.failed||row.job.state==="canceled")&&row.job.stage!=="needsTracks"&&!row.job.extra
                objectName:row.objectName+"Retry"
                hint:row.job.can_recover?qsTr("Retrieve result"):qsTr("Retry")
                symbol:row.job.can_recover?"cloud-check":"rotate-cw"
                onClicked:{
                    const retryId=row.job.id
                    const recover=!!row.job.can_recover
                    const ref=!recover && !!row.r.reference
                    if(accounts.lookup(row.r.model))cloudConfirm.show(row.r,1,true,
                        ()=>backend.request({op:"retry",id:retryId,allow_cloud:true,recover_only:recover,allow_reference_upload:ref}),recover)
                    else win.checkDevices([row.r.model],()=>backend.request({op:"retry",id:retryId}))
                }
            }
            Btn {
                visible:row.done
                objectName:row.objectName+"Play"
                enabled:!!row.result&&!row.result.meta.trashed
                hint:row.mix?qsTr("Play mix"):qsTr("Play");symbol:player.playing&&player.idNow===row.job.track?"pause":"play";solid:true
                onClicked:player.toggle(row.result,row.mix?[row.result]:win.activeTracks)
            }
            Btn {objectName:row.objectName+"More";symbol:"ellipsis";hint:qsTr("More options");onClicked:row.actions(this)}
        }
    }
    Divider {visible:!row.active;anchors.bottom:parent.bottom;width:parent.width}
}
