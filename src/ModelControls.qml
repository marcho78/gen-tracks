pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Modal {
    id:dialog
    objectName:"modelControls"
    heading:qsTr("Model controls")
    targetWidth:ui.px(566)
    confirmText:qsTr("Done");cancelText:""
    extraText:qsTr("Local models");extraIcon:"layers"
    onExtra:{close();settingsDialog.show(1)}
    onAccepted:close()
    property string selected:""
    property var stats:({})
    readonly property var available:win.localCatalog.filter(m=>ui.usableLocal(m)||m.id===win.running?.recipe.model||m.id===win.warm.model)
    readonly property bool installed:available.some(m=>m.id===selected&&ui.usableLocal(m))
    readonly property var job:win.running?.recipe.model===selected?win.running:null
    readonly property bool prepared:!!selected&&win.warm.model===selected
    readonly property bool ready:prepared&&win.warm.state==="ready"
    readonly property bool starting:prepared&&win.warm.state==="starting"
    readonly property bool active:!!job||prepared
    readonly property bool canStop:active&&(!job||(job.state==="running"&&job.stage!=="saving"))
    readonly property var device:stats.device||available.find(m=>m.id===selected)?.device
    readonly property var gpu:device?.backend==="CPU"?
        {name:device.name,free:stats.available==null?null:Math.floor(stats.available/1048576),total:device.total/1048576}:stats.gpu||null
    function refresh(){backend.request({op:"resources",model:selected})}
    function show(preferred=""){
        stats=({})
        const activeId=win.running?.recipe.model||win.warm.model
        const ids=available.map(m=>m.id)
        selected=[preferred,activeId,compose.modelId,ids[0]].find(id=>ids.includes(id))||""
        open()
        refresh()
    }
    function perform(op){
        const model=selected
        const id=job?.id||0
        const send=()=>backend.request({op:"runModel",model:model,job:id||null,operation:op})
        if(id)win.ask(op==="restart"?qsTr("Restart this take?"):qsTr("Stop this model?"),
            op==="restart"?qsTr("Discard progress on this take and start it again with the same settings. Other waiting tracks keep their order."):
            qsTr("Cancel the current take and pause the queue. You can retry this take later."),op==="restart"?qsTr("Restart"):qsTr("Stop model"),send)
        else if(op==="start"&&win.warm.model&&win.warm.model!==model)
            win.ask(qsTr("Switch models?"),qsTr("This releases %1 before starting %2.").arg(ui.model(win.warm.model)).arg(ui.model(model)),qsTr("Switch"),()=>win.checkDevices([model],send),false)
        else if(op==="start")win.checkDevices([model],send)
        else send()
    }
    Connections {
        target:backend
        function onEventReceived(e){if(dialog.visible&&e.event==="resources"&&(!e.value?.model||e.value.model===dialog.selected))dialog.stats=e.value||{}}
    }
    Timer {interval:1700;repeat:true;running:dialog.opened&&win.active;onTriggered:dialog.refresh()}
    RowLayout {
        Layout.fillWidth:true
        Pick {
            objectName:"runtimeModel"
            Layout.fillWidth:true
            items:dialog.available.map(m=>({key:m.id,label:m.name,icon:ui.modelIcon(m.id),color:ui.modelColor(m.id)}))
            value:dialog.selected
            placeholder:qsTr("Set up a music model")
            enabled:dialog.available.length>0
            onSelected:key=>{dialog.selected=key;dialog.stats=({});dialog.refresh()}
        }
        Btn {symbol:"refresh-cw";hint:qsTr("Refresh");onClicked:dialog.refresh()}
    }
    Rectangle {
        Layout.fillWidth:true
        implicitHeight:info.implicitHeight+ui.px(32)
        color:ui.input;border.color:ui.line;radius:ui.radius
        ColumnLayout{
            id:info;anchors.verticalCenter:parent.verticalCenter
            anchors.left:parent.left;anchors.right:parent.right;anchors.margins:ui.px(16)
            spacing:ui.px(10)
            RowLayout {
                Layout.fillWidth:true;spacing:ui.px(9)
                Rectangle {implicitWidth:ui.px(9);implicitHeight:width;radius:width;color:dialog.active?dialog.starting?ui.orange:ui.green:ui.faint}
                Txt {
                    objectName:"runtimeStatus"
                    Layout.fillWidth:true;font.weight:Font.DemiBold
                    text:dialog.job?ui.stage(dialog.job.stage):dialog.starting?qsTr("Starting…"):dialog.ready?qsTr("Ready for the next take"):qsTr("Stopped")
                }
                Txt {visible:dialog.ready;text:qsTr("Auto-stop in %1").arg(ui.time(win.warmLeft));font.pixelSize:ui.sm;color:ui.green}
            }
            RowLayout{
                Layout.fillWidth:true
                Txt {Layout.fillWidth:true;text:dialog.gpu?.name||qsTr("GPU memory");font.pixelSize:ui.sm;color:ui.muted}
                Txt {objectName:"controlsFreeMemory";color:ui.soft;text:ui.gpuFreeText(dialog.gpu)}
            }
            Rectangle{
                Layout.fillWidth:true;implicitHeight:ui.px(6);radius:3;color:ui.border
                visible:dialog.gpu?.free!=null
                Rectangle {height:parent.height;radius:3;width:parent.width*ui.gpuPressure(dialog.gpu);color:width>parent.width*.88?ui.orange:ui.accent}
            }
            Repeater {
                model:dialog.stats.workers||[]
                delegate:Txt{
                    required property var modelData
                    Layout.fillWidth:true;font.pixelSize:ui.sm;color:ui.soft
                    text:ui.model(modelData.model)+"    ·    PID "+modelData.pid+"    ·    RAM "+ui.modelSize(modelData.ram||0)+"    ·    VRAM "+(modelData.vram==null?"—":ui.modelSize(modelData.vram))
                }
            }
        }
    }
    RowLayout{
        Layout.fillWidth:true
        Btn {
            objectName:"startModel"
            Layout.fillWidth:true;symbol:"play";text:qsTr("Start")
            kind:enabled?"primary":"outline"
            enabled:dialog.installed&&!dialog.active&&!win.running&&!win.coverRendering
            onClicked:dialog.perform("start")
        }
        Btn {
            objectName:"stopModel"
            Layout.fillWidth:true;symbol:"square";text:qsTr("Stop")
            kind:enabled?"danger":"outline";enabled:dialog.canStop
            onClicked:dialog.perform("stop")
        }
        Btn {
            objectName:"restartModel"
            Layout.fillWidth:true;symbol:"rotate-cw";text:qsTr("Restart");kind:"outline"
            enabled:dialog.canStop&&dialog.installed
            onClicked:dialog.perform("restart")
        }
    }
    Txt {
        Layout.fillWidth:true;wrapMode:Text.Wrap;elide:Text.ElideNone;color:ui.soft
        text:dialog.available.find(m=>m.id===dialog.selected)?.bundled?
            qsTr("Start checks the device and verifies the GGUF files. The model loads on the next take."):
            dialog.selected==="minimax"?qsTr("Start prepares the MiniMax encoder. The remaining stages load as needed for one take."):
            qsTr("Start loads a music model without generating a song. Gen Tracks frees it after two idle minutes or when the batch ends.")
    }
    Txt {
        Layout.fillWidth:true;wrapMode:Text.Wrap;elide:Text.ElideNone;color:ui.muted;font.pixelSize:ui.sm
        text:qsTr("Only Gen Tracks workers are controlled here. Voice and artwork models stop when their task ends.")
    }
}
