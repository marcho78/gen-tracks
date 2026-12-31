pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1380
    height: 900
    minimumWidth: 600
    minimumHeight: 440
    visible: true
    title: "Gen Tracks"
    font.family: ui.family
    font.pixelSize: ui.body
    color: ui.base
    background: Rectangle { color: ui.base }
    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: ui.accent
    Material.background: ui.modal
    Material.foreground: ui.ink
    Design { id: ui }
    Listening {id:listening;onEdited:draftTimer.restart()}
    AutoDj {id:autoDj}
    BroadcastQueue {id:showQueue}
    property int operation:10000
    readonly property bool rtl: translator.rtl
    readonly property string layoutMode: appearance.layout
    readonly property bool compactLayout: layoutMode==="compact"
    readonly property bool rail: compactLayout||width < ui.px(1010)
    readonly property bool narrowWindow: width < Math.max(720,ui.px(720))
    readonly property bool compactHeight: compactLayout||height < Math.max(610,ui.px(610))
    readonly property bool shortWindow: compactHeight||height < Math.max(745,ui.px(745))
    readonly property bool tallWindow: !compactLayout&&height >= ui.px(970)
    readonly property bool wide: width >= ui.px(1550)
    readonly property int headerHeight: ui.barHeight(compactHeight?52:shortWindow?66:tallWindow?96:84)
    readonly property int gutter: ui.px(narrowWindow?14:rail?20:wide?42:34)
    readonly property var tracks: backend.library.tracks || []
    readonly property var availableTracks: tracks.filter(t=>!t.meta.trashed)
    readonly property var activeTracks: availableTracks.filter(t=>t.meta.review!=="archive")
    readonly property var trackMap: {
        const map={}
        for(const t of tracks)map[t.id]=t
        return map
    }
    readonly property int favoriteCount: activeTracks.filter(t=>t.meta.favorite).length
    readonly property var playlists: backend.library.playlists || []
    readonly property var manualPlaylists: playlists.filter(p=>!p.rule)
    readonly property var destinationList: manualPlaylists.find(p=>p.id===compose.destination)||null
    readonly property var destinations: [{key:0,label:qsTr("Library only"),icon:"library"}]
        .concat(manualPlaylists.map(p=>({key:p.id,label:p.name,icon:p.mix?"disc-3":"list-music"})))
    property string albumName: ""
    readonly property var albums: {
        const map=Object.create(null)
        for(const t of activeTracks) {
            if(!t.meta.album)continue
            if(!map[t.meta.album])map[t.meta.album]=[]
            map[t.meta.album].push(t)
        }
        return map
    }
    function openAlbum(name) {
        albumName=name
        go("album")
    }
    readonly property var presets: backend.library.presets || []
    readonly property var playlist: playlists.find(p=>p.id===playlistId) || null
    readonly property var localCatalog: backend.status.models || []
    readonly property var artModels: backend.status.artworkModels || []
    readonly property var artPrefs: backend.status.artwork || ({model:"flux",automatic:false})
    readonly property var defaultArt: artModels.find(m=>m.id===artPrefs.model)
    readonly property var coverJob: backend.queue.cover || null
    readonly property bool coverRendering:!!coverJob&&coverJob.stage!=="queued"
    property var warm:({model:"",state:"idle"})
    property int warmLeft:0
    Timer {interval:1000;repeat:true;running:win.warmLeft>0;onTriggered:win.warmLeft--}
    function configureArt(id,automatic) {
        backend.request({op:"coverPreferences",preferences:{model:id,automatic:automatic}})
    }
    readonly property var models: localCatalog.filter(m=>ui.usableLocal(m))
    readonly property var referenceModels: models.filter(m=>ui.supportsReference(m))
    property string installingId:""
    property var installProgress:({})
    property var installIssue:({})
    property bool cancelingInstall:false
    property var updates:({})
    property bool checkingUpdates:false
    property double updateTime:0
    readonly property bool updateReady:!!updates.managed&&updates.phase==="ready"
    readonly property bool hasUpdate:updateReady||(!!updates.managed&&(updates.phase==="available"||
        (updates.phase==="error"&&!!updates.latest)))
    property int updatePercent:-1
    readonly property bool downloadingUpdate:updatePercent>=0
    readonly property string updateProgressLabel:updatePercent>0?
        qsTr("Downloading %1%").arg(updatePercent):qsTr("Downloading…")
    readonly property string updateTitle:updateReady?qsTr("Update ready"):qsTr("Update available")
    readonly property string updateVersion:{
        const tag=updates.latest||""
        const parts=tag.split("-build.")
        return parts.length===2?parts[0]+"  ·  "+qsTr("Build %1").arg(parts[1]):tag
    }
    function showUpdates(){
        if(toast.updateNotice)toast.requested=false
        settingsDialog.show(4)
    }
    function updateApp(request) {
        if(checkingUpdates || !updates.managed)return
        checkingUpdates=true
        backend.request({op:"updates",request:request})
    }
    // A long studio session can pick up a release, even if the app is kept
    // open for days. Inactive windows never wake up to query GitHub.
    readonly property bool refreshUpdates:!!updates.automatic&&!checkingUpdates&&
        updates.phase!=="ready"&&(updates.phase!=="error"||updates.reason==="network"||updates.reason==="busy")
    onActiveChanged:if(active&&updateTime&&refreshUpdates&&Date.now()-updateTime>=3600000)updateApp("download")
    Timer {
        interval:3600000;repeat:true
        running:win.active&&win.refreshUpdates
        onTriggered:win.updateApp("download")
    }
    function useLocal(id) {
        const item=models.find(m=>m.id===id)
        if(!item)return
        if(referenceDialog.visible){
            if(ui.supportsReference(item))referenceDialog.modelId=id
            return
        }
        if(changeDialog.visible){
            if(ui.supportsSection(item))changeDialog.selectModel(id)
            return
        }
        if(djDialog.visible){djDialog.chooseModel(id);return}
        if((!compose.reference||ui.supportsReference(item))&&(compose.instrumental||!ui.stableAudio(id)))compose.selectModel(id)
    }
    readonly property var cloudModels: backend.status.cloud||[]
    readonly property var allModels: localCatalog.concat(cloudModels)
    readonly property int modelCount: models.length
    CloudState {id:accounts}
    readonly property var genres: [...new Set(activeTracks.map(t=>t.meta.genre).filter(Boolean))].sort()
    readonly property var genreChoices: [...new Set(genres.concat(["Acoustic Folk","Afrobeats","Ambient","Blues","Cinematic","Classical","Country","Dance","Disco","Drum & Bass","EDM","Electronic","Funk","Hip-Hop","House","Indie Rock","Jazz","Latin","Lo-Fi","Metal","Neo-Soul","Pop","Progressive House","R&B","Reggae","Rock","Soul","Synthwave","Techno","Trance","Trap"]))].sort()
    readonly property var jobs: backend.queue.jobs || []
    readonly property var pending: jobs.filter(j=>j.state==="queued"||j.state==="running"||j.state==="canceling")
    readonly property var running: pending.find(j=>j.state!=="queued") || null
    readonly property bool paused: !!backend.queue.paused
    readonly property bool isCollection: ["studio","all","favorites","history","trash","playlist","review","album","media"].includes(page)
    readonly property var selected: trackMap[selectedId] || player.current
    readonly property bool workspacePage:page==="podcast"||page==="broadcast"
    readonly property bool inspectorVisible: wide && showPanel && !!selected && page!=="trash" && page!=="media" && !workspacePage
    readonly property string heading: page==="album"?albumName:page==="albums"?qsTr("Albums"):page==="playlist" ? (playlist ? playlist.name : qsTr("Playlist")) :
        ({"studio":qsTr("Studio"),"podcast":qsTr("Podcast"),"queue":qsTr("Queue"),"broadcast":qsTr("Broadcast"),"all":qsTr("All tracks"),"favorites":qsTr("Favorites"),"media":qsTr("Media manager"),
          "review":qsTr("Review"),"history":qsTr("Recently played"),"trash":qsTr("Trash"),"prompts":qsTr("Saved prompts")})[page] || ""
    property string page: "studio"
    property int playlistId: 0
    readonly property bool manualPage:page==="playlist"&&!!playlist&&!playlist.rule
    property bool composingHere:false
    property int selectedId: 0
    property var recentPlays: ({})
    readonly property var defaultAppearance: ({accentStyle:"system", layout:"classic", density:0, zoom:0, rounded:false, motion:true})
    property var savedAppearance: defaultAppearance
    property var previewAppearance: null
    readonly property var appearance: previewAppearance || savedAppearance
    readonly property var zoomLevels: [70,80,90,100,110,120]
    readonly property int interfaceZoom: appearance.zoom||ui.fitPercent
    readonly property string accentStyle: appearance.accentStyle
    readonly property int density: appearance.density
    readonly property bool rounded: appearance.rounded
    readonly property bool motion: appearance.motion
    property bool showPanel: true
    property bool gridMode: false
    property int dialogDepth: 0
    property bool ready: false
    property bool allowExit: false
    property string loadMessage: ""
    property bool fullView:false
    property bool party:false
    property bool returnToStage:false
    property bool returnToMini:false
    property bool visualizer:true
    property int priorVisibility:Window.Windowed
    readonly property bool modalOpen: dialogDepth>0 || options.visible || fullView
    function showStage(asParty=false,list=null) {
        if(!player.current||(fullView&&!asParty))return
        stopMonitor()
        returnToStage=fullView
        if(!fullView){
            returnToMini=miniPlayer.visible
            miniPlayer.hide()
            priorVisibility=visibility===Window.Minimized?Window.Windowed:visibility
        }
        party=asParty
        fullView=true
        showFullScreen()
        requestActivate()
        if(party&&list&&(player.sourcePlaylist!==list.id||!player.order.includes(player.idNow))) {
            const songs=list.members.map(id=>trackMap[id]).filter(t=>autoDj.active?autoDj.song(t):t&&!t.meta.trashed&&t.meta.review!=="archive")
            if(songs.length)player.play(player.firstIn(songs,list.id),0,songs,list.id)
        } else if(party&&!player.playing)player.toggleCurrent()
    }
    function toggleParty(){
        if(party&&returnToStage){
            returnToStage=false
            party=false
        } else if(party)leaveStage()
        else showStage(true)
    }
    function leaveStage(){
        if(!fullView)return
        fullView=false
        party=false
        returnToStage=false
        visibility=priorVisibility
        body.forceActiveFocus()
        if(returnToMini&&player.current)miniPlayer.toggle()
        returnToMini=false
    }
    // Local meters share the player's FFT. The broadcast analyzes its mix
    // separately so a mic or a muted song never changes the local meters.
    readonly property bool meters: (visible&&visibility!==Window.Minimized&&
        ((fullView&&(party?motion:visualizer)&&!dialogDepth)||(equalizerDialog.visible&&motion)))
        ||(miniPlayer.visible&&miniPlayer.visibility!==Window.Minimized&&miniPlayer.meters)
    readonly property var spectrumSource:player.sound?.playback||null
    onSpectrumSourceChanged:backend.spectrum.observe(spectrumSource)
    onMetersChanged:{
        backend.equalizer.visualize(meters)
        backend.spectrum.listen(meters)
    }
    readonly property bool typing: !!activeFocusItem && (activeFocusItem instanceof TextInput || activeFocusItem instanceof TextEdit)
    readonly property bool freeKeys: !modalOpen && !typing

    // A tab stop can be inside a scrolled page or dialog. Reveal it after
    // focus has settled, without pulling the view back on mouse clicks.
    onActiveFocusItemChanged:Qt.callLater(revealFocus)
    function revealFocus(){
        const field=win.activeFocusItem
        if(!field||!(field.focusReason===Qt.TabFocusReason||field.focusReason===Qt.BacktabFocusReason))return
        for(let view=field.parent;view;view=view.parent){
            if(!(view instanceof Flickable)||!view.clip||view.contentHeight<=view.height)continue
            const y=field.mapToItem(view,0,0).y
            const shift=y<0?y:Math.max(0,y+Math.min(field.height,view.height)-view.height)
            if(shift){
                view.cancelFlick()
                view.contentY=Math.max(view.originY,Math.min(view.contentY+shift,view.originY+view.contentHeight-view.height))
            }
        }
    }

    // A short, optional preview of the running Flash take. It has no
    // library identity and must never be entered in listening history.
    property var liveClip:null
    readonly property var monitor:liveSound.item
    readonly property bool monitoring:!!monitor && monitor.playing
    function stopMonitor(){ if(monitor)monitor.stop() }
    function toggleMonitor(){
        if(!liveClip)return
        if(monitoring){stopMonitor();return}
        if(player.playing)player.sound.pause()
        liveSound.active=true
        if(monitor)monitor.begin(liveClip,0)
    }
    Loader {id:liveSound;active:false;source:"AudioEngine.qml";visible:false}
    Binding {target:win.monitor;property:"level";value:player.volume;when:!!win.monitor}
    Connections {
        target:win.monitor
        ignoreUnknownSignals:true
        function onErrorMessage(message){win.notice(qsTr("Preview unavailable. The full track will appear in your library."))}
    }
    onRunningChanged:{
        if(liveClip && (!running || liveClip.id!==running.id || running.state==="canceling")){
            stopMonitor()
            liveClip=null
            liveSound.active=false
        }
    }
    function findTrack(id) { return trackMap[id] || null }
    function isCoverFile(event) {
        return event.hasUrls&&event.urls.length===1&&/\.(png|jpe?g|webp)$/i.test(String(event.urls[0]))
    }
    function chooseDestination(id) {
        const list=manualPlaylists.find(p=>p.id===id)
        compose.destination=list?list.id:0
        if(manualPage&&playlistId!==compose.destination) {
            if(list)go("playlist",list.id)
            else go("studio")
        }
    }
    function createTrack() {
        if(manualPage) {
            compose.destination=playlistId
            composingHere=true
        } else if(page!=="studio")go("studio")
        compose.focusPrompt()
    }
    function mixTracks(list) {
        return (list?.members||[]).filter(id=>{
            const t=trackMap[id]
            return t&&!t.dj&&!t.meta.kind&&!t.meta.trashed&&t.meta.review!=="archive"
        })
    }
    function createSet() {
        if(manualPage&&mixTracks(playlist).length>=2)playlistMix.show(playlist)
        else djDialog.show()
    }
    function go(tab,listId) {
        const target=tab==="playlist"?manualPlaylists.find(p=>p.id===listId):null
        const keepEditor=composingHere&&manualPage
        body.forceActiveFocus()
        if(page!==tab || listId!==playlistId) {
            search.text=""
            collection.reset()
        }
        page=tab
        playlistId=listId || 0
        if(page==="playlist") collection.sortMode="position"
        composingHere=!!target&&(keepEditor||(!target.members.length&&!target.mix&&
            !jobs.some(j=>j.dj_set&&j.playlist===target.id)))
        if(target)compose.destination=target.id
    }
    function searchNow() {
        if((!isCollection&&page!=="prompts")||page==="studio")go("all")
        search.forceActiveFocus()
        search.selectAll()
    }
    readonly property var reviewTarget: {
        if(!isCollection || collection.bin)return null
        if(page==="media")return collection.chosen.length?collection.chosen:null
        if(collection.choosing)return collection.chosen.length?collection.chosen:null
        if(!collection.rows.length)return null
        const chosen = collection.ids.includes(selectedId) ? selectedId : collection.rows[0].id
        return [chosen]
    }
    function mark(ids,fields) {
        if(!ids || !ids.length)return
        if(ids.length===1 && !collection.choosing)backend.request({op:"edit",id:ids[0],fields:fields})
        else backend.request({op:"edit",ids:ids,fields:fields})
    }
    function favorite(track) {
        if(track)backend.request({op:"edit",id:track.id,fields:{favorite:!track.meta.favorite}})
    }
    function inspect(track){
        if(!track)return
        selectedId=track.id
        if(wide && page!=="media" && !track.meta.trashed)showPanel=true
        else infoDialog.open()
    }
    function toggleInspector() {
        if(wide&&page!=="media")showPanel=!showPanel
        else if(selected) infoDialog.open()
    }
    function ask(title,message,action,fn,danger=true) {
        confirm.heading=title
        confirm.message=message
        confirm.confirmText=action
        confirm.run=fn
        confirm.danger=danger
        confirm.open()
    }
    function notice(message,action="",handler=null) {
        toast.updateNotice=false
        toast.message=message
        toast.action=action
        toast.fn=handler
        toast.requested=true
        if(toast.visible)toastTimer.restart()
    }
    // One review per request, even for a batch. A prepared worker already
    // holds its memory, so its own allocations must not block reuse.
    function checkDevices(ids,proceed) {
        const catalog=localCatalog.concat(artModels)
        const entries=[...new Set(ids)].map(id=>catalog.find(m=>m.id===id))
            .filter(m=>m&&m.id!==win.warm.model&&m.id!==win.running?.recipe.model)
        // A prepared music worker releases its allocations before a switch.
        // The render thread checks again before loading the next model.
        const blocked=entries.find(m=>m.deviceError&&!(win.warm.model&&m.busy&&!m.artwork))
        if(blocked){settingsDialog.showDevice(blocked.id);return}
        const fallback=entries.filter(m=>m.device?.fallback)
        if(!fallback.length){proceed();return}
        hardwareReview.entries=fallback
        hardwareReview.proceed=proceed
        hardwareReview.open()
    }
    property var errors:[]
    function error(message,model="",id=0) {
        compose.submitting=false
        djDialog.submitting=false
        playlistMix.submitting=false
        mediaEditor.submitting=false
        errors=[{message:message,model:model,time:Date.now()}].concat(errors.slice(0,39))
        errorPopup.show(message,model,id)
    }
    function playlistMenu(anchor,p) {
        const mix=p.mix?win.findTrack(p.mix):null
        const entries=[{key:"rename",label:p.rule?qsTr("Edit smart playlist"):qsTr("Rename playlist"),icon:"pencil"},
            {key:"export",label:qsTr("Export playlist"),icon:"download"},
            {key:"copies",label:qsTr("Export tracks"),icon:"files",disabled:!p.members.some(n=>win.trackMap[n]&&!win.trackMap[n].meta.trashed&&win.trackMap[n].meta.review!=="archive")},
            {line:true},{key:"delete",label:qsTr("Delete playlist"),icon:"trash-2",danger:true}]
        if(!p.rule)entries.splice(3,0,
            {key:"manage",label:qsTr("Manage tracks"),icon:"files"},
            {key:"voices",label:qsTr("Voice-overs"),icon:"mic"},
            {key:"mix",label:qsTr("Mix playlist"),icon:"disc-3",disabled:mixTracks(p).length<2},
            {key:"generate",label:qsTr("Generate DJ set"),icon:"sparkles"})
        entries.splice(3,0,{key:"broadcast",label:qsTr("Add to broadcast queue"),icon:"list-plus",disabled:!p.members.length},
            {key:"autoDj",label:qsTr("Auto DJ"),icon:"auto-dj"},
            {key:"party",label:qsTr("Party mode"),icon:"audio-lines",
            disabled:!p.members.some(n=>win.trackMap[n]&&!win.trackMap[n].meta.trashed&&win.trackMap[n].meta.review!=="archive")})
        if(p.members.some(n=>trackTitles.eligible(win.trackMap[n])))
            entries.splice(3,0,{key:"titles",label:qsTr("Suggest titles"),icon:"wand-sparkles"})
        if(mix?.dj&&!mix.meta.trashed)entries.unshift({key:"cues",label:qsTr("Cue points"),icon:"disc-3"},
            {key:"bundle",label:qsTr("Export DJ set"),icon:"download"},{line:true})
        options.show(anchor,entries,key=>{
            if(key==="cues")cueDialog.show(mix)
            if(key==="titles")trackTitles.saved(p.members)
            if(key==="autoDj")autoDjDialog.show(p.id)
            if(key==="broadcast")showQueue.addList(p)
            if(key==="voices")playlistVoices.show(p,null)
            if(key==="party")win.showStage(true,p)
            if(key==="manage"){win.go("media");collection.media.listId=p.id}
            if(key==="mix")playlistMix.show(p)
            if(key==="generate")djDialog.show(null,p.id)
            if(key==="bundle")exportSet.showMix(mix)
            if(key==="rename"){if(p.rule)smartDialog.show(p);else nameDialog.playlist(p,null)}
            if(key==="export")backend.exportFile(p.id,p.name,"m3u8")
            if(key==="copies")exportSet.show(p.members.filter(n=>win.trackMap[n]&&!win.trackMap[n].meta.trashed&&win.trackMap[n].meta.review!=="archive"),p.name)
            if(key==="delete")win.ask(qsTr("Delete playlist?"),qsTr("Remove “%1” from Playlists? All its tracks will stay in your library.").arg(p.name),
                qsTr("Delete"),()=>{
                    backend.request({op:"deletePlaylist",id:p.id})
                })
        },ui.px(241),true)
    }
    function suggest(t) {
        editor.show(t)
        assistDialog.show("tags")
    }
    function trackMenu(anchor,t) {
        if(!t)return
        selectedId=t.id
        let rows=[]
        if(t.meta.trashed)rows=[{key:"restore",label:qsTr("Restore"),icon:"undo-2"},{key:"forget",label:qsTr("Remove from library"),icon:"trash-2",danger:true}]
        else {
            rows=[{key:"info",label:qsTr("Track info"),icon:"info"},{key:"edit",label:qsTr("Edit details"),icon:"pencil"},
                {key:"cover",label:qsTr("Generate cover"),icon:"image"},
                {key:"playlist",label:qsTr("Add to playlist"),icon:"list-plus"}]
            if(trackTitles.eligible(t))rows.splice(2,0,{key:"titles",label:qsTr("Suggest titles"),icon:"wand-sparkles"})
            if(t.meta.review!=="archive")rows.push({key:"broadcast",label:qsTr("Add to broadcast queue"),icon:"list-end"})
            if(t.meta.kind==="speech"&&t.meta.review!=="archive"){
                rows.push({key:"board",label:qsTr("Add to soundboard"),icon:"layout-grid"})
                rows.push({key:"drop",label:backend.broadcast.active?qsTr("Play on air"):qsTr("Play over music"),icon:"radio"})
            }
            if(manualPage&&(t.meta.kind==="speech"||autoDj.song(t)))
                rows.push({key:"voices",label:qsTr("Place voice-over"),icon:"mic"})
            if(t.dj)rows.unshift({key:"cues",label:qsTr("Cue points"),icon:"list-music"},{key:"bundle",label:qsTr("Export DJ set"),icon:"files"})
            if(page==="playlist" && playlist && !playlist.rule){
                rows.push({label:qsTr("Playlist actions"),icon:"list-music",items:[
                    {key:"up",label:qsTr("Move up"),icon:"arrow-up"},
                    {key:"down",label:qsTr("Move down"),icon:"arrow-down"},
                    {key:"remove",label:qsTr("Remove from playlist"),icon:"minus"}
                ]})
            }
            rows.push({line:true},{key:"review",label:qsTr("Rate & review"),icon:"star"})
            if(win.availableTracks.length>1)rows.push({key:"compare",label:qsTr("Compare takes"),icon:"columns-2"})
            rows.push({key:"ref",label:qsTr("Use as reference"),icon:"audio-waveform"})
            const versions=[
                {key:"variation",label:t.source==="podcast"?qsTr("Open episode"):t.source==="voice"?qsTr("Reuse dialogue"):qsTr("Create variation"),icon:"git-branch"},
                {key:"versions",label:qsTr("Versions"),icon:"git-fork"}
            ]
            if(t.recipe.prompt&&t.source!=="podcast"&&t.source!=="voice")versions.push({key:"reuse",label:qsTr("Reuse prompt"),icon:"rotate-ccw"})
            if(t.recipe.reference)versions.push({key:"original",label:qsTr("Compare with reference"),icon:"arrow-left-right"})
            rows.push({label:qsTr("Versions & prompts"),icon:"git-branch",items:versions},
                {label:qsTr("Audio tools"),icon:"sliders-horizontal",items:[
                    {key:"editAudio",label:qsTr("Edit audio"),icon:"scissors"},
                    {key:"change",label:qsTr("Extend or replace"),icon:"replace"},
                    {key:"stems",label:qsTr("Separate stems"),icon:"blend"},
                    {key:"analyze",label:qsTr("Audio analysis"),icon:"scan-line"},
                    {key:"tags",label:qsTr("Suggest tags"),icon:"tags"},
                    {key:"time",label:qsTr("Time lyrics"),icon:"file-music"}
                ]},
                {line:true},{key:"export",label:qsTr("Export"),icon:"download"},
                {key:"file",label:qsTr("Show in folder"),icon:"folder-open"},
                {key:"trash",label:qsTr("Move to Trash"),icon:"trash-2",danger:true})
            rows.push({key:"podcast",label:t.source==="podcast"?qsTr("Open episode"):qsTr("Add to show"),icon:"mic",disabled:podcast.busy})
        }
        options.show(anchor,rows,k=>win.handleTrack(t,k),ui.px(268),true)
    }
    function handleTrack(t,k) {
        switch(k) {
        case "info": inspect(t); break
        case "broadcast":showQueue.addTrack(t);break
        case "cues":cueDialog.show(t);break
        case "bundle":exportSet.showMix(t);break
        case "edit": editor.show(t); break
        case "titles":trackTitles.saved([t.id]);break
        case "podcast": podcast.fromLibrary(t);break
        case "cover": coverDialog.show(t); break
        case "playlist": addDialog.show(t); break
        case "board":voicePicker.pin(t);break
        case "drop":voiceBoard.play(t);break
        case "voices":playlistVoices.show(playlist,t);break
        case "remove": backend.request({op:"membership",list:playlistId,id:t.id,present:false});break
        case "up": case "down": collection.sortMode="position"; backend.request({op:"moveTrack",list:playlistId,id:t.id,up:k==="up"});break
        case "review": reviewDialog.show([t.id]);break
        case "ref": referenceDialog.show(t);break
        case "compare": compareDialog.show([t.id]);break
        case "original": compareDialog.show([t.id],true);break
        case "editAudio": audioEditor.show(t);break
        case "change": changeDialog.show(t);break
        case "stems": stemsDialog.show(t);break
        case "time": timingDialog.show(t);break
        case "tags": suggest(t);break
        case "analyze": analysisDialog.show(t);break
        case "variation": variation(t);break
        case "versions": versionsDialog.show(t);break
        case "reuse": reuse(t.recipe,false,t.dj);break
        case "export": exportDialog.show(t);break
        case "file": backend.showFile(t.path);break
        case "trash": case "restore":
            if(k==="trash"&&player.idNow===t.id)player.stop()
            backend.request({op:"edit",id:t.id,fields:{trashed:k==="trash"}})
            break
        case "forget":
            ask(qsTr("Remove from library?"),qsTr("This removes “%1” and its library edits. Its audio file will stay on disk.").arg(t.meta.title),
                qsTr("Remove"),()=>backend.request({op:"forget",id:t.id}))
            break
        }
    }
    function variation(t) {
        if(!t)return
        if(t.source==="podcast"||t.source==="voice"){
            podcast.fromLibrary(t,t.source==="voice")
            return
        }
        if(t.dj?.brief.model==="playlist"){
            const list=manualPlaylists.find(p=>p.id===t.dj.playlist)
            if(list)playlistMix.show(list,t.dj.brief)
            else win.notice(qsTr("The original playlist no longer exists."))
            return
        }
        if(t.dj){djDialog.show(Object.assign({},t.dj.brief,{title:"",seed:null}));return}
        const r=ui.clone(t.recipe)
        r.seed=null
        r.parent=t.id
        r.title=t.meta.title.slice(0,130)+" · "+qsTr("Variation")
        r.genre=t.meta.genre
        if(!r.prompt || !r.model) {
            const compatible=win.models.find(m=>ui.supportsReference(m))
            if(!compatible){settingsDialog.show(1);return}
            r.model=compatible.id
            r.reference={path:t.path,title:t.meta.title,offset:null}
            r.settings=null
            r.key=t.meta.key
            r.bpm=t.meta.bpm>=30&&t.meta.bpm<=300?t.meta.bpm:0
        }
        reuse(r,true)
    }
    function reuse(source,link=false,set=null) {
        if(source.model==="dj-mix"){
            const saved=set||tracks.find(t=>t.dj&&t.recipe.title===source.title)?.dj
            djDialog.show(Object.assign({},saved?.brief||{prompt:source.prompt,minutes:Math.round(source.seconds/60),model:compose.modelId},{title:"",seed:null}))
            return
        }
        const r=Object.assign({},source,{parent:link?source.parent:null})
        const load=()=>{
            compose.restore(r)
            compose.count=1
            createTrack()
        }
        if(compose.changed && JSON.stringify(compose.recipe)!==JSON.stringify(r))
            ask(qsTr("Replace this draft?"),qsTr("The selected prompt and settings will replace your current draft."),qsTr("Replace"),load,false)
        else load()
    }
    function changeZoom(direction) {
        const zoom=direction>0?zoomLevels.find(n=>n>interfaceZoom):
            direction<0?zoomLevels.slice().reverse().find(n=>n<interfaceZoom):0
        if(zoom===undefined||zoom===savedAppearance.zoom)return
        savedAppearance=Object.assign({},savedAppearance,{zoom})
        saveDraft()
    }
    function saveDraft() {
        if(!ready)return
        backend.request({op:"draft",value:Object.assign({},compose.draft,savedAppearance,{djBrief:djDialog.draft,titleWriter:trackTitles.preferenceState,promptWriter:promptWriter.preferenceState,volume:player.volume,grid:gridMode,panel:showPanel,visualizer:visualizer,listening:listening.saved,broadcast:station.saved,autoDj:autoDj.saved})})
    }
    onClosing: event=>{
        podcast.save()
        saveDraft()
        if(allowExit){miniPlayer.hide();return}
        if(dialogDepth>0 && !(dialogDepth===1 && welcome.visible)){event.accepted=false;return}
        const writing=podcast.action==="write"||podcast.action==="script"
        if(backend.broadcast.active||writing){
            event.accepted=false
            const details=[]
            if(backend.broadcast.active)details.push(qsTr("All live connections will close. Pending generation jobs will finish in the background."))
            if(writing)details.push(qsTr("Your saved draft stays on this device. The unfinished script will be lost."))
            ask(backend.broadcast.active?qsTr("End the broadcast and quit?"):qsTr("Stop writing and quit?"),details.join("\n\n"),
                qsTr("End and quit"),()=>{
                    if(backend.broadcast.active)backend.broadcast.stop()
                    if(writing)podcast.cancel()
                    allowExit=true;win.close()
                })
        }else if(installingId || backend.mediaJobs || running || ((pending.length || coverJob) && !paused)){
            event.accepted=false
            ask(qsTr("Finish work in the background?"),qsTr("The window will close. Gen Tracks will finish active work and any unpaused queue before quitting."),
                qsTr("Finish and quit"),()=>{allowExit=true;win.close()},false)
        }else miniPlayer.hide()
    }
    Timer { id:draftTimer; interval:400; onTriggered:win.saveDraft() }
    onPageChanged: if(ready && motion)pageFade.restart()
    NumberAnimation {
        id:pageFade
        target:pageBody
        property:"opacity"
        from:0.78;to:1
        duration:ui.ms(170);easing.type:Easing.OutCubic
    }
    onVisualizerChanged:if(ready)draftTimer.restart()
    onGridModeChanged: if(ready)draftTimer.restart()
    onShowPanelChanged: if(ready)draftTimer.restart()
    Connections {
        target:backend
        function onFailed(message){win.error(message)}
        function onLibraryChanged(){
            win.recentPlays={}
            if(win.ready&&compose.destination&&!win.destinationList)compose.destination=0
            if(win.page==="playlist"&&!win.playlist)win.go("all")
            player.refreshOrder()
            showQueue.reconcile()
            autoDj.changed()
            if(player.idNow && !win.availableTracks.some(t=>t.id===player.idNow))player.stop()
        }
        function onEventReceived(e){
            if(e.event==="cloud"){accounts.receive(e);return}
            switch(e.event){
            case "modelState":
                win.warm=e
                win.warmLeft=e.seconds||0
                backend.request({op:"resources"})
                break
            case "jobFailed":{
                const id=e.job
                const model=e.model
                const reason=e.systemMemory?qsTr("Not enough system memory"):
                    e.memory?qsTr("%1 ran out of GPU memory").arg(ui.model(model)):qsTr("Render failed")
                if(!win.modalOpen)win.notice(reason,qsTr("Details"),()=>{
                    const job=win.jobs.find(t=>t.id===id)
                    if(job)errorPopup.show(job.error,model,id)
                    else win.go("queue")
                })
                break
            }
            case "deviceBlocked":{
                const review=()=>settingsDialog.showDevice(e.model,e.message)
                if(!win.modalOpen&&win.active)review()
                else win.notice(qsTr("Queue paused. Check the device for %1.").arg(ui.model(e.model)),qsTr("Review"),review)
                break
            }
            case "modelFailure":
                if(e.blocked)settingsDialog.showDevice(e.model,e.message)
                else win.error(e.message,e.model)
                break
            case "checkingUpdates":win.checkingUpdates=true;break
            case "updateDownload":
                if(win.updates.phase!=="available"||win.updates.latest!==e.latest)
                    win.updates=Object.assign({},win.updates,{phase:"available",latest:e.latest})
                win.checkingUpdates=true
                win.updatePercent=e.percent
                break
            case "updates":{
                win.updatePercent=-1
                const changed=win.updates.phase!==e.value.phase||win.updates.latest!==e.value.latest
                const changedChannel=!!win.updates.managed&&!!e.value.channel&&
                    (win.updates.channel||"stable")!==e.value.channel
                win.updates=e.value
                win.updateTime=Date.now()
                win.checkingUpdates=false
                if(changedChannel&&e.value.automatic&&e.value.phase==="idle")win.updateApp("download")
                // The sidebar stays actionable even when the transient notice
                // would cover a menu or displace an existing Undo action.
                if(changed&&toast.updateNotice)toast.requested=false
                if(win.hasUpdate&&changed&&!win.modalOpen&&!toast.requested){
                    win.notice(win.updateTitle+"  ·  "+win.updateVersion,qsTr("View update"),()=>win.showUpdates())
                    toast.updateNotice=true
                }
                break
            }
            case "modelSetup":
                win.installingId=e.model
                win.installProgress=e.value
                win.installIssue={}
                break
            case "modelSetupFinished":
                win.installingId=""
                win.cancelingInstall=false
                win.installProgress={}
                if(e.model==="htdemucs"){
                    if(e.error&&!e.canceled)win.installIssue={id:e.model,message:e.error}
                    if(!stemsDialog.visible&&!settingsDialog.visible&&!e.canceled){
                        if(e.error)win.notice(qsTr("Model setup failed"),qsTr("Details"),()=>win.error(e.error))
                        else win.notice(qsTr("%1 is ready").arg(ui.model(e.model)))
                    }
                    break
                }
                if(e.canceled) {
                    if(!settingsDialog.visible)win.notice(qsTr("Setup stopped. You can resume it in Local models."))
                } else if(e.error){
                    win.installIssue={id:e.model,message:e.error}
                    if(!settingsDialog.visible&&!coverDialog.visible)win.notice(qsTr("Model setup failed"),qsTr("Review"),()=>settingsDialog.show(1,win.artModels.some(m=>m.id===e.model)))
                } else if(win.artModels.some(m=>m.id===e.model)){
                    if(!coverDialog.visible&&!settingsDialog.visible)win.notice(qsTr("%1 is ready").arg(ui.model(e.model)))
                } else {
                    if(referenceDialog.visible||(djDialog.visible?!djDialog.usable:!compose.usable))win.useLocal(e.model)
                    if(!settingsDialog.visible)win.notice(qsTr("%1 is ready").arg(ui.model(e.model)),qsTr("Use model"),()=>win.useLocal(e.model))
                }
                break
            case "modelEnabled":
                if(e.enabled&&(referenceDialog.visible||(djDialog.visible?!djDialog.usable:!compose.usable)))win.useLocal(e.model)
                break
            case "coverFinished":
                if(e.error)win.notice(qsTr("Cover skipped. Your audio is saved."),qsTr("Details"),()=>win.error(e.error))
                else if(e.recovered)win.notice(qsTr("The renderer stopped after saving. The PNG passed verification."))
                break
            case "playCount":{
                let stats=Object.assign({},win.recentPlays)
                stats[e.id]=e
                win.recentPlays=stats
                break
            }
            case "draft":
                if(e.podcast)podcast.restore(e.podcast)
                trackTitles.restore(e.value?.titleWriter)
                promptWriter.restore(e.value?.promptWriter)
                compose.loadDraft(e.value)
                listening.restore(e.value?.listening)
                if(!win.ready&&Number.isFinite(e.value?.volume))
                    station.monitorLevel=Math.max(0,Math.min(1,e.value.volume))
                station.restore(e.value?.broadcast)
                voiceBoard.restore(e.voiceBoards)
                autoDj.restore(e.value?.autoDj)
                if(e.value) {
                    djDialog.draft=e.value.djBrief||null
                    if(e.value.volume!==undefined)player.volume=e.value.volume
                    win.gridMode=!!e.value.grid
                    win.savedAppearance={
                        accentStyle:ui.accents.some(c=>c.key===e.value.accentStyle)?e.value.accentStyle:"system",
                        layout:["classic","compact","adaptive"].includes(e.value.layout)?e.value.layout:"classic",
                        density:[-1,0,1].includes(e.value.density)?e.value.density:0,
                        zoom:win.zoomLevels.includes(e.value.zoom)?e.value.zoom:0,
                        rounded:!!e.value.rounded,
                        motion:e.value.motion!==false
                    }
                    win.visualizer=e.value.visualizer!==false
                    win.showPanel=e.value.panel!==false
                }
                win.ready=true
                if(e.tour>0)welcome.show(e.tour)
                break
            case "index":win.loadMessage=qsTr("Indexing audio · %1 / %2").arg(e.done).arg(e.total);break
            case "imported":
                win.loadMessage=""
                if(e.value.errors.length)win.error(e.value.errors.slice(0,5).join("\n"))
                else if(!e.discover)win.notice(e.value.added ? qsTr("Added %Ln tracks","",e.value.added) : qsTr("No new audio files found."),qsTr("Library"),()=>win.go("all"))
                break
            case "mediaFinished":win.loadMessage="";break
            case "reference":referenceDialog.loaded(e.track,e.path);break
            case "preview": if(win.running && win.running.id===e.id)win.liveClip=e;break
            case "rendered":
                win.notice(qsTr("“%1” is ready").arg(e.title),qsTr("Play"),()=>{
                    const t=win.findTrack(e.track)
                    player.play(t,0,t?.dj?[t]:win.activeTracks)
                })
                break
            case "cleaned":
                if(e.value.listening!==undefined)win.recentPlays={}
                if(e.value.errors!==undefined)win.errors=[]
                if(usageDialog.opened)usageDialog.refresh()
                win.notice(qsTr("Selected items cleared"))
                break
            case "autoPaused":{
                const reason=e.reopened?qsTr("Saved queue paused. Review it before resuming."):
                    e.systemMemory?qsTr("Queue paused. Free system memory before resuming."):
                    e.memory?qsTr("Queue paused to free GPU memory."):qsTr("Queue paused after two errors.")
                win.notice(reason,qsTr("Review"),()=>win.go("queue"))
                break
            }
            case "setPlan":djDialog.receive(e);break
            case "playlistMixPlan":playlistMix.receive(e);break
            case "playlistMixQueued":
                playlistMix.close()
                if(win.playlistId!==e.value.playlist)win.go("playlist",e.value.playlist)
                win.notice(qsTr("DJ set queued"),qsTr("View queue"),()=>win.go("queue"))
                break
            case "setQueued":
                if(win.manualPlaylists.some(p=>p.id===e.value.playlist))compose.destination=e.value.playlist
                djDialog.queued()
                win.go("queue")
                win.notice(qsTr("DJ set queued"),qsTr("Playlist"),()=>win.go("playlist",e.value.playlist))
                break
            case "enqueued":
                compose.submitting=false
                if(e.planned){
                    batchPlanner.item?.close()
                    compose.batchPlan=null
                    win.chooseDestination(e.playlist)
                }
                body.forceActiveFocus()
                win.notice(qsTr("Queued %Ln tracks","",e.ids.length),qsTr("View queue"),()=>win.go("queue"))
                break
            case "backupError":win.notice(qsTr("Automatic backup failed"),qsTr("Details"),()=>win.error(e.message));break
            case "backupComplete":win.notice(qsTr("Library backed up"),qsTr("Show in folder"),()=>backend.showFile(e.path));break
            case "audioSaved":{
                const ids=e.value.ids
                win.selectedId=ids[0]
                win.notice(qsTr("Saved %Ln tracks","",ids.length),qsTr("Play"),()=>player.play(win.findTrack(ids[0]),0,ids.map(id=>win.findTrack(id)).filter(Boolean)))
                break
            }
            case "exportProgress":win.loadMessage=qsTr("Exporting %1 of %2").arg(e.number).arg(e.total);break
            case "copies":win.notice(qsTr("Export complete"),qsTr("Open folder"),()=>backend.openFolder(e.path));break
            case "exported":win.notice(qsTr("Export complete"),qsTr("Show in folder"),()=>backend.showFile(e.path));break
            case "batchEdited":
                if(mediaEditor.submitting)mediaEditor.close()
                collection.endSelection()
                win.selectedId=0
                if(e.changed===0)win.notice(qsTr("No changes to save"))
                else win.notice(qsTr("Updated %Ln tracks","",e.changed??e.ids.length),qsTr("Undo"),()=>backend.request({op:"undo"}))
                break
            case "forgotten":
                collection.endSelection()
                win.selectedId=0
                win.notice(qsTr("Removed %Ln tracks from the library","",e.count))
                break
            case "edited":
                if(e.fields.artwork!==undefined&&e.fields.title===undefined)
                    win.notice(qsTr("Cover updated"),qsTr("Undo"),()=>backend.request({op:"undo"}))
                if(e.fields.trashed!==undefined){
                    win.selectedId=0
                    win.notice(e.fields.trashed?qsTr("Moved to Trash"):qsTr("Track restored"),qsTr("Undo"),()=>backend.request({op:"undo"}))
                }
                if(e.fields.review!==undefined||e.fields.rating!==undefined) {
                    const value=e.fields.review!==undefined?ui.decision(e.fields.review).label:e.fields.rating?qsTr("Rated %1 out of 5").arg(e.fields.rating):qsTr("Rating cleared")
                    win.notice(value,qsTr("Undo"),()=>backend.request({op:"undo"}))
                }
                if(e.fields.title===undefined&&(e.fields.bpm!==undefined||e.fields.key!==undefined))win.notice(qsTr("Track details saved"),qsTr("Undo"),()=>backend.request({op:"undo"}))
                if(e.fields.title!==undefined){editor.close();win.notice(qsTr("Track details saved"))}
                break
            case "settingsSaved":
                if(settingsDialog.savedRoot)settingsDialog.savedRoot=false
                else settingsDialog.close()
                win.notice(qsTr("Settings saved"))
                break
            case "tuningSaved":
                if(compose.modelId===e.model)compose.overrideOptions=null
                tuningDialog.close()
                win.notice(qsTr("Model settings saved"))
                break
            case "smartSaved":smartDialog.close();win.go("playlist",e.id);break
            case "playlistSaved":
                nameDialog.saved(e.id)
                break
            case "presetSaved":nameDialog.close();win.notice(qsTr("Prompt saved"));break
            }
        }
    }
    Item {
        id:body
        visible:!win.fullView
        anchors.fill:parent
        focus:true
        LayoutMirroring.enabled:win.rtl
        LayoutMirroring.childrenInherit:true
        ColumnLayout {
            anchors.fill:parent
            spacing:0
            RowLayout {
                Layout.fillWidth:true;Layout.fillHeight:true
                spacing:0
                Navigation { Layout.preferredWidth:win.narrowWindow?ui.px(56):win.rail?Math.min(72,ui.px(72)):ui.px(win.wide?240:214);Layout.fillHeight:true }
                ColumnLayout {
                    id:pageBody
                    readonly property bool compactActions:win.rail||width<ui.px(win.manualPage?900:650)
                    Layout.fillWidth:true;Layout.fillHeight:true
                    Layout.leftMargin:win.gutter;Layout.rightMargin:win.gutter
                    spacing:0
                    RowLayout {
                        Layout.fillWidth:true; Layout.preferredHeight:win.headerHeight
                        spacing:win.narrowWindow?6:12
                        Txt {
                            Layout.fillWidth:true
                            text:win.heading
                            font.weight:Font.Bold
                            font.pixelSize:ui.px(win.compactHeight||win.narrowWindow?23:29)
                            font.letterSpacing:-0.7
                        }
                        Txt {
                            objectName:"importProgress"
                            visible:!!win.loadMessage
                            text:win.loadMessage
                            Layout.maximumWidth:Math.max(85,compose.width*0.21)
                            font.pixelSize:ui.sm
                            color:ui.active
                        }
                        Btn {
                            objectName:"quickActions";hint:qsTr("Quick actions")+"  ·  Ctrl+Shift+P"
                            visible:!win.rail&&!win.workspacePage
                            symbol:"command";implicitHeight:ui.px(38)
                            onClicked:quickPalette.open()
                        }
                        Field {
                            id:search
                            objectName:"search"
                            visible:!win.workspacePage
                            readonly property bool collapsed:win.manualPage&&pageBody.width<ui.px(460)&&!activeFocus&&!text
                            Layout.preferredWidth:collapsed?implicitHeight:Math.min(ui.px(330),Math.max(ui.px(win.narrowWindow?132:178),pageBody.width*0.29))
                            symbol:"search"
                            implicitHeight:ui.px(win.compactHeight?34:38)
                            placeholderText:win.page==="prompts"?qsTr("Search saved prompts"):qsTr("Search tracks")
                            trailing:text?ui.px(65):activeFocus||width<ui.px(222)?12:62
                            onTextEdited:{
                                if(text && !win.isCollection && win.page!=="prompts") {win.page="all"; collection.reset()}
                            }
                            onAccepted:body.forceActiveFocus()
                            Keys.onEscapePressed:{text="";body.forceActiveFocus()}
                            Txt {
                                anchors.right:parent.right;anchors.rightMargin:11;anchors.verticalCenter:parent.verticalCenter
                                visible:!search.activeFocus && !search.text && search.width>=ui.px(222)
                                text:"Ctrl K";font.pixelSize:ui.px(11);color:ui.faint
                            }
                            Row {
                                anchors.right:parent.right;anchors.rightMargin:3
                                anchors.verticalCenter:parent.verticalCenter
                                visible:!!search.text
                                Btn {
                                    objectName:"saveSearch";visible:win.page!=="prompts";symbol:"list-filter";iconSize:ui.px(15)
                                    implicitHeight:ui.px(29);hint:qsTr("Save as smart playlist")+"  ·  Ctrl+Shift+M"
                                    onClicked:smartDialog.show()
                                }
                                Btn {
                                    hint:qsTr("Clear search");symbol:"x";iconSize:ui.px(14)
                                    implicitHeight:ui.px(29)
                                    onClicked:search.clear()
                                }
                            }
                        }
                        Btn {
                            objectName:"playlistAutoDj"
                            visible:win.page==="playlist"
                            symbol:"auto-dj"
                            text:win.width<ui.px(1190)?"":qsTr("Auto DJ")
                            hint:qsTr("Auto DJ")+"  ·  Ctrl+Shift+D"
                            active:autoDj.active&&player.sourcePlaylist===win.playlistId
                            kind:"outline";implicitHeight:ui.px(38)
                            onClicked:autoDjDialog.show(win.playlistId)
                        }
                        Btn {
                            objectName:"newDjSet"
                            visible:win.page==="studio"||win.manualPage
                            symbol:"disc-3";text:(pageBody.compactActions&&win.manualPage)||pageBody.width<ui.px(460)?"":qsTr("DJ set");kind:"outline";implicitHeight:ui.px(win.compactHeight?34:38)
                            ink:ui.active;hint:qsTr("Create DJ set")+"  ·  Ctrl+Alt+D"
                            onClicked:win.createSet()
                        }
                        Btn {
                            objectName:"import"
                            visible:!win.workspacePage
                            symbol:"import";text:pageBody.compactActions?"":qsTr("Import");kind:"outline";implicitHeight:ui.px(win.compactHeight?34:38)
                            hint:qsTr("Import audio files")
                            onClicked:backend.importFiles()
                        }
                        Btn {
                            objectName:"newTrack"
                            visible:win.page!=="studio"&&win.page!=="media"&&!win.workspacePage
                            text:pageBody.compactActions?"":win.composingHere?qsTr("Hide Studio"):qsTr("Create")
                            symbol:win.composingHere?"minus":"plus"
                            kind:win.composingHere?"outline":"primary";implicitHeight:ui.px(38)
                            hint:win.composingHere?qsTr("Hide Studio"):win.manualPage?qsTr("Create in %1").arg(win.playlist.name):qsTr("Go to Studio")
                            onClicked:if(win.composingHere){win.composingHere=false;body.forceActiveFocus()}else win.createTrack()
                        }
                        Btn {
                            objectName:"mediaImportFolder"
                            visible:win.page==="media"
                            text:pageBody.compactActions?"":qsTr("Import folder")
                            hint:qsTr("Import folder")+"   Ctrl+Shift+O";symbol:"folder-input";kind:"outline"
                            implicitHeight:ui.px(38)
                            onClicked:backend.pickFolder("import","")
                        }
                        BroadcastHeader { visible:win.page==="broadcast";desk:station }
                        RowLayout {
                            visible:win.page==="podcast"
                            spacing:ui.px(9)
                            Btn {
                                objectName:"podcastHistory";symbol:"history";kind:"outline"
                                hint:qsTr("Episodes");text:win.rail?"":hint;implicitHeight:ui.px(38)
                                onClicked:podcast.history()
                            }
                            Btn {
                                objectName:"podcastEngines";symbol:"audio-lines";kind:"outline"
                                hint:qsTr("Speech engines");text:win.rail?"":hint;implicitHeight:ui.px(38)
                                onClicked:podcast.engines()
                            }
                            Btn {
                                objectName:"podcastNew";symbol:"plus";kind:"outline"
                                hint:qsTr("New episode");text:pageBody.width<ui.px(460)?"":hint;implicitHeight:ui.px(38)
                                enabled:!podcast.busy
                                onClicked:podcast.reset()
                            }
                        }
                    }
                    Composer {
                        id:compose
                        Layout.fillWidth:true
                        visible:win.page==="studio"||(win.manualPage&&win.composingHere)
                        Layout.bottomMargin:win.manualPage?ui.px(win.compactHeight?6:12):0
                        onEdited:if(win.ready)draftTimer.restart()
                    }
                    JobStrip {
                        visible:(win.pending.length>0||!!win.coverJob) && win.page!=="queue" && !win.workspacePage && (!collection.mixBatch||collection.mixBatch!==first?.batch)
                        Layout.topMargin:win.page==="studio"?(win.compactHeight?8:14):0
                        Layout.fillWidth:true
                        Layout.bottomMargin:win.page==="studio"?0:win.compactHeight?6:12
                    }
                    Item {
                        Layout.fillWidth:true;Layout.fillHeight:true
                        visible:win.isCollection
                        TrackCollection {
                            id:collection;anchors.fill:parent
                            query:search.text.trim().toLowerCase()
                        }
                    }
                    AlbumsPage {Layout.fillWidth:true;Layout.fillHeight:true;visible:win.page==="albums"}
                    QueuePage { Layout.fillWidth:true;Layout.fillHeight:true;visible:win.page==="queue" }
                    BroadcastPage { id:station;Layout.fillWidth:true;Layout.fillHeight:true;visible:win.page==="broadcast" }
                    PodcastPage { id:podcast;Layout.fillWidth:true;Layout.fillHeight:true;visible:win.page==="podcast" }
                    PromptsPage { query:search.text;Layout.fillWidth:true;Layout.fillHeight:true;visible:win.page==="prompts" }
                }
                Inspector {
                    visible:win.inspectorVisible
                    Layout.preferredWidth:Math.max(ui.px(328),Math.min(460,win.width*0.218))
                    Layout.fillHeight:true
                    track:win.selected
                }
            }
            PlayerBar {
                id:player
                Layout.fillWidth:true
                onVolumeChanged: if(win.ready)draftTimer.restart()
            }
        }
        DropArea {
            id: drop
            anchors.fill: parent
            enabled: !win.modalOpen
            property bool singleFile:false
            property bool imageFile:false
            property bool videoFile:false
            onEntered: e=>{
                singleFile=e.hasUrls&&e.urls.length===1
                imageFile=win.isCoverFile(e)
                videoFile=singleFile&&station.viewing&&/\.mp4$/i.test(String(e.urls[0]))
                if(videoFile){e.accepted=station.canDropVideo;return}
                e.accepted=e.hasUrls&&(!imageFile||station.canDrop||(win.isCollection&&!collection.bin&&collection.rows.length>0))
            }
            readonly property var targets:containsDrag&&imageFile?collection.coverTargets(drop,drag.x,drag.y):[]
            readonly property bool canReference: containsDrag && compose.visible && singleFile && !imageFile
            readonly property bool asReference: canReference && drag.y <= height*0.44
            onDropped: e=>{
                if(!e.hasUrls)return
                if(videoFile&&e.urls.length===1){
                    if(station.canDropVideo){station.dropVideo(e.urls[0]);e.acceptProposedAction()}
                    return
                }
                if(win.isCoverFile(e)){
                    if(station.canDrop){station.dropCover(e.urls[0]);e.acceptProposedAction();return}
                    const ids=collection.coverTargets(drop,e.x,e.y)
                    if(!ids.length)return
                    coverDialog.dropFile(ids,e.urls[0])
                }
                else if(compose.visible && e.urls.length===1 && e.y<=height*0.44)referenceDialog.dropFile(e.urls[0])
                else backend.importUrls(e.urls)
                e.acceptProposedAction()
            }
            Rectangle {
                visible:drop.canReference
                x:16;y:16;width:parent.width-32;height:parent.height*0.44-20
                radius:ui.panel;border.width:2;border.color:drop.asReference?ui.active:ui.border;color:ui.alpha(ui.base,0.96)
                Empty { anchors.fill:parent;symbol:"audio-waveform";heading:qsTr("Drop to use as a reference") }
            }
            Rectangle {
                visible:drop.containsDrag&&!drop.imageFile&&!drop.videoFile
                x:16;y:drop.canReference?parent.height*0.44+4:16;width:parent.width-32;height:parent.height-y-16
                radius:ui.panel;border.width:2;border.color:drop.asReference?ui.border:ui.active;color:ui.alpha(ui.base,0.96)
                Empty {anchors.fill:parent;symbol:"import";heading:qsTr("Drop audio to import")}
            }
            Rectangle {
                visible:drop.containsDrag&&(drop.imageFile||drop.videoFile)
                anchors.horizontalCenter:parent.horizontalCenter
                y:drop.drag.y<ui.px(86)?parent.height-height-ui.px(16):ui.px(16)
                width:Math.min(parent.width-32,ui.px(464));height:ui.px(66);radius:ui.panel
                color:ui.modal;border.color:ui.active
                RowLayout {
                    anchors.fill:parent;anchors.margins:ui.px(12);spacing:ui.px(12)
                    Glyph {name:drop.videoFile?"video":"image";tint:ui.active;edge:ui.px(24)}
                    ColumnLayout {
                        Layout.fillWidth:true;spacing:ui.px(3)
                        Txt {Layout.fillWidth:true;text:drop.videoFile?qsTr("Drop MP4 video"):qsTr("Drop to preview cover");font.weight:Font.DemiBold}
                        Txt {
                            Layout.fillWidth:true;font.pixelSize:ui.sm;color:ui.active
                            text:drop.videoFile?qsTr("Video audio starts muted"):station.canDrop?qsTr("Broadcast cover"):drop.targets.length>1?qsTr("%Ln tracks selected","",drop.targets.length):
                                win.trackMap[drop.targets[0]]?.meta.title||qsTr("Select tracks")
                        }
                    }
                }
            }
        }
    }
    // Create these dialogs on first use and keep them for subsequent opens
    // and in-flight replies.
    component OnDemandDialog: Loader {
        active:false
        function instance() {
            active=true
            return item
        }
        function show(...args) { instance().show(...args) }
    }
    Options{id:options}
    NameDialog{id:nameDialog}
    TrackEditor{id:editor}
    MediaEditor{id:mediaEditor}
    TrackTitles{id:trackTitles}
    OnDemandDialog { id:reviewDialog; sourceComponent:ReviewDialog {} }
    AudioEditDialog{id:audioEditor}
    ChangeDialog{id:changeDialog}
    StemsDialog{id:stemsDialog}
    Loader{
        id:stageLoader;anchors.fill:parent;active:win.fullView;focus:active
        source:win.party?"PartyStage.qml":"NowPlaying.qml"
        onStatusChanged:if(status===Loader.Error)win.leaveStage()
    }
    MiniPlayer{id:miniPlayer}
    EqualizerDialog{id:equalizerDialog}
    OnDemandDialog {
        id:autoDjDialog
        sourceComponent:AutoDjDialog {}
        function showProgram() { instance().showProgram() }
    }
    BroadcastQueuePicker{id:showPicker}
    PromptWriter{id:promptWriter}
    AssistDialog{id:assistDialog}
    RouterPicker{id:routerPicker}
    OnDemandDialog { id:analysisDialog; sourceComponent:AnalysisDialog {} }
    CommandPalette{id:quickPalette}
    OnDemandDialog { id:modelBatchDialog; sourceComponent:ModelBatchDialog {} }
    OnDemandDialog { id:batchPlanner; sourceComponent:BatchPlanner {} }
    DjSetDialog{id:djDialog}
    PlaylistMixDialog{id:playlistMix}
    OnDemandDialog { id:djWriter; sourceComponent:DjWriter {} }
    OnDemandDialog { id:djPartDialog; sourceComponent:DjPartDialog {} }
    OnDemandDialog { id:cueDialog; sourceComponent:CueDialog {} }
    OnDemandDialog { id:versionsDialog; sourceComponent:VersionsDialog {} }
    CompareDialog{id:compareDialog}
    AlbumDialog{id:albumDialog}
    ArtworkDialog{id:coverDialog}
    SmartDialog{id:smartDialog}
    AddDialog{id:addDialog}
    VoiceBoard{id:voiceBoard}
    VoicePicker{id:voicePicker}
    VoiceStudio{id:voiceStudio}
    PlaylistVoices{id:playlistVoices}
    ExportSetDialog{id:exportSet}
    OnDemandDialog { id:exportDialog; sourceComponent:ExportDialog {} }
    LyricsDialog{id:lyricsDialog}
    TimingDialog{id:timingDialog}
    OnDemandDialog { id:detailsDialog; sourceComponent:DetailsDialog {} }
    ReferenceDialog{id:referenceDialog}
    TuningDialog{id:tuningDialog}
    WelcomeTour{id:welcome}
    SettingsDialog{id:settingsDialog}
    ModelInstallDialog{id:modelInstallDialog}
    OnDemandDialog { id:cloudConfirm; sourceComponent:CloudConfirm {} }
    CloudUsage{id:usageDialog}
    OnDemandDialog { id:cleanupDialog; sourceComponent:CleanupDialog {} }
    ModelControls{id:modelControls}
    OnDemandDialog { id:appearanceDialog; sourceComponent:AppearanceDialog {} }
    Shortcuts{id:help}
    Modal {
        id:infoDialog;objectName:"trackInfo";heading:qsTr("Track info")
        targetWidth:ui.px(486)
        Inspector { Layout.fillWidth:true; Layout.preferredHeight:Math.min(win.height-155,desiredHeight);track:win.selected;inlinePanel:false }
    }
    Modal {
        id:confirm;objectName:"confirm"
        property var run:null
        property string message:""
        Txt {Layout.fillWidth:true;wrapMode:Text.Wrap;color:ui.soft;text:confirm.message}
        onAccepted:{close(); if(run)run()}
    }
    Modal {
        id:hardwareReview;objectName:"hardwareReview"
        property var entries:[]
        property var proceed:null
        heading:qsTr("Use a different device?")
        confirmText:qsTr("Continue")
        extraText:qsTr("Choose device")
        extraIcon:"sliders-horizontal"
        targetWidth:ui.px(530)
        Repeater {
            model:hardwareReview.entries
            delegate:ColumnLayout {
                id:reviewEntry
                required property var modelData
                Layout.fillWidth:true
                Txt {
                    Layout.fillWidth:true;wrapMode:Text.Wrap;elide:Text.ElideNone
                    font.weight:Font.DemiBold;color:ui.active
                    text:qsTr("%1 on %2").arg(reviewEntry.modelData.name).arg(ui.deviceName(reviewEntry.modelData.device))
                }
                Txt {
                    Layout.fillWidth:true;wrapMode:Text.Wrap;elide:Text.ElideNone;color:ui.soft
                    text:reviewEntry.modelData.device.fallback
                }
            }
        }
        onExtra:{
            const id=entries[0].id
            close()
            settingsDialog.showDevice(id)
        }
        onAccepted:{
            const run=proceed
            close()
            if(run)run()
        }
        onClosed:{proceed=null;entries=[]}
    }
    Modal {
        id:genreReview;objectName:"genreReview"
        property string selected:""
        property string found:""
        property var resolve:null
        heading:qsTr("Check the genre")
        confirmText:qsTr("Use prompt")
        extraText:qsTr("Include both")
        targetWidth:ui.px(520)
        function check(prompt,genre,callback) {
            const match=ui.otherGenre(prompt,genre)
            if(!match){callback(genre);return}
            selected=genre
            found=match
            resolve=callback
            open()
        }
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap;color:ui.soft
            text:qsTr("Your prompt mentions %1. The genre selection adds %2. Use the prompt as written or include both styles.").arg(genreReview.found).arg(genreReview.selected)
        }
        function choose(value) {
            const apply=resolve
            close()
            apply(value)
        }
        onAccepted:choose(found)
        onExtra:choose(selected)
        onClosed:resolve=null
    }
    FailureDialog{id:errorPopup}
    Popup {
        id:toast
        objectName:"notice"
        // Only the most recent notice waits for a menu or dialog to close.
        // A render completing must never replace a menu item under the cursor.
        property bool requested:false
        property bool updateNotice:false
        visible:requested&&!win.modalOpen
        onVisibleChanged:if(visible)toastTimer.restart();else toastTimer.stop()
        exit:Transition {}
        property string message:""
        property string action:""
        property var fn:null
        parent:Overlay.overlay
        x:(win.width-width)/2
        y:win.height-player.height-height-(win.compactHeight?6:20)
        width:Math.min(win.width-24,implicitWidth)
        padding:win.compactHeight?4:10
        leftPadding:win.compactHeight?12:18
        focus:false
        closePolicy:Popup.NoAutoClose
        background:Rectangle{radius:ui.panel;color:ui.modal;border.color:ui.border}
        contentItem:RowLayout {
            spacing:win.compactHeight?6:10
            Glyph{name:"circle-check";tint:ui.green}
            Txt{text:toast.message;Layout.maximumWidth:win.width*0.48;Layout.fillWidth:true}
            Btn{objectName:"noticeAction";visible:!!toast.action;text:toast.action;ink:ui.active;implicitHeight:ui.px(win.compactHeight?30:36);onClicked:{toast.requested=false;if(toast.fn)toast.fn()}}
            Btn{objectName:"noticeClose";symbol:"x";iconSize:15;hint:qsTr("Close");implicitHeight:28;onClicked:toast.requested=false}
        }
    }
    Timer{id:toastTimer;interval:4200;onTriggered:toast.requested=false}
    Shortcut {sequence:"Ctrl+Shift+P";enabled:!win.modalOpen;onActivated:quickPalette.open()}
    Shortcut {sequence:"Ctrl+K";enabled:!win.modalOpen;onActivated:win.searchNow()}
    Shortcut {sequence:"Ctrl+F";enabled:!win.modalOpen;onActivated:win.searchNow()}
    Shortcut {sequence:"Ctrl+1";enabled:!win.modalOpen;onActivated:win.go("studio")}
    Shortcut {sequence:"Ctrl+2";enabled:!win.modalOpen;onActivated:win.go("all")}
    Shortcut {sequence:"Ctrl+3";enabled:!win.modalOpen;onActivated:win.go("queue")}
    Shortcut {sequence:"Ctrl+4";enabled:!win.modalOpen;onActivated:win.go("favorites")}
    Shortcut {sequence:"Ctrl+5";enabled:!win.modalOpen;onActivated:win.go("prompts")}
    Shortcut {sequence:"Ctrl+7";enabled:!win.modalOpen;onActivated:win.go("albums")}
    Shortcut {sequence:"Ctrl+8";enabled:!win.modalOpen;onActivated:win.go("media")}
    Shortcut {sequence:"Ctrl+9";enabled:!win.modalOpen;onActivated:win.go("broadcast")}
    Shortcut {
        sequence:"Ctrl+Shift+B"
        enabled:station.mic.enabled&&!win.modalOpen
        autoRepeat:false
        onActivated:station.mic.muted=!station.mic.muted
    }
    Shortcut {
        sequence:"Ctrl+Shift+H"
        enabled:!win.modalOpen&&(station.viewing||backend.broadcast.active)
        autoRepeat:false
        onActivated:backend.broadcast.lowerMusic=!backend.broadcast.lowerMusic
    }
    Instantiator {
        model:["Alt+1","Alt+2","Alt+3","Alt+4","Alt+5","Alt+6"]
        delegate:Shortcut {
            required property int index
            required property string modelData
            sequence:modelData
            autoRepeat:false
            enabled:win.freeKeys&&(station.viewing||backend.broadcast.active||voiceBoard.managing)
            onActivated:voiceBoard.fire(index)
        }
    }
    Shortcut {
        sequence:"Ctrl+Shift+X"
        enabled:backend.broadcast.voiceId>0||voiceBoard.pending>0
        autoRepeat:false
        onActivated:{voiceBoard.cancelQueue();backend.broadcast.stopVoice()}
    }
    Shortcut {sequence:"Ctrl+0";enabled:!win.modalOpen;onActivated:win.go("podcast")}
    Shortcut {sequence:"Ctrl+Shift+M";enabled:!win.modalOpen;onActivated:smartDialog.show()}
    Shortcut {sequence:"Ctrl+Shift+A";enabled:!win.modalOpen&&!!win.reviewTarget;onActivated:albumDialog.show(win.reviewTarget)}
    Shortcut {sequence:"Ctrl+Alt+G";enabled:!win.modalOpen&&!!win.reviewTarget;onActivated:coverDialog.showSelection(win.reviewTarget)}
    Shortcut {sequence:"Ctrl+Shift+G";enabled:!win.modalOpen&&compose.visible;onActivated:compose.generate(true)}
    Shortcut {sequence:"V";enabled:win.freeKeys&&!!win.reviewTarget;onActivated:win.variation(win.findTrack(win.reviewTarget[0]))}
    Shortcut {sequence:"F11";enabled:!win.dialogDepth&&!options.visible&&(win.fullView||player.hasSong);onActivated:if(win.fullView)win.leaveStage();else win.showStage()}
    Shortcut {sequence:"F10";enabled:!win.dialogDepth&&!options.visible&&(win.party||player.hasSong);onActivated:win.toggleParty()}
    Shortcut {sequence:"Ctrl+Alt+E";enabled:!win.dialogDepth&&!options.visible;onActivated:equalizerDialog.open()}
    Shortcut {sequence:"Ctrl+Shift+Space";enabled:!win.modalOpen&&player.hasSong;onActivated:miniPlayer.toggle()}
    Shortcut {sequence:"Ctrl+J";enabled:!win.modalOpen;onActivated:{win.createTrack();assistDialog.show("prompt")}}
    Shortcut {sequence:"Ctrl+Shift+J";enabled:!win.modalOpen&&!!win.reviewTarget;onActivated:win.suggest(win.findTrack(win.reviewTarget[0]))}
    Shortcut {sequence:"Ctrl+Shift+S";enabled:!win.modalOpen&&!!win.reviewTarget;onActivated:stemsDialog.show(win.findTrack(win.reviewTarget[0]))}
    Shortcut {sequence:"Ctrl+Shift+T";enabled:!win.modalOpen&&!!win.reviewTarget;onActivated:changeDialog.show(win.findTrack(win.reviewTarget[0]))}
    Shortcut {sequence:"Ctrl+T";enabled:!win.modalOpen&&!!win.reviewTarget;onActivated:audioEditor.show(win.findTrack(win.reviewTarget[0]),win.reviewTarget.length===2?win.reviewTarget[1]:0)}
    Shortcut {sequence:"Ctrl+Shift+I";enabled:!win.modalOpen&&!!win.reviewTarget;onActivated:analysisDialog.show(win.findTrack(win.reviewTarget[0]))}
    Shortcut {sequence:"Ctrl+H";enabled:!win.modalOpen&&!!win.reviewTarget;onActivated:versionsDialog.show(win.findTrack(win.reviewTarget[0]))}
    Shortcut {sequence:"Ctrl+B";enabled:!win.modalOpen&&!!win.reviewTarget;onActivated:compareDialog.show(win.reviewTarget)}
    Shortcut {sequence:"Ctrl+6";enabled:!win.modalOpen;onActivated:win.go("review")}
    Shortcut {sequence:"R";enabled:win.freeKeys&&!!win.reviewTarget;onActivated:reviewDialog.show(win.reviewTarget)}
    Shortcut {sequence:"S";enabled:win.freeKeys&&!!win.reviewTarget;onActivated:win.mark(win.reviewTarget,{review:"shortlist"})}
    Shortcut {sequence:"W";enabled:win.freeKeys&&!!win.reviewTarget;onActivated:win.mark(win.reviewTarget,{review:"winner"})}
    Shortcut {sequence:"A";enabled:win.freeKeys&&!!win.reviewTarget;onActivated:win.mark(win.reviewTarget,{review:"archive"})}
    Shortcut {sequence:"U";enabled:win.freeKeys&&!!win.reviewTarget;onActivated:win.mark(win.reviewTarget,{review:""})}
    Instantiator {
        model:6
        delegate:Shortcut {
            required property int index
            sequence:String(index)
            enabled:win.freeKeys&&!!win.reviewTarget
            onActivated:win.mark(win.reviewTarget,{rating:index})
        }
    }
    Shortcut {sequence:"Ctrl+N";enabled:!win.modalOpen;onActivated:win.createTrack()}
    Shortcut {sequence:"Ctrl+Shift+N";enabled:!win.modalOpen;onActivated:nameDialog.playlist(null,null)}
    Shortcut {sequence:"Ctrl+Return";enabled:!win.modalOpen&&compose.visible;onActivated:compose.generate()}
    Shortcut {sequence:"Ctrl+Enter";enabled:!win.modalOpen&&compose.visible;onActivated:compose.generate()}
    Shortcut {sequence:"Ctrl+O";enabled:!win.modalOpen;onActivated:backend.importFiles()}
    Shortcut {sequence:"Ctrl+Shift+O";enabled:!win.modalOpen;onActivated:backend.pickFolder("import","")}
    Shortcut {sequence:"Ctrl+R";enabled:!win.modalOpen;onActivated:referenceDialog.show(null)}
    Shortcut {sequence:"Ctrl+M";enabled:!win.modalOpen;onActivated:tuningDialog.show()}
    Shortcut {sequence:"Ctrl+D";enabled:!win.modalOpen;onActivated:detailsDialog.show()}
    Shortcut {sequence:"Ctrl+Shift+L";enabled:!win.modalOpen&&!!win.reviewTarget;onActivated:timingDialog.show(win.findTrack(win.reviewTarget[0]))}
    Shortcut {sequence:"Ctrl+L";enabled:!win.modalOpen;onActivated:lyricsDialog.show()}
    Shortcut {sequence:"Ctrl+.";enabled:!win.modalOpen;onActivated:appearanceDialog.show()}
    Shortcut {sequence:"Ctrl+-";enabled:!win.modalOpen;onActivated:win.changeZoom(-1)}
    Shortcut {sequences:["Ctrl++","Ctrl+="];enabled:!win.modalOpen;onActivated:win.changeZoom(1)}
    Shortcut {sequence:"Ctrl+Alt+0";enabled:!win.modalOpen;onActivated:win.changeZoom(0)}
    Shortcut {sequence:"Ctrl+Alt+M";enabled:!win.modalOpen;onActivated:settingsDialog.show(1)}
    Shortcut {sequence:"Ctrl+Alt+D";enabled:!win.modalOpen;onActivated:win.createSet()}
    Shortcut {sequence:"Ctrl+Shift+D";enabled:!win.modalOpen;onActivated:if(win.page==="broadcast")autoDjDialog.showProgram();else autoDjDialog.show(win.page==="playlist"?win.playlistId:0)}
    Shortcut {sequence:"Ctrl+Return";autoRepeat:false;enabled:djDialog.opened&&win.dialogDepth===1&&!options.visible&&djDialog.canAccept;onActivated:djDialog.advance()}
    Shortcut {sequence:"Ctrl+Enter";autoRepeat:false;enabled:djDialog.opened&&win.dialogDepth===1&&!options.visible&&djDialog.canAccept;onActivated:djDialog.advance()}
    Shortcut {sequence:"Ctrl+Alt+K";enabled:!win.modalOpen;onActivated:settingsDialog.show(3)}
    Shortcut {sequence:"Ctrl+Alt+U";enabled:!win.modalOpen;onActivated:usageDialog.show()}
    Shortcut {sequence:"Ctrl+,";enabled:!win.modalOpen;onActivated:settingsDialog.show()}
    Shortcut {sequence:"Ctrl+I";enabled:!win.modalOpen&&!!win.selected;onActivated:win.inspect(win.selected)}
    Shortcut {sequence:"Ctrl+Shift+E";enabled:!win.modalOpen&&!collection.bin&&(!!win.reviewTarget||(win.page==="media"&&collection.ids.length>0));onActivated:exportSet.show(collection.choosing?collection.chosen:collection.ids,win.page==="album"||win.page==="playlist"?win.heading:"")}
    Shortcut {sequence:"Ctrl+E";enabled:!win.modalOpen&&(win.page==="media"?!!win.reviewTarget:!!win.selected);onActivated:if(win.page==="media")collection.media.exportSelected();else exportDialog.show(win.selected)}
    Shortcut {sequence:"F2";enabled:!win.modalOpen&&!collection.bin&&(win.page==="media"||collection.choosing?!!win.reviewTarget:!!win.selected);onActivated:if(collection.choosing)collection.editSelected();else editor.show(win.selected)}
    Shortcut {sequence:"Ctrl+P";enabled:!win.modalOpen&&!collection.bin&&(win.page==="media"?!!win.reviewTarget:!!win.selected);onActivated:{
        if(collection.choosing && collection.chosen.length)addDialog.showMany(collection.chosen)
        else addDialog.show(win.selected)
    }}
    Shortcut {sequence:"Ctrl+A";enabled:win.freeKeys&&win.isCollection;onActivated:collection.selectAll()}
    Shortcut {sequence:"Space";enabled:win.freeKeys;onActivated:if(win.monitoring)win.stopMonitor();else player.toggleCurrent()}
    Shortcut {sequence:"Left";enabled:win.freeKeys;onActivated:player.jump(-10)}
    Shortcut {sequence:"Right";enabled:win.freeKeys;onActivated:player.jump(10)}
    Shortcut {sequence:"Ctrl+Right";enabled:win.freeKeys;onActivated:player.skip(1,false)}
    Shortcut {sequence:"Ctrl+Left";enabled:win.freeKeys;onActivated:player.skip(-1,false)}
    Shortcut {sequence:"Ctrl+Z";enabled:win.freeKeys&&!!backend.library.undo;onActivated:backend.request({op:"undo"})}
    Shortcut {sequence:"Ctrl+Shift+Z";enabled:win.freeKeys&&!!backend.library.redo;onActivated:backend.request({op:"redo"})}
    Shortcut {sequence:"Ctrl+G";enabled:!win.modalOpen&&win.page!=="media";onActivated:win.gridMode=!win.gridMode}
    Shortcut {sequence:"F5";enabled:!win.modalOpen;onActivated:backend.request({op:"refresh"})}
    Shortcut {sequence:"F1";enabled:!win.modalOpen;onActivated:help.show()}
    Shortcut {sequence:"Ctrl+Shift+F1";enabled:win.ready&&!win.modalOpen;onActivated:welcome.show()}
    Shortcut {sequence:"Ctrl+?";enabled:!win.modalOpen;onActivated:help.show(true)}
    Shortcut {sequence:"?";enabled:win.freeKeys;onActivated:help.show(true)}
    Shortcut {sequence:"Ctrl+Q";onActivated:win.close()}
    Shortcut {sequence:"Ctrl+W";onActivated:win.close()}
    Shortcut {sequence:"Escape";enabled:!win.modalOpen;onActivated:{if(search.activeFocus)search.clear();else if(collection.choosing)collection.endSelection();body.forceActiveFocus()}}
}
