pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Modal {
    id:dialog
    objectName:"changeDialog"
    heading:qsTr("Extend or replace")
    targetWidth:ui.px(636)
    property int trackId:0
    property string modelId:""
    property var optionsOverride:null
    property int count:1
    property int destination:0
    property bool extend:true
    property int start:0
    property int stop:0
    property real added:15
    property bool keepEnding:false
    property int insertAt:0
    property bool vocal:false
    property bool pending:false
    readonly property var track:win.findTrack(trackId)
    readonly property var compatible:win.models.filter(m=>ui.supportsSection(m))
    readonly property bool stableAudio:ui.stableAudio(modelId)
    readonly property bool inserting:extend&&stableAudio&&keepEnding
    onCompatibleChanged:if(visible&&!compatible.some(m=>m.id===modelId))selectModel(compatible[0]?.id||"")
    function selectModel(id) {
        modelId=id
        optionsOverride=null
    }
    readonly property var sound:engine.item
    readonly property bool playing:!!sound&&sound.playing
    readonly property real duration:track?track.duration:0
    readonly property int ticks:Math.floor(duration*10+0.00001)
    readonly property real extra:extend?added:0
    readonly property real first:extend?Math.max(0,(inserting?insertAt/10:duration)-10):start/10
    readonly property real last:inserting?Math.min(duration,insertAt/10+10):extend?duration:stop/10
    readonly property int maxSection:compatible.find(m=>m.id===modelId)?.maxSection??90
    readonly property int maxAdded:Math.min(maxSection,Math.floor(600.001-duration))
    readonly property real span:extend?added:last-first
    readonly property var settings:optionsOverride||(backend.status.options&&backend.status.options.tuning[modelId])||null
    readonly property string warning:{
        if(!track)return ""
        if(!compatible.length)return qsTr("Enable ACE-Step or Stable Audio 3 to edit sections.")
        if(duration<3||duration>600.001)return qsTr("Choose a track between 3 seconds and 10 minutes.")
        if(extend&&maxAdded<3)return qsTr("The new track must fit within 10 minutes.")
        if(span<2.99999||span>maxSection+0.00001)return qsTr("Select 3 to %1 seconds.").arg(maxSection)
        if(!extend&&duration-span<0.99999)return qsTr("Leave at least one second of the original for context.")
        const genre=(track.meta.genre||"").trim()
        const caption=instructions.text.trim()
        const together=ui.musicCaption(caption,genre)
        if(stableAudio&&vocal)return qsTr("Turn off Include lyrics or choose ACE-Step.")
        if(stableAudio?Array.from(caption).length>2000:Array.from(together).length>511)return qsTr("Shorten the description to fit the model.")
        if(vocal&&words.text.length>4095)return qsTr("Keep lyrics under 4,096 characters.")
        return ""
    }
    function show(t) {
        win.stopMonitor()
        if(player.playing)player.sound.pause()
        trackId=t.id
        destination=compose.destination
        count=1;pending=false
        selectModel(compatible.find(m=>m.id===t.recipe.model)?.id||compatible[0]?.id||"")
        extend=maxAdded>=3
        added=Math.max(3,Math.min(15,maxAdded))
        keepEnding=false
        insertAt=Math.max(10,ticks-Math.min(220,Math.floor(ticks/2)))
        const range=Math.min(Math.max(30,Math.round(ticks/3)),200)
        start=Math.max(0,Math.floor((ticks-range)/2))
        stop=Math.min(ticks,start+range)
        instructions.text=t.recipe.prompt||""
        vocal=!t.recipe.instrumental&&!!t.recipe.lyrics
        words.text=t.recipe.lyrics||""
        nameField.text=""
        open()
    }
    function listen(){
        if(playing){sound.pause();return}
        sound.begin(track,first/duration)
    }
    function send(genre) {
        if(!canAccept||!settings)return
        pending=true
        const m=track.meta
        const recipe={
            parent:trackId,model:modelId,
            change:inserting?{mode:"insert",at:insertAt/10,seconds:added}:
                extend?{mode:"extend",seconds:added}:{mode:"replace",start:first,end:last},
            title:nameField.text.trim()||nameField.placeholderText,prompt:instructions.text.trim(),
            genre:genre,lyrics:vocal?words.text:"",instrumental:!vocal,language:track.recipe.language||"en",
            bpm:m.bpm>=30&&m.bpm<=300?m.bpm:0,key:m.key.length<20?m.key:"",
            settings:Object.assign({},settings,{thinking:false})
        }
        win.chooseDestination(destination)
        backend.request({op:"generate",recipe:recipe,count:count,compare:[],playlist:destination||null})
    }
    confirmText:pending?qsTr("Adding…"):!compatible.length?qsTr("Local models"):qsTr("Generate")
    confirmIcon:!compatible.length?"layers":"sparkles"
    protect:pending
    canAccept:!!track&&!pending&&(!compatible.length||!warning&&!!modelId&&!!settings&&!!instructions.text.trim()&&(!vocal||!!words.text.trim()))
    onAccepted:if(!compatible.length)settingsDialog.show(1);else genreReview.check(instructions.text,track.meta.genre,choice=>win.checkDevices([modelId],()=>send(choice)))
    onAboutToHide:if(sound)sound.stop()
    onOpened:if(!instructions.text)instructions.editor.forceActiveFocus()
    onClosed:trackId=0
    onFirstChanged:if(playing)sound.pause()
    onLastChanged:if(playing)sound.pause()
    Loader{id:engine;visible:false;active:dialog.visible;source:"AudioEngine.qml"}
    Binding{target:dialog.sound;property:"level";when:!!dialog.sound;value:player.volume}
    Connections{
        target:dialog.sound;ignoreUnknownSignals:true
        function onErrorMessage(message){win.error(message)}
        function onPositionChanged(){if(dialog.playing&&dialog.sound.position>=dialog.last)dialog.sound.pause()}
    }
    Connections {
        target:backend
        function onFailed(message){dialog.pending=false}
        function onEventReceived(e){
            if(e.event==="enqueued"&&dialog.pending){dialog.pending=false;dialog.close()}
        }
    }
    Txt {
        visible:!dialog.compatible.length
        Layout.fillWidth:true;wrapMode:Text.Wrap;font.pixelSize:ui.sm;color:ui.orange
        text:dialog.warning
    }
    RowLayout {
        Layout.fillWidth:true;spacing:ui.px(11)
        Cover{edge:ui.px(43);meta:dialog.track?dialog.track.meta:null}
        Field{
            id:nameField;objectName:"changeTitle";maximumLength:165;Layout.fillWidth:true
            placeholderText:dialog.track?dialog.track.meta.title.slice(0,125)+" · "+(dialog.extend?qsTr("Extended"):qsTr("Reworked")):""
        }
        Txt{
            text:ui.time(dialog.duration+dialog.extra)
            font.pixelSize:ui.px(18);font.weight:Font.DemiBold;color:ui.active
        }
    }
    RowLayout {
        Layout.fillWidth:true
        Btn{
            Layout.fillWidth:true;Layout.preferredWidth:1
            objectName:"extendMode";symbol:"list-end"
            text:qsTr("Extend ending");active:dialog.extend;outlined:active
            onClicked:dialog.extend=true
        }
        Btn{
            Layout.fillWidth:true;Layout.preferredWidth:1
            objectName:"replaceMode";symbol:"replace"
            text:qsTr("Replace section");active:!dialog.extend;outlined:active
            onClicked:dialog.extend=false
        }
    }
    Item {
        Layout.fillWidth:true;implicitHeight:ui.px(72)
        Wave{
            id:region
            objectName:"changeWave"
            anchors.left:parent.left
            width:parent.width-(dialog.extend&&!dialog.inserting?Math.max(parent.width*0.12,parent.width*dialog.added/Math.max(1,dialog.duration+dialog.extra)):0)
            height:parent.height
            samples:dialog.track?dialog.track.wave:""
            progress:dialog.playing&&dialog.duration?dialog.sound.position/dialog.duration:0
            resting:ui.alpha(ui.active,0.47)
            enabled:!dialog.extend||dialog.inserting
            onSeek:at=>{
                const point=Math.round(at*dialog.ticks)
                if(dialog.inserting)dialog.insertAt=Math.max(10,Math.min(dialog.ticks-10,point))
                else if(Math.abs(dialog.start-point)<=Math.abs(dialog.stop-point))dialog.start=Math.max(0,Math.min(dialog.stop-1,point))
                else dialog.stop=Math.max(dialog.start+1,Math.min(dialog.ticks,point))
            }
            Rectangle{
                visible:dialog.inserting
                width:3;height:parent.height;color:ui.active;radius:2
                x:(region.width-width)*dialog.insertAt/Math.max(1,dialog.ticks)
            }
            Rectangle{
                visible:!dialog.extend
                x:region.width*dialog.start/Math.max(1,dialog.ticks)
                width:region.width*(dialog.stop-dialog.start)/Math.max(1,dialog.ticks)
                height:parent.height;color:ui.selected;border.color:ui.active;radius:ui.radius
                Rectangle{width:3;height:parent.height;color:ui.active;radius:2}
                Rectangle{anchors.right:parent.right;width:3;height:parent.height;color:ui.active;radius:2}
            }
        }
        Rectangle {
            visible:dialog.extend&&!dialog.inserting
            anchors.left:region.right;anchors.right:parent.right;height:parent.height
            color:ui.selected;border.color:ui.active;radius:ui.radius
            Txt{anchors.centerIn:parent;color:ui.active;font.weight:Font.DemiBold;text:"+"+ui.time(dialog.extra)}
        }
    }
    RowLayout {
        Layout.fillWidth:true;spacing:ui.px(9)
        Btn{
            objectName:"listenRegion";symbol:dialog.playing?"pause":"play";solid:true;kind:"outline"
            hint:qsTr("Preview source")
            text:dialog.inserting?qsTr("Preview source"):dialog.extend?qsTr("Preview ending"):""
            onClicked:dialog.listen()
        }
        Item{Layout.fillWidth:true}
        Btn{
            objectName:"extendToFive"
            visible:dialog.extend&&dialog.duration>=3&&300-dialog.duration>=3&&300-dialog.duration<=dialog.maxAdded
            text:"5:00";hint:qsTr("Extend to five minutes")
            active:Math.abs(dialog.duration+dialog.added-300)<0.00001
            onClicked:{
                dialog.added=300-dialog.duration
                dialog.keepEnding=dialog.stableAudio
            }
        }
        Tagline{visible:dialog.extend;text:qsTr("Add seconds")}
        StepBox{
            objectName:"addTime";visible:dialog.extend;label:qsTr("Add seconds")
            value:Math.round(dialog.added);low:3;high:Math.max(3,dialog.maxAdded);onEdited:n=>dialog.added=n
        }
        Tagline{visible:!dialog.extend;text:qsTr("Start (s)")}
        StepBox{
            objectName:"regionStart";visible:!dialog.extend;label:qsTr("Start time")
            value:dialog.start;decimals:1;low:0;high:Math.max(0,dialog.stop-1);onEdited:n=>dialog.start=n
        }
        Tagline{visible:!dialog.extend;text:qsTr("End (s)")}
        StepBox{
            objectName:"regionEnd";visible:!dialog.extend;label:qsTr("End time")
            value:dialog.stop;decimals:1;low:dialog.start+1;high:dialog.ticks;onEdited:n=>dialog.stop=n
        }
    }
    RowLayout {
        Layout.fillWidth:true;spacing:ui.px(9)
        visible:dialog.extend&&dialog.stableAudio
        Flip {
            objectName:"keepEnding";Layout.fillWidth:true
            text:qsTr("Keep original ending")
            on:dialog.keepEnding
            onToggledTo:checked=>dialog.keepEnding=checked
        }
        Tagline{visible:dialog.inserting;text:qsTr("Insert at (s)")}
        StepBox{
            objectName:"insertAt";visible:dialog.inserting;label:qsTr("Insert at (s)")
            value:dialog.insertAt;decimals:1;low:10;high:Math.max(10,dialog.ticks-10);onEdited:n=>dialog.insertAt=n
        }
    }
    Memo{
        id:instructions;objectName:"changePrompt";Layout.fillWidth:true;implicitHeight:ui.px(88)
        placeholder:qsTr("Describe the new section, instruments and transition…")
    }
    Flip {
        Layout.fillWidth:true;objectName:"regionVocals"
        enabled:!dialog.stableAudio||dialog.vocal
        text:qsTr("Include lyrics");on:dialog.vocal;onToggledTo:v=>dialog.vocal=v
    }
    Memo {
        id:words;visible:dialog.vocal;Layout.fillWidth:true
        placeholder:qsTr("Lyrics for this section")
    }
    Divider{Layout.fillWidth:true}
    RowLayout {
        Layout.fillWidth:true
        Pick{
            objectName:"changeModel";value:dialog.modelId;placeholder:qsTr("Choose a model")
            items:dialog.compatible.map(m=>({key:m.id,label:m.name,icon:ui.modelIcon(m.id),color:ui.modelColor(m.id)}))
            Layout.maximumWidth:dialog.width*0.43
            onSelected:k=>dialog.selectModel(k)
        }
        Btn{
            objectName:"changeSettings";symbol:"sliders-horizontal";hint:qsTr("Model settings");enabled:!!dialog.settings
            onClicked:tuningDialog.forSection(dialog.modelId,dialog.settings)
        }
        Item{Layout.fillWidth:true}
        Tagline{text:qsTr("Tracks")}
        StepBox{objectName:"changeCount";label:qsTr("Tracks");value:dialog.count;onEdited:n=>dialog.count=n}
    }
    RowLayout {
        Layout.fillWidth:true
        Tagline {text:qsTr("Add finished tracks to")}
        Pick {
            objectName:"changeDestination"
            Layout.fillWidth:true;value:dialog.destination;items:win.destinations
            onSelected:key=>dialog.destination=key
        }
    }
    Txt {
        visible:!!dialog.compatible.length
        Layout.fillWidth:true;wrapMode:Text.Wrap;font.pixelSize:ui.sm
        color:dialog.warning?ui.orange:ui.muted
        text:dialog.warning||qsTr("Each result is a new version. The source track stays in your library.")
    }
}
