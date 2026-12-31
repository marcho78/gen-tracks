pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window

Item {
    id:deskRoot
    readonly property Design ui: Design { followZoom: deskRoot.visible }
    objectName:"broadcastPage"
    readonly property var air:backend.broadcast
    readonly property var mic:air.inputs.mic
    readonly property var apps:air.inputs.desktop
    readonly property bool micOpen:mic.enabled&&!mic.muted
    readonly property bool appsOpen:apps.enabled&&!apps.muted
    readonly property bool hasInputs:mic.enabled||apps.enabled
    readonly property bool hasMusic:showQueue.hasSong&&!air.musicMuted
    readonly property bool videoFile:feed.mode==="video"
    readonly property var movie:feed.movie
    readonly property bool videoSound:videoFile&&movie.sound
    readonly property bool padsOnly:(!showQueue.hasSong||air.musicMuted)&&!showQueue.playing&&!micOpen&&!appsOpen&&!(videoSound&&sendsVideo)&&voiceBoard.ready
    readonly property bool hasAudio:hasMusic||micOpen||appsOpen||padsOnly||(videoSound&&sendsVideo)
    // A host break must never publish a stopped track's title or a
    // potentially private app/device name. Use generic input labels.
    readonly property bool spokenTrack:showQueue.playing&&showQueue.current?.meta.kind==="speech"
    readonly property bool speechBreak:showQueue.playing&&!!showQueue.engine.dj.break
    readonly property bool cueOnly:air.musicMuted&&showQueue.playing&&!!showQueue.engine.dj.voice
    readonly property bool inputsOnly:(air.musicMuted&&!spokenTrack)||(!showQueue.playing&&(micOpen||appsOpen||voiceOpen))||speechBreak
    readonly property var programTrack:inputsOnly?null:(showQueue.current||(!air.active?showQueue.first:null))
    readonly property var programMeta:programTrack?.meta||null
    readonly property string programTitle:programMeta?.title||(voiceOpen||speechBreak||cueOnly?qsTr("Voice-over"):micOpen?
        (appsOpen?qsTr("Microphone and desktop audio"):qsTr("Microphone")):
        appsOpen?qsTr("Desktop audio"):qsTr("Nothing playing"))
    readonly property string programDetail:[programMeta?.artist,programMeta?.genre].filter(Boolean).join("   ·   ")
    readonly property bool animate:win.motion&&(!inputsOnly&&showQueue.playing||micOpen||appsOpen||voiceOpen)
    readonly property bool visualizing:prepared&&animate&&(viewing||air.video)&&(!desktop||audioOnly)
    onVisualizingChanged:air.visualize(visualizing)
    readonly property var feed:air.feed
    readonly property var channels:Array.from(air.channels)
    readonly property var enabledChannels:channels.filter(c=>c.selected)
    readonly property bool sendsVideo:enabledChannels.some(c=>c.service!=="icecast")
    readonly property bool insecure:enabledChannels.some(c=>c.endpoint.startsWith("http:")||c.endpoint.startsWith("rtmp:"))
    readonly property bool viewing:visible&&win.visible&&win.visibility!==Window.Minimized&&!win.fullView
    readonly property bool voiceOpen:air.voiceId>0&&!air.privateVoice
    readonly property bool metering:prepared&&viewing&&(showQueue.playing||micOpen||appsOpen||voiceOpen||videoSound)&&!air.active
    property real monitorLevel:.72
    property real lastMonitor:.72
    readonly property real privateLevel:player.volume
    onPrivateLevelChanged:air.previewVolume(privateLevel)
    onMonitorLevelChanged:{
        if(monitorLevel>0)lastMonitor=monitorLevel
        air.monitorVolume(monitorLevel)
    }
    function muteMonitor(){monitorLevel=monitorLevel>0?0:lastMonitor}
    onMeteringChanged:air.previewAudio(metering)
    readonly property bool audioWarning:air.active&&(air.streamMuted||air.silent)
    readonly property string warningText:air.streamMuted?qsTr("Stream muted"):qsTr("No signal")
    readonly property bool desktop:feed.mode==="screen"||feed.mode==="area"
    readonly property bool audioOnly:air.active&&!air.video
    readonly property bool stacked:panels.columns===1
    readonly property bool atTargets:viewport.contentY>targets.y*.60
    readonly property bool hasCover:!!String(feed.cover)
    readonly property bool canDrop:viewing&&!win.modalOpen&&!(air.active&&desktop)
    readonly property bool canDropVideo:canDrop&&!audioOnly
    readonly property bool canStart:!air.active&&!air.loading&&!movie.loading&&enabledChannels.length>0&&hasAudio&&
        !channels.some(c=>c.busy||c.selected&&!c.configured)&&(!sendsVideo||feed.ready)
    readonly property var sources:[
        {key:"party",label:qsTr("Party mode"),icon:"sparkles"},
        {key:"radio",label:qsTr("Radio"),icon:"radio"},
        {key:"cover",label:qsTr("Cover"),icon:"image"},
        {key:"video",label:qsTr("Video"),icon:"video"},
        {key:"screen",label:qsTr("Screen"),icon:"monitor"},
        {key:"area",label:qsTr("Area"),icon:"area"}
    ]
    readonly property var qualities:[
        {key:0,label:"720p  ·  4 Mbps",height:720,kbps:4000},
        {key:1,label:"1080p  ·  9 Mbps",height:1080,kbps:9000},
        {key:2,label:"720p  ·  2.5 Mbps",height:720,kbps:2500},
        {key:3,label:"720p  ·  6 Mbps",height:720,kbps:6000}
    ]
    readonly property var skins:[
        {id:"sleeve",name:qsTr("Sleeve"),poster:true},
        {id:"pulse",name:qsTr("Pulse"),poster:true},
        {id:"dusk",name:qsTr("Dusk"),poster:true}
    ].concat(listening.skins)
    readonly property var colors:({
        studio:["#333d67","#bcceff"],amp:["#384817","#d2ff57"],cassette:["#77321e","#ffb473"],
        orbit:["#124054","#7ae9f9"],horizon:["#502353","#ff9cec"],vinyl:["#204038","#aff1c2"]
    })
    property bool prepared:false
    // The on-air scene must never follow a private Party mode change.
    property string effect:listening.scenes[0].id
    property string skin:"sleeve"
    property int quality:0
    property bool titles:true
    property bool fillCover:false
    property bool loop:false
    property string name:"Gen Tracks Radio"
    readonly property string stationName:name.trim()||"Gen Tracks Radio"
    readonly property var scene:listening.scenes.find(s=>s.id===effect)||listening.scenes[0]
    readonly property var skinSpec:skins.find(s=>s.id===skin)||skins[0]
    readonly property var radioColors:colors[skinSpec.id]||colors.studio
    readonly property var preset:qualities[quality]
    readonly property string sourceName:feed.mode==="party"?scene.name:feed.mode==="radio"?skinSpec.name:
        sources.find(s=>s.key===feed.mode)?.label||""
    readonly property var saved:({
        effect:effect,skin:skin,quality:quality,titles:titles,fillCover:fillCover,
        queue:showQueue.saved,dj:showQueue.dj.saved,monitorLevel:monitorLevel,
        loop:loop,name:name,mode:desktop||videoFile?"party":feed.mode,
        loopVideo:movie.loop,fillVideo:movie.fill,videoGain:movie.gain,
        streamGain:air.streamGain,autoLevel:air.autoLevel,monitorId:backend.equalizer.monitorId,
        musicGain:air.musicGain,micGain:mic.gain,desktopGain:apps.gain,autoDuck:air.autoDuck,
        duckAmount:air.duckAmount,threshold:air.threshold,duckDesktop:air.duckDesktop,
        attack:air.attack,release:air.release,voiceGain:air.voiceGain
    })
    onSavedChanged:if(win.ready&&prepared)draftTimer.restart()
    function restore(p) {
        if(!p||air.active)return
        if(listening.scenes.some(s=>s.id===p.effect))effect=p.effect
        if(skins.some(s=>s.id===p.skin))skin=p.skin
        if(Number.isInteger(p.quality)&&qualities[p.quality])quality=p.quality
        titles=p.titles!==false
        loop=!!p.queue&&p.loop===true
        showQueue.restore(p.queue)
        showQueue.dj.restore(p.dj)
        if(Number.isFinite(p.monitorLevel))monitorLevel=Math.max(0,Math.min(1,p.monitorLevel))
        fillCover=!!p.fillCover
        movie.loop=p.loopVideo!==false
        movie.fill=!!p.fillVideo
        if(Number.isFinite(p.videoGain))movie.gain=p.videoGain
        if(typeof p.name==="string")name=p.name.slice(0,80)
        if(Number.isFinite(p.streamGain))air.streamGain=p.streamGain
        if(Number.isFinite(p.musicGain))air.musicGain=p.musicGain
        if(Number.isFinite(p.micGain))mic.gain=p.micGain
        if(Number.isFinite(p.desktopGain))apps.gain=p.desktopGain
        if(Number.isFinite(p.duckAmount))air.duckAmount=p.duckAmount
        if(Number.isInteger(p.attack))air.attack=p.attack
        if(Number.isInteger(p.release))air.release=p.release
        if(Number.isFinite(p.voiceGain))air.voiceGain=p.voiceGain
        if(Number.isInteger(p.threshold))air.threshold=p.threshold
        air.autoDuck=p.autoDuck!==false
        air.duckDesktop=p.duckDesktop===true
        air.autoLevel=p.autoLevel===true
        if(typeof p.monitorId==="string")backend.equalizer.monitorId=p.monitorId
        if(["party","radio","cover"].includes(p.mode))feed.choose(p.mode)
    }
    function db(value){
        const language=translator.language
        return (value>0?"+":"")+value.toLocaleString(Qt.locale(),"f",1)+" dB"
    }
    function serviceName(service) {
        return ({"icecast":"Icecast","youtube":"YouTube","x":"X"})[service]
    }
    function setup(channel){editor.edit(channel)}
    function showMixer(){
        viewport.cancelFlick()
        viewport.contentY=Math.max(0,Math.min(targets.y,viewport.contentHeight-viewport.height))
    }
    function jumpPanels(){
        if(!atTargets){showMixer();return}
        viewport.cancelFlick()
        viewport.contentY=0
    }
    function dropCover(path){
        feed.chooseCover(path)
        if(String(feed.cover)===String(path))feed.choose("cover")
    }
    function dropVideo(path){
        if(!canDropVideo)return
        if(air.active)win.ask(qsTr("Play this video on air?"),
            qsTr("The video will replace the current picture on YouTube and X. Its audio starts muted."),
            qsTr("Play on air"),()=>{if(viewing&&air.video&&!desktop)feed.chooseVideo(path)},false)
        else feed.chooseVideo(path)
    }
    function review(){
        if(!enabledChannels.length){viewport.contentY=0;return}
        if(canStart)check.open()
    }
    function start(){
        if(!canStart)return
        const needsPlay=hasMusic&&!showQueue.busy
        // An inputs-only or standalone movie confirmation must not include
        // speech from a rehearsal, even when the music channel is muted.
        if(!hasMusic&&showQueue.busy)showQueue.pause()
        if(!sendsVideo&&feed.sharing)feed.release()
        if(air.start(preset.height,preset.kbps,stationName)){
            check.close()
            if(needsPlay&&!showQueue.busy)showQueue.toggleCurrent()
            if(stacked)Qt.callLater(showMixer)
        }else check.close()
    }
    function showFeed(){
        if(!prepared)return
        if(viewing){
            air.loadProfiles()
            backend.equalizer.watchMonitors()
            if(audioWarning)Qt.callLater(showMixer)
        }else if(!air.active){
            voiceBoard.cleanup()
            air.closeInputs()
        }
        feed.view(viewing&&!audioOnly)
    }
    onViewingChanged:showFeed()
    readonly property bool live:air.active
    onLiveChanged:if(prepared){
        voiceBoard.cleanup()
        if(!live)showQueue.pause()
    }
    onAudioOnlyChanged:showFeed()
    Component { id:program;BroadcastScene {desk:deskRoot} }
    Component.onCompleted:{
        air.monitorVolume(monitorLevel)
        air.previewVolume(privateLevel)
        feed.prepare(program,win)
        prepared=true
        showFeed()
    }
    Connections {
        target:deskRoot.air
        function onFailed(text){win.notice(text,qsTr("Broadcast"),()=>win.go("broadcast"))}
        function onMeter(){
            if(deskRoot.air.silent&&!deskRoot.wasSilent)
                win.notice(qsTr("No audio is reaching listeners. Check playback."),qsTr("Broadcast"),()=>{
                    win.go("broadcast")
                    Qt.callLater(deskRoot.showMixer)
                })
            deskRoot.wasSilent=deskRoot.air.silent
        }
    }
    property bool wasSilent:false
    Connections {
        target:backend
        function onStationVideoPicked(url){deskRoot.dropVideo(url)}
    }
    Connections {
        target:deskRoot.movie
        function onFailed(message){win.notice(message)}
    }
    Connections {
        target:deskRoot.feed
        function onCoverError(message){win.notice(message)}
    }

    Flickable {
        id:viewport
        anchors.fill:parent
        boundsBehavior:Flickable.StopAtBounds
        clip:true
        contentWidth:width
        contentHeight:Math.max(panels.implicitHeight+ui.px(24),deskRoot.stacked?targets.y+height:0)
        ScrollBar.vertical:ScrollBar {policy:ScrollBar.AsNeeded}
        GridLayout {
            id:panels
            columns:viewport.width>=ui.px(780)?2:1
            width:Math.min(viewport.width-ui.px(10),ui.px(1630))
            rowSpacing:ui.px(18)
            columnSpacing:ui.px(22)
            BroadcastSources {
                desk:deskRoot
                visible:!deskRoot.audioOnly
                Layout.fillWidth:true
                Layout.preferredWidth:1
                Layout.alignment:Qt.AlignTop
            }
            ColumnLayout {
                visible:deskRoot.audioOnly
                Layout.fillWidth:true
                Layout.preferredWidth:1
                Layout.alignment:Qt.AlignTop
                spacing:ui.px(14)
                Loader {
                    active:deskRoot.audioOnly
                    Layout.fillWidth:true
                    Layout.preferredHeight:Math.min(ui.px(545),width*.64,deskRoot.height)
                    sourceComponent:BroadcastRadio {desk:deskRoot}
                }
                // Let the audio column size the pads before they choose a
                // column count when the last video destination disconnects.
                VoicePads {
                    Layout.minimumWidth:0
                    Layout.preferredWidth:1
                }
            }
            BroadcastTargets {
                id:targets
                desk:deskRoot
                Layout.alignment:Qt.AlignTop
                Layout.preferredWidth:panels.columns===1?1:Math.max(ui.px(318),Math.min(ui.px(444),panels.width*.36))
                Layout.fillWidth:panels.columns===1
            }
        }
    }

    BroadcastSetup { id:editor;desk:deskRoot }
    Modal {
        id:check
        objectName:"broadcastConfirm"
        heading:qsTr("Start broadcasting?")
        confirmText:deskRoot.air.streamMuted?qsTr("Go live muted"):qsTr("Go live")
        confirmIcon:"radio"
        targetWidth:ui.px(505)
        canAccept:deskRoot.canStart
        onAccepted:deskRoot.start()
        RowLayout {
            visible:deskRoot.hasMusic
            Layout.fillWidth:true
            Cover {meta:showQueue.first?.meta||null;edge:ui.px(46)}
            ColumnLayout {
                Layout.fillWidth:true;spacing:ui.px(3)
                Txt {
                    Layout.fillWidth:true
                    text:showQueue.first?.meta?.title||qsTr("Nothing playing")
                    font.weight:Font.DemiBold
                }
                Tagline {
                    Layout.fillWidth:true
                    text:qsTr("Broadcast queue")
                }
            }
        }
        Repeater {
            model:check.visible?[deskRoot.mic,deskRoot.apps]:[]
            delegate:RowLayout {
                required property var modelData
                readonly property bool voice:modelData===deskRoot.mic
                visible:modelData.enabled
                Layout.fillWidth:true
                Glyph {name:parent.voice?"mic":"monitor";tint:parent.modelData.muted?ui.muted:ui.orange}
                Txt {text:parent.voice?qsTr("Microphone"):qsTr("Desktop audio");font.weight:Font.DemiBold}
                Txt {
                    Layout.fillWidth:true
                    horizontalAlignment:Text.AlignRight
                    text:parent.modelData.muted?qsTr("Muted"):parent.modelData.label
                    color:parent.modelData.muted?ui.muted:ui.orange
                }
            }
        }
        Txt {
            visible:deskRoot.appsOpen&&deskRoot.apps.target==="all"
            Layout.fillWidth:true;wrapMode:Text.Wrap;color:ui.orange
            text:qsTr("Notifications and apps you open later will also be shared.")
        }
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap
            visible:deskRoot.sendsVideo&&deskRoot.videoFile
            color:deskRoot.videoSound?ui.orange:ui.soft
            text:deskRoot.videoSound?qsTr("The MP4 restarts from the beginning. Its audio joins every destination, including Icecast."):
                qsTr("The MP4 restarts from the beginning with its audio muted.")
        }
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap
            text:deskRoot.air.streamMuted?
                qsTr("Listeners will hear silence. Unlock On air and unmute to send audio."):
                deskRoot.padsOnly?qsTr("Music is muted. Listeners will hear silence until you play a voice drop on air or open an input."):
                !deskRoot.hasMusic?qsTr("Only the active inputs will go live. On air will lock at %1.").arg(deskRoot.db(deskRoot.air.streamGain)):
                qsTr("On air will lock at %1. The broadcast queue will play even if the monitor is muted. Private previews stay off air.").arg(deskRoot.db(deskRoot.air.streamGain))
            color:deskRoot.air.streamMuted||deskRoot.padsOnly?ui.orange:ui.soft
        }
        Repeater {
            model:check.visible?deskRoot.enabledChannels:[]
            delegate:RowLayout {
                required property var modelData
                Layout.fillWidth:true
                Glyph {name:modelData.service==="icecast"?"headphones":"monitor";tint:ui.active}
                Txt { text:deskRoot.serviceName(modelData.service);font.weight:Font.Bold }
                Txt {
                    Layout.fillWidth:true
                    horizontalAlignment:Text.AlignRight
                    text:modelData.service==="icecast"?qsTr("Audio only")+"  ·  MP3":deskRoot.sourceName+"  ·  "+deskRoot.preset.label
                    color:ui.soft
                }
            }
        }
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap
            visible:deskRoot.desktop&&deskRoot.sendsVideo
            color:ui.orange
            text:qsTr("Everything in the preview, including notifications, will be shared. Check your screen before starting.")
        }
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap
            visible:deskRoot.insecure
            color:ui.orange
            text:qsTr("An unencrypted connection can expose your key and stream. Use HTTPS or RTMPS when available.")
        }
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap
            visible:deskRoot.sendsVideo
            text:qsTr("Check visibility and start the event on YouTube or X if required. A connected encoder can still be in preview.")
            color:ui.muted;font.pixelSize:ui.sm
        }
    }
}
