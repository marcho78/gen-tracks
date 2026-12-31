pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Modal {
    id:dialog
    objectName:"coverDialog"
    heading:qsTr("Cover art")+"  ·  "+(destination==="batch"?qsTr("%Ln tracks selected","",batch.length):subject)
    targetWidth:ui.px(848)
    confirmText:destination==="batch"?qsTr("Apply to %Ln tracks","",batch.length):qsTr("Use cover")
    confirmIcon:"check"
    canAccept:!!take&&!busy&&!picker.pending
    property string destination:"track"
    property int trackId:0
    property var batch:[]
    property string subject:""
    property int tile:0
    property string originalId:""
    property string selection:""
    readonly property string modelId:selection||win.artPrefs.model||"flux"
    property int infoToken:0
    property int token:0
    property string suggested:""
    property var saved:null
    property var takes:[]
    property int index:0
    property string issue:""
    property string stage:""
    property real fraction:0
    readonly property bool busy:token!==0
    readonly property var take:index?takes[index-1]:null
    readonly property var receipt:take?.custom?null:take||saved
    readonly property string originalFile:take?.path||saved?.path||""
    readonly property var entry:win.artModels.find(m=>m.id===modelId)
    readonly property bool installing:win.installingId===modelId
    readonly property bool ready:ui.usableLocal(entry)
    readonly property int length:Array.from(idea.text.trim()).length
    readonly property bool valid:length>0&&length<=2000&&(!seed.text||(seed.acceptableInput&&Number(seed.text)<=4294967295))
    readonly property bool compact:width<ui.px(680)
    readonly property bool canGenerate:opened&&valid&&ready&&!busy&&!picker.pending&&
        !settingsDialog.visible&&!modelInstallDialog.visible&&!win.installingId
    readonly property int previewWidth:Math.floor(Math.min(ui.px(compact?238:353),(width-2*inset)*(compact?1:0.45)))
    readonly property int previewSize:Math.min(previewWidth,
        Math.max(1,maxBodyHeight-coverControls.implicitHeight-picker.implicitHeight-2*previewColumn.spacing))

    function showSelection(ids) {
        batch=ids.slice()
        show(win.findTrack(ids[0]),ids.length>1?"batch":"track")
    }
    function dropFile(ids,url) {
        showSelection(ids)
        picker.load(url)
    }
    // Editing a collection or a track draft only stages a cover. The parent
    // dialog commits the image and all the other edits as one undoable action.
    function show(t,target="track",draft={}) {
        if(!t)return
        trackId=t.id;destination=target
        subject=draft.title||t.meta.title
        tile=draft.cover??t.meta.cover
        originalId=draft.artwork??(t.meta.artwork||"")
        selection=""
        index=0;takes=[];saved=null;suggested="";issue="";token=0
        picker.reset()
        idea.text="";seed.text=""
        infoToken=++win.operation
        open()
        backend.request({op:"coverInfo",token:infoToken,id:originalId,title:subject,
            genre:draft.genre??(t.meta.genre||""),music:t.recipe?.prompt||""})
    }
    function run() {
        if(!valid||busy||!ready||picker.pending)return
        win.checkDevices([modelId],()=>{
            issue="";stage="artLoading";fraction=0
            token=++win.operation
            backend.request({op:"local",token:token,task:{kind:"cover",request:{
                model:modelId,prompt:idea.text.trim(),seed:seed.text?Number(seed.text):null}}})
        })
    }
    function stop() {
        if(busy)backend.request({op:"stopLocal",token:token})
        token=0
    }
    onAboutToHide:{infoToken=0;picker.reset();stop()}
    Shortcut {sequence:"Ctrl+Return";autoRepeat:false;enabled:dialog.canGenerate;onActivated:dialog.run()}
    Shortcut {sequence:"Ctrl+Enter";autoRepeat:false;enabled:dialog.canGenerate;onActivated:dialog.run()}
    onAccepted:{
        if(!canAccept)return
        if(destination==="editor")editor.imageId=take.id
        else if(destination==="album")albumDialog.picture=take.id
        else if(destination==="media")mediaEditor.picture=take.id
        else if(destination==="batch")backend.request({op:"edit",ids:batch,fields:{artwork:take.id}})
        else backend.request({op:"edit",id:trackId,fields:{artwork:take.id}})
        close()
    }
    Connections {
        target:backend
        function onEventReceived(e) {
            if(!dialog.visible)return
            if(e.event==="coverInfo"&&e.token===dialog.infoToken){
                dialog.infoToken=0
                dialog.suggested=e.suggestion
                dialog.saved=e.saved
                if(!idea.text)idea.text=e.saved?.prompt||e.suggestion
                return
            }
            if(!dialog.busy||e.token!==dialog.token)return
            if(e.event==="localProgress"){
                dialog.stage=e.stage;dialog.fraction=e.progress
            }else if(e.event==="localResult"){
                dialog.token=0
                if(e.error){dialog.issue=e.error;return}
                dialog.takes=dialog.takes.concat([e.value])
                dialog.index=dialog.takes.length
            }
        }
    }
    GridLayout {
        Layout.fillWidth:true
        columns:dialog.compact?1:2
        columnSpacing:ui.px(24);rowSpacing:ui.px(13)
        ColumnLayout {
            id:previewColumn
            Layout.alignment:Qt.AlignTop|Qt.AlignHCenter
            Layout.preferredWidth:dialog.previewWidth
            Layout.maximumWidth:dialog.previewWidth
            spacing:ui.px(9)
            Cover {
                objectName:"coverPreview"
                Layout.alignment:Qt.AlignHCenter
                edge:dialog.previewSize
                cover:dialog.tile
                custom:dialog.take?.id||dialog.originalId
                DropArea {
                    id:imageDrop;anchors.fill:parent;enabled:picker.enabled
                    onEntered:e=>e.accepted=win.isCoverFile(e)
                    onDropped:e=>{
                        if(!win.isCoverFile(e))return
                        picker.load(e.urls[0])
                        e.acceptProposedAction()
                    }
                    Rectangle {
                        anchors.fill:parent;visible:imageDrop.containsDrag
                        color:ui.alpha(ui.base,0.92);border.width:2;border.color:ui.active;radius:ui.panel
                        Txt {anchors.centerIn:parent;text:qsTr("Drop to preview cover");color:ui.active}
                    }
                }
            }
            RowLayout {
                id:coverControls
                Layout.fillWidth:true;spacing:ui.px(4)
                Btn {
                    objectName:"coverPrevious";visible:dialog.takes.length>0
                    symbol:"chevron-left";hint:qsTr("Previous cover")
                    enabled:dialog.index>0;onClicked:dialog.index--
                }
                ColumnLayout {
                    Layout.fillWidth:true;spacing:ui.px(2)
                    Txt {
                        Layout.fillWidth:true;font.weight:Font.DemiBold
                        text:dialog.take?.custom?qsTr("Custom image"):dialog.index?
                            qsTr("Take %1 of %2").arg(dialog.index).arg(dialog.takes.length):dialog.subject
                    }
                    Txt {
                        Layout.fillWidth:true;font.pixelSize:ui.sm;color:ui.muted
                        text:dialog.take?.custom?dialog.take.path.split("/").pop():dialog.receipt?
                            ui.model(dialog.receipt.model)+"  ·  "+ui.time(Math.round(dialog.receipt.seconds)):qsTr("Current cover")
                    }
                }
                Btn {
                    objectName:"coverNext";visible:dialog.takes.length>0
                    symbol:"chevron-right";hint:qsTr("Next cover")
                    enabled:dialog.index<dialog.takes.length;onClicked:dialog.index++
                }
                Btn {
                    objectName:"coverFile";visible:!!dialog.originalFile
                    symbol:"folder-open";hint:dialog.take?.custom?qsTr("Show in folder"):qsTr("Show original PNG")
                    onClicked:backend.showFile(dialog.originalFile)
                }
            }
            ImageChooser {
                id:picker;objectName:"coverChooseImage";Layout.fillWidth:true
                blocked:dialog.busy
                onChosen:(id,path)=>{
                    dialog.issue=""
                    dialog.takes=dialog.takes.concat([{id:id,path:path,custom:true}])
                    dialog.index=dialog.takes.length
                }
            }
        }
        ColumnLayout {
            Layout.fillWidth:true;Layout.alignment:Qt.AlignTop
            spacing:ui.px(10)
            RowLayout {
                Layout.fillWidth:true
                Tagline {text:qsTr("Artwork model");Layout.fillWidth:true}
                Btn {
                    objectName:"coverSettings";symbol:"settings";hint:qsTr("Artwork models")
                    implicitHeight:ui.px(27);enabled:!dialog.busy
                    onClicked:settingsDialog.show(1,true)
                }
            }
            RowLayout {
                Layout.fillWidth:true;spacing:ui.px(6)
                Repeater {
                    model:win.artModels
                    delegate:Btn {
                        required property var modelData
                        objectName:"coverModel"+modelData.id
                        Layout.fillWidth:true;Layout.preferredWidth:1
                        kind:active?"plain":"outline"
                        active:modelData.id===dialog.modelId
                        symbol:active?"check":""
                        text:modelData.id==="flux"?"FLUX.2 klein":"Qwen-Image"
                        hint:modelData.name;pad:ui.px(6)
                        Accessible.role:Accessible.RadioButton;Accessible.checked:active
                        enabled:!dialog.busy
                        onClicked:{dialog.selection=modelData.id;dialog.issue=""}
                    }
                }
            }
            Txt {
                Layout.fillWidth:true;color:ui.muted;font.pixelSize:ui.sm
                text:dialog.entry?ui.modelDescription(dialog.entry)+"  ·  1024 × 1024":""
            }
            RowLayout {
                Layout.fillWidth:true
                Tagline {Layout.fillWidth:true;text:qsTr("Image prompt")}
                Txt {
                    visible:dialog.length>=1800;font.pixelSize:ui.sm
                    color:dialog.length>2000?ui.danger:ui.muted;text:dialog.length+" / 2000"
                }
                Btn {
                    objectName:"coverRestore";symbol:"rotate-ccw";text:qsTr("Use track details")
                    textSize:ui.sm;implicitHeight:ui.px(28);pad:ui.px(6)
                    enabled:!dialog.busy&&!!dialog.suggested&&dialog.suggested!==idea.text
                    onClicked:idea.text=dialog.suggested
                }
            }
            Memo {
                id:idea;objectName:"coverPrompt";Layout.fillWidth:true
                implicitHeight:ui.px(147);enabled:!dialog.busy
                placeholder:qsTr("Describe the scene, colors, lighting and style…")
            }
            RowLayout {
                Layout.fillWidth:true;spacing:ui.px(8)
                Pick {
                    objectName:"coverSeedMode";enabled:!dialog.busy
                    value:seed.text?"fixed":"random"
                    items:[{key:"random",label:qsTr("Random"),icon:"shuffle"},{key:"fixed",label:qsTr("Fixed"),icon:"lock-keyhole"}]
                    textSize:ui.sm;pad:ui.px(7);hint:qsTr("Seed")
                    onSelected:k=>{
                        if(k==="random")seed.clear()
                        else if(!seed.text)seed.text=String(dialog.receipt?.seed??Math.floor(Math.random()*4294967296))
                    }
                }
                Field {
                    id:seed;objectName:"coverSeed"
                    Layout.fillWidth:true;implicitHeight:ui.px(36)
                    enabled:!dialog.busy;placeholderText:qsTr("Random")
                    maximumLength:10;validator:RegularExpressionValidator{regularExpression:/[0-9]{0,10}/}
                    Accessible.name:qsTr("Seed")
                }
                Btn {
                    objectName:"coverReuse";visible:!!dialog.receipt;enabled:!dialog.busy
                    symbol:"rotate-ccw";text:qsTr("Reuse settings");textSize:ui.sm;pad:ui.px(7)
                    onClicked:{
                        idea.text=dialog.receipt.prompt;seed.text=String(dialog.receipt.seed)
                        dialog.selection=dialog.receipt.model;dialog.issue=""
                    }
                }
            }
            Txt {
                Layout.fillWidth:true;visible:!!text;wrapMode:Text.Wrap;elide:Text.ElideNone
                color:ui.orange;font.pixelSize:ui.sm
                text:dialog.issue||(!dialog.busy&&dialog.receipt?.recovered?qsTr("The renderer stopped after saving. The PNG passed verification."):
                    win.installIssue.id===dialog.modelId?win.installIssue.message:
                    Number(seed.text)>4294967295?qsTr("Use a seed from 0 to 4294967295."):"")
            }
            Btn {
                objectName:"coverGenerate";Layout.fillWidth:true
                visible:!dialog.busy&&!dialog.installing
                enabled:!picker.pending&&!!dialog.entry&&(dialog.ready?dialog.valid:dialog.entry.ready||!win.installingId)
                symbol:dialog.ready?"wand-sparkles":dialog.entry?.ready?"check":"download"
                hint:dialog.ready?"Ctrl+Enter":""
                kind:dialog.take?"outline":"primary"
                text:dialog.entry?.deviceError?qsTr("Choose device"):dialog.ready?(dialog.takes.some(t=>!t.custom)?qsTr("Generate another"):qsTr("Generate cover")):
                    dialog.entry?.ready?qsTr("Enable %1").arg(ui.model(dialog.modelId)):qsTr("Set up %1").arg(ui.model(dialog.modelId))
                onClicked:{
                    if(dialog.entry.deviceError)settingsDialog.showDevice(dialog.modelId)
                    else if(dialog.ready)dialog.run()
                    else if(dialog.entry.ready)backend.request({op:"setModelEnabled",model:dialog.modelId,enabled:true})
                    else modelInstallDialog.show(dialog.entry)
                }
            }
            RowLayout {
                Layout.fillWidth:true;visible:dialog.busy||dialog.installing
                ColumnLayout {
                    Layout.fillWidth:true;spacing:ui.px(6)
                    Txt {
                        Layout.fillWidth:true;color:ui.active;font.pixelSize:ui.sm
                        text:(dialog.busy?ui.stage(dialog.stage):win.installProgress.detail||qsTr("Checking installation"))+
                            (bar.amount?"  ·  "+Math.floor(100*bar.amount)+"%":"")
                    }
                    Rectangle {
                        id:bar
                        readonly property real amount:dialog.busy?dialog.fraction:win.installProgress.total?
                            Math.min(1,win.installProgress.received/win.installProgress.total):0
                        Layout.fillWidth:true;implicitHeight:ui.px(4);radius:height;color:ui.line
                        Rectangle {width:bar.amount*parent.width;height:parent.height;radius:height;color:ui.accent}
                    }
                }
                Btn {
                    objectName:"coverStop";symbol:"square";kind:"outline"
                    hint:dialog.busy?qsTr("Stop generation"):qsTr("Cancel setup")
                    enabled:dialog.busy||!win.cancelingInstall
                    onClicked:if(dialog.busy)dialog.stop();else{win.cancelingInstall=true;backend.request({op:"cancelInstall"})}
                }
            }
        }
    }
    Divider {Layout.fillWidth:true}
    Txt {
        Layout.fillWidth:true;wrapMode:Text.Wrap;elide:Text.ElideNone
        color:ui.muted;font.pixelSize:ui.sm
        text:dialog.take?.custom?qsTr("The library keeps a square copy. Your original image stays unchanged."):
            qsTr("Each take saves a PNG in your Artwork folder. Only the cover you choose is applied.")
    }
}
