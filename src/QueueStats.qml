pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Rectangle {
    id:card
    objectName:"queueStats"
    property var stats:({})
    property bool reading:false
    property double clock:Date.now()
    readonly property var gpu:stats.gpu||null
    readonly property int activeJob:win.running?.id||0
    readonly property var rates:backend.queue.rates||({})
    // A first mix has no measured speed. Still show how long the generator
    // needs for the remaining songs when this set is the entire queue.
    readonly property bool untilMix:!rates["dj-mix"]&&win.pending.length>1
        &&win.pending.some(j=>j.recipe.model==="dj-mix"&&j.state==="queued")
        &&win.pending.every(j=>j.batch===win.pending[0].batch)
    readonly property bool compact:width<ui.px(875)
    readonly property int resourceHeight:resourceRow.implicitHeight+ui.px(10)
    readonly property int remaining:{
        if(win.paused||!win.pending.length)return 0
        let total=0
        for(const job of win.pending){
            const rate=rates[job.recipe.model]
            if(job.state==="canceling"||(untilMix&&job.recipe.model==="dj-mix"))continue
            if(!rate || !(rate.speed>0))return 0
            const elapsed=job.started>0?Math.max(0,clock-job.started)/1000:0
            const estimated=job.recipe.seconds/rate.speed
            const fraction=job.id===backend.progress.id?backend.progress.progress:job.progress
            total+=Math.max(1,estimated-elapsed,elapsed>estimated?estimated*(1-(fraction||0)):0)
        }
        return Math.ceil(total)
    }
    implicitHeight:content.implicitHeight+ui.px(win.compactHeight?12:24)
    radius:ui.panel;color:ui.raised;border.color:ui.line
    function sample(){
        if(!visible||reading||win.page!=="queue")return
        reading=true
        backend.request({op:"resources"})
    }
    onVisibleChanged:if(visible){clock=Date.now();sample()}
    onActiveJobChanged:if(visible)settled.restart()
    Timer {id:settled;interval:750;onTriggered:card.sample()}
    Timer {
        interval:1000;repeat:true
        running:card.visible&&win.visible&&win.visibility!==Window.Minimized&&!!win.running
        onTriggered:card.clock=Date.now()
    }
    Timer {
        interval:!card.activeJob&&memoryRow.workers.length?1500:4000;repeat:true
        running:card.visible&&win.active&&!modelControls.opened&&!(errorPopup.opened&&errorPopup.problem.code==="GPU_MEMORY")
            &&(card.activeJob>0||memoryRow.workers.length>0||memoryRow.opened)
        onTriggered:card.sample()
    }
    Connections {
        target:backend
        function onEventReceived(e){
            if(e.event==="resources"){card.stats=e.value||{};card.reading=false}
            if(card.visible&&(e.event==="modelState"||e.event==="localResult"||e.event==="localProgress"&&e.stage==="loading"))settled.restart()
        }
        function onQueueChanged(){if(card.visible)card.clock=Date.now()}
    }
    Connections {
        target:win
        function onActiveChanged(){if(win.active&&card.visible)card.sample()}
    }
    ColumnLayout {
        id:content
        anchors.left:parent.left;anchors.right:parent.right;anchors.verticalCenter:parent.verticalCenter
        anchors.margins:ui.px(16)
        spacing:ui.px(win.compactHeight?5:10)
        RowLayout {
            id:resourceRow
            Layout.fillWidth:true;spacing:ui.px(13)
            ColumnLayout {
                Layout.fillWidth:true
                Layout.preferredWidth:1.3
                spacing:6
                Tagline {
                    Layout.fillWidth:true
                    text:card.gpu?.shared?qsTr("Shared memory"):card.gpu?(card.compact?qsTr("GPU memory"):card.gpu.name):qsTr("GPU memory")
                }
                Txt {
                    objectName:"gpuMemory"
                    Layout.fillWidth:true
                    text:card.gpu?.used!=null?(card.gpu.used/1024).toFixed(1)+" / "+(card.gpu.total/1024).toFixed(1)+" GiB":
                        card.reading?"…":ui.gpuFreeText(card.gpu)
                    font.weight:Font.DemiBold
                }
                Rectangle {
                    Layout.fillWidth:true
                    implicitHeight:4;radius:2;color:ui.border
                    Rectangle{
                        height:parent.height;radius:2
                        width:parent.width*(card.gpu?.used!=null?Math.min(1,card.gpu.used/Math.max(card.gpu.total,1)):ui.gpuPressure(card.gpu))
                        color:width>parent.width*0.95?ui.orange:ui.active
                    }
                }
            }
            Divider{Layout.preferredHeight:ui.px(39)}
            ColumnLayout {
                Layout.fillWidth:true;Layout.preferredWidth:1;spacing:6
                Tagline{Layout.fillWidth:true;text:qsTr("GPU load")}
                Txt {
                    Layout.fillWidth:true
                    text:(card.gpu?.utilization!=null?card.gpu.utilization+"%":"—")
                        +(card.gpu?.temperature!=null?"  ·  "+card.gpu.temperature+"°C":"")
                    font.weight:Font.DemiBold
                }
            }
            Divider{Layout.preferredHeight:ui.px(39)}
            ColumnLayout {
                Layout.fillWidth:true;Layout.preferredWidth:1;spacing:6
                Tagline{Layout.fillWidth:true;text:qsTr("Disk free")}
                Txt {
                    Layout.fillWidth:true
                    font.weight:Font.DemiBold
                    color:card.stats.free!=null&&card.stats.free<1073741824?ui.orange:ui.ink
                    text:card.stats.free!=null?(card.stats.free/1073741824).toFixed(1)+" GiB":"—"
                }
            }
            Divider{visible:win.pending.length>0;Layout.preferredHeight:ui.px(39)}
            ColumnLayout{
                visible:win.pending.length>0
                Layout.fillWidth:true;Layout.preferredWidth:1;spacing:6
                Tagline{Layout.fillWidth:true;text:card.untilMix?qsTr("Until mixing"):qsTr("Time left")}
                Txt{
                    objectName:"eta"
                    Layout.fillWidth:true
                    font.weight:Font.DemiBold
                    text:win.paused?qsTr("Paused"):card.remaining?"≈ "+ui.time(card.remaining):"—"
                    color:card.remaining?ui.active:ui.muted
                }
            }
            Btn {
                objectName:"sampleStats";symbol:"refresh-cw"
                implicitHeight:ui.px(30);iconSize:ui.px(16)
                hint:qsTr("Refresh resources");enabled:!card.reading
                onClicked:card.sample()
            }
        }
        ModelMemory {
            id:memoryRow
            Layout.fillWidth:true
            stats:card.stats;reading:card.reading
            onRefresh:card.sample()
        }
        RowLayout {
            Layout.fillWidth:true
            visible:!!Object.keys(card.rates).length||!!win.pending.length
            Glyph{name:"activity";tint:ui.muted;edge:ui.px(16)}
            Txt {
                Layout.fillWidth:true
                font.pixelSize:ui.sm;color:ui.muted
                text:Object.keys(card.rates).length?Object.keys(card.rates).map(id=>ui.model(id)+"  "+card.rates[id].speed.toFixed(2)+"×").join("      "):
                    qsTr("Estimates appear after the first successful render with each model.")
            }
            Btn {
                symbol:"info";implicitHeight:ui.px(22);iconSize:ui.px(15)
                hint:qsTr("About render speed")
                onClicked:win.ask(qsTr("About render speed"),qsTr("Speed is seconds of audio per second of work across up to ten recent renders per model. Time left is approximate. A new model, different settings or another app using the GPU can change it."),qsTr("OK"),()=>{},false)
            }
        }
    }
}
