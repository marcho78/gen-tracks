pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id:workspace
    readonly property Design ui: Design { followZoom: workspace.visible }
    objectName:"podcastPage"
    spacing:ui.px(win.shortWindow?9:14)
    property int step:0
    readonly property bool direct:project.direct??(!!project.content&&!project.topic)
    property var project:blank()
    readonly property int musicList:project.musicList&&lists.some(p=>p.key===project.musicList)?project.musicList:0
    property var output:null
    property var lastEdit:null
    property bool dirty:false
    property int token:0
    property int previewId:0
    property var previewTrack:null
    property var lastSpeaker:({})
    property string action:""
    property string stage:""
    property real progress:0
    property string installId:""
    property string previewing:""
    property var onComplete:null
    property var onError:null
    readonly property bool busy:!!action
    readonly property bool narrow:width<ui.px(780)
    readonly property bool tight:width<ui.px(535)
    readonly property var enginesList:backend.status.podcast?.engines||[]
    readonly property var available:backend.status.podcast?.writers||{}
    readonly property var localWriters:backend.status.podcast?.localWriters||[]
    readonly property var episodes:backend.library.episodes||[]
    readonly property var speakers:project.hosts
    readonly property var parts:project.segments
    readonly property var hostChoices:speakers.map((h,i)=>({key:i+1,label:h.name||qsTr("Host %1").arg(i+1),color:colorFor(i),icon:"mic"}))
    readonly property var writers:[
        {key:"managed",label:qsTr("Local models"),icon:"monitor"},
        {key:"ollama",label:"Ollama",icon:"server"},
        {key:"local",label:qsTr("Local endpoint"),icon:"server"},
        {key:"claude",label:"Claude Code",icon:"command"},
        {key:"codex",label:"Codex",icon:"command"},
        {key:"agy",label:"Antigravity · Gemini",icon:"gem"},
        {key:"gemini",label:"Gemini CLI",icon:"gem"},
        {key:"openrouter",label:"OpenRouter",icon:"cloud"}
    ]
    readonly property string writerName:project.writer==="managed"?
        localWriters.find(w=>w.id===project.model)?.name||qsTr("Local models"):
        project.writer==="omarchy"?qsTr("Local models"):writers.find(e=>e.key===project.writer)?.label||""
    readonly property bool localWriter:["managed","omarchy","ollama","local"].includes(project.writer)
    readonly property var sourceNames:({"none":qsTr("No sources"),"links":qsTr("Links and feeds"),"newsapi":"NewsAPI","tavily":"Tavily","reviewed":qsTr("Reviewed sources")})
    readonly property string sourceLabel:project.sources.length?qsTr("%Ln sources","",project.sources.length):sourceNames[project.lookup]||""
    readonly property var lists:win.manualPlaylists.map(p=>({key:p.id,label:p.name,icon:"list-music",tracks:p.members.filter(i=>{
        const t=win.findTrack(i)
        return t&&!t.meta.trashed&&!t.meta.kind&&t.meta.review!=="archive"
    })})).filter(row=>row.tracks.length)
    readonly property var music:parts.filter(s=>s.kind==="music")
    readonly property var voices:parts.filter(s=>spoken(s))
    readonly property var missing:speakers.filter((h,i)=>voices.some(s=>s.host===i+1)&&
        (!engine(h.engine)?.ready||(h.engine==="chatterbox"&&h.voice!=="default"&&!engine("kokoro")?.ready)))
    readonly property bool hasSpeech:parts.some(s=>s.kind!=="music")
    readonly property bool hasInput:!!(project.title.trim()||project.content.trim()||project.topic.trim()||parts.length)
    readonly property var playerTrack:output?win.findTrack(output.master):null
    readonly property real estimated:parts.reduce((total,s,i)=>{
        if(s.placement&&s.placement!=="after")return total
        if(spoken(s))return total+Math.max(1,(s.text||"").trim().split(/\s+/).length*60/145)/(speakers[s.host-1]?.speed||1)
        return total+(win.findTrack(s.track)?.duration||0)
    },0)
    function colorFor(i){return [ui.active,ui.orange,ui.blue][i%3]}
    function spoken(s){return s?.kind==="talk"||s?.kind==="station"}
    function engine(id){return enginesList.find(e=>e.id===id)}
    function host(i){
        return {name:["Alex","Sam","Jules"][i],engine:"kokoro",voice:["af_heart","am_michael","bf_emma"][i],speed:1}
    }
    function blank(){
        return {title:"",topic:"",content:"",direct:false,musicList:null,seed:null,minutes:3,writer:"omarchy",model:"",writerContext:0,endpoint:"",
            lookup:"none",links:"",search:"",sources:[],hosts:[host(0)],segments:[],gapMs:300,duckDb:14,cpu:false}
    }
    function restore(data){
        project=Object.assign(blank(),data)
        dirty=false
        output=null
        lastEdit=null
        step=parts.length?2:0
    }
    function save(){
        if(dirty){
            autosave.stop()
            backend.request({op:"podcastDraft",value:project})
            dirty=false
        }
    }
    function update(fields){
        project=Object.assign({},project,fields)
        if(!win.ready)return
        output=null
        dirty=true;autosave.restart()
    }
    function reset(){
        const begin=()=>{
            const old=project
            restore(Object.assign(blank(),{hosts:old.hosts,writer:old.writer,model:old.model,writerContext:old.writerContext,endpoint:old.endpoint,cpu:old.cpu}))
            dirty=true;save()
        }
        if(hasInput&&!output)win.ask(qsTr("Start a new episode?"),qsTr("This replaces the current draft. Finished episodes stay in your library."),qsTr("New episode"),begin)
        else begin()
    }
    function openEpisode(id){
        if(busy)return
        const load=()=>backend.request({op:"episode",id:id})
        if(hasInput&&!output)win.ask(qsTr("Open this episode?"),qsTr("This replaces the current draft with an editable copy. Your finished episodes are safe."),qsTr("Open episode"),load,false)
        else load()
    }
    function fromLibrary(track,words=false){
        if(!track||busy)return
        win.go("podcast")
        if(!words&&track.source==="podcast"&&episodes.some(e=>e.id===track.id)){
            openEpisode(track.id)
            return
        }
        step=2
        if(words){
            partDialog.show(parts.length,"talk",false,track.recipe.lyrics)
        }else{
            insert(parts.length,[{kind:track.meta.kind?"recording":"music",track:track.id,placement:"after"}])
        }
    }
    function setHost(i,fields){
        const list=speakers.slice()
        list[i]=Object.assign({},list[i],fields)
        update({hosts:list})
    }
    function count(n){
        const change=()=>{
            const list=speakers.slice(0,n)
            while(list.length<n)list.push(host(list.length))
            update({hosts:list,segments:parts.map(s=>spoken(s)&&s.host>n?Object.assign({},s,{host:1}):s)})
            lastEdit=null
        }
        if(parts.some(s=>spoken(s)&&s.host>n))
            win.ask(qsTr("Reassign dialogue?"),qsTr("Lines from removed hosts will move to the first host."),qsTr("Reassign"),change,false)
        else change()
    }
    function edit(list){
        if(list.length>400){win.notice(qsTr("An episode can have up to 400 parts."));return}
        lastEdit=parts.slice()
        update({segments:list})
    }
    function insert(at,values,replace=false){
        const list=parts.slice()
        list.splice(at,replace?1:0,...values)
        edit(list)
        order.reveal(at)
    }
    function move(from,to){
        const list=parts.slice()
        const part=list.splice(from,1)[0]
        list.splice(to,0,part)
        edit(list);order.reveal(to)
    }
    function turn(at,kind,existing=false){partDialog.show(at,kind,existing)}
    function recordings(at,kind,existing=false){mediaDialog.show(at,kind,existing)}
    function history(){episodeDialog.open()}
    function engines(){engineDialog.open()}
    function sources(){sourceDialog.open()}
    function writer(fromTour=false){writerDialog.show(fromTour)}
    function showOrder(list){
        if(!list||!list.tracks.length)return
        const mixed=interleave(parts,list.tracks)
        edit(mixed);step=2
    }
    function interleave(turns,ids){
        if(!ids.length)return turns
        // Treat a song and the voice above its intro or outro as one part.
        const groups=[]
        for(const turn of turns){
            if(turn.placement&&turn.placement!=="after"&&groups[groups.length-1]?.[0].kind==="music")
                groups[groups.length-1].push(turn)
            else groups.push([turn])
        }
        const list=[]
        let i=0
        for(let n=0;n<ids.length;n++){
            const pos=groups.length<=1?groups.length:Math.max(1,Math.min(groups.length-1,Math.round((n+1)*groups.length/(ids.length+1))))
            while(i<pos)list.push(...groups[i++])
            list.push({kind:"music",track:ids[n],placement:"after"})
        }
        while(i<groups.length)list.push(...groups[i++])
        return list
    }
    function run(request,success,fail=null){
        if(busy)return
        if(request.action!=="sample")stopSample()
        action=request.action
        progress=0;stage=""
        onComplete=success;onError=fail
        token=++win.operation
        backend.request({op:"local",token:token,task:{kind:"podcast",request:request}})
    }
    function cancel(){
        if(!busy)return
        backend.request({op:"stopLocal",token:token})
        if(action==="sample")backend.request({op:"closeEdit",token:token})
        token=0;action="";installId="";previewing="";onComplete=null;onError=null
    }
    function label(){
        const values=({"preparingSpeech":qsTr("Balancing voices"),"mixingShow":qsTr("Mixing the show"),"loadingVoice":qsTr("Loading a voice"),
            "speaking":qsTr("Recording voices"),"cpuVoice":qsTr("Preparing CPU speech"),"gpuVoice":qsTr("Preparing GPU speech"),
            "readingSources":qsTr("Reading sources"),"writingShow":qsTr("Writing the script"),"startingWriter":qsTr("Starting local writer"),
            "releasedWriter":qsTr("Writer unloaded"),"copy":qsTr("Reusing local files"),"retryWriter":qsTr("Redrafting dialogue"),
            "dependencies":qsTr("Installing dependencies"),"weights":qsTr("Downloading weights"),"verify":qsTr("Verifying files"),
            "checking":qsTr("Checking files"),"encoding":qsTr("Encoding audio"),"saving":qsTr("Saving episode")})
        return values[stage]||({install:qsTr("Setting up speech"),installWriter:qsTr("Setting up writer"),sample:qsTr("Preparing preview"),render:qsTr("Building episode"),
            script:qsTr("Reading script"),write:qsTr("Writing the script"),sources:qsTr("Reading sources"),textModel:qsTr("Checking local models")})[action]||qsTr("Working…")
    }
    function buildScript(){
        const directMode=direct
        if(!directMode&&project.writer==="omarchy"&&!available.omarchy){writer();return}
        if(!directMode&&project.writer==="managed"&&!localWriters.some(w=>w.id===project.model&&w.ready)){writer();return}
        const external=!directMode&&!localWriter
        const online=!directMode&&!["none","reviewed"].includes(project.lookup)
        const list=lists.find(p=>p.key===musicList)
        const generate=()=>{
            run({action:directMode?"script":"write",project:project,allowNetwork:online||external},v=>{
                let rows=v.segments
                if(list)rows=interleave(rows,list.tracks)
                if(rows.length>400){win.error(qsTr("Choose a shorter playlist or script."));return}
                let title=project.title.trim()
                if(!title)title=(project.topic||rows.find(s=>s.text)?.text||qsTr("New episode")).trim().split(/[.!?\n]/)[0].slice(0,68)
                const sources=directMode?project.sources:v.sources||[]
                update({segments:rows,title:title,sources:sources,lookup:sources.length?"reviewed":project.lookup})
                lastEdit=null
                step=2
                if(v.receipt?.tokens)win.notice(qsTr("%1 tokens used").arg(v.receipt.tokens))
                if(!directMode&&project.writer==="managed")win.notice(qsTr("Script ready · %1 unloaded").arg(writerName))
            })
        }
        const submit=()=>{
            if(online||external){
                const text=[]
                if(online)text.push(project.lookup==="links"?qsTr("Gen Tracks will open the public links you supplied."):
                    qsTr("Your search terms and site filters go to %1.").arg(sourceNames[project.lookup]))
                if(external)text.push(qsTr("%1 receives your topic, notes, host names and source excerpts. Its account limits, data policies and charges may apply. No audio is sent.").arg(writerName))
                win.ask(qsTr("Confirm this draft"),text.join("\n\n"),qsTr("Continue"),generate,false)
            }else generate()
        }
        if(parts.length)win.ask(qsTr("Replace the show order?"),qsTr("The new script will replace the current parts, including music and station IDs. Saved episodes and audio files stay in the library."),qsTr("Replace"),submit)
        else submit()
    }
    function render(){
        if(missing.length){engines();return}
        const bad=parts.findIndex((s,i)=>s.placement&&s.placement!=="after"&&parts[i-1]?.kind!=="music")
        if(bad>=0){order.reveal(bad);win.error(qsTr("Part %1 needs a song directly above it. Move a song there or choose After track.").arg(bad+1));return}
        save()
        run({action:"render",project:project},v=>{
            output=v
            backend.request({op:"refresh"})
            if(!visible)win.notice(qsTr("Your episode is ready"),qsTr("View"),()=>win.go("podcast"))
        })
    }
    function installWriter(item,reportProblem){
        win.ask(item.ready?qsTr("Check and repair %1?").arg(item.name):qsTr("Set up %1?").arg(item.name),
            qsTr("Download up to %1 into the models folder. Gen Tracks checks every weight file and reuses compatible files already on this computer.").arg(ui.modelSize(item.ready?item.bytes:item.downloadBytes))+
            "\n\n"+item.license,item.ready?qsTr("Repair"):qsTr("Set up"),()=>{
                reportProblem("")
                run({action:"installWriter",model:item.id},()=>{
                    backend.request({op:"scanModels"})
                    win.notice(qsTr("%1 is ready").arg(item.name))
                },reportProblem)
            },false)
    }
    function install(engine){
        const setup=()=>{
            installId=engine.id
            run({action:"install",engine:engine.id},()=>{
                backend.request({op:"scanModels"})
                win.notice(qsTr("%1 is ready").arg(engine.name))
            })
        }
        win.ask(qsTr("Set up %1?").arg(engine.name),
            engine.cudaUpgrade?qsTr("Reuse the verified voice files and install CUDA support. Allow %1 for setup.").arg(ui.modelSize(engine.spaceNeeded)):
            qsTr("Download %1 of voice files plus a private %2 runtime. Allow %3 for setup. Gen Tracks verifies the weights with SHA-256.").arg(ui.modelSize(engine.downloadBytes??engine.bytes)).arg(engine.setupBackend||engine.device?.backend||"CPU").arg(ui.modelSize(engine.spaceNeeded??engine.space)),qsTr("Set up"),setup,false)
    }
    function stopSample(keep=false){
        if(action==="sample"&&!voiceStudio.visible)cancel()
        if(sampleSound.item)sampleSound.item.stop()
        sampleSound.active=false
        if(!keep){
            if(previewId)backend.request({op:"closeEdit",token:previewId})
            previewId=0;previewTrack=null
        }
        previewing=""
    }
    function listen(track,source){
        if(backend.broadcast.active||!track){stopSample();return}
        if(player.playing)player.sound.pause()
        win.stopMonitor()
        sampleSound.active=true
        previewing=source
        sampleSound.item.begin(track,0)
    }
    function sample(h,text,source){
        if(previewing===source&&!busy){stopSample(true);return}
        stopSample()
        previewing=source
        run({action:"sample",host:h,text:text.slice(0,320),cpu:project.cpu,seed:project.seed},v=>{
            previewId=token
            previewTrack=v.track
            lastSpeaker=Object.assign({},h)
            listen(v.track,source)
        })
    }
    Timer{id:autosave;interval:400;onTriggered:workspace.save()}
    Loader{id:sampleSound;active:false;source:"AudioEngine.qml";visible:false}
    Binding{target:sampleSound.item;property:"level";value:player.volume;when:!!sampleSound.item}
    Connections{
        target:sampleSound.item;ignoreUnknownSignals:true
        function onFinished(){workspace.stopSample(true)}
        function onErrorMessage(message){workspace.stopSample();win.error(message)}
    }
    Connections{
        target:player
        function onPlayingChanged(){if(player.playing)workspace.stopSample()}
        function onBroadcastingChanged(){if(player.broadcasting)workspace.stopSample()}
    }
    onVisibleChanged:if(!visible){stopSample();save()}
    onStepChanged:stopSample()
    Connections{
        target:backend
        function onEventReceived(e){
            if(e.event==="episode"){
                workspace.restore(e.value.project)
                workspace.output=e.value
                workspace.dirty=true;workspace.save()
                workspace.step=2
                return
            }
            if(!workspace.busy||e.token!==workspace.token)return
            if(e.event==="localProgress"){
                if(e.stage)workspace.stage=e.stage
                workspace.progress=Math.min(1,Math.max(workspace.progress,e.progress||0))
            }
            if(e.event!=="localResult")return
            const done=workspace.onComplete,fail=workspace.onError,action=workspace.action
            workspace.action="";workspace.onComplete=null;workspace.onError=null;workspace.installId=""
            if(e.error){
                workspace.previewing=""
                if(fail)fail(e.error)
                else win.error(e.error,action==="write"&&project.writer==="managed"?project.model:"")
            }else if(action==="sample"&&!workspace.visible&&!voiceStudio.visible){
                backend.request({op:"closeEdit",token:e.token})
            }else if(done)done(e.value)
        }
    }

    RowLayout{
        Layout.fillWidth:true
        spacing:ui.px(4)
        Repeater{
            model:[qsTr("Script"),qsTr("Voices"),qsTr("Show order")]
            delegate:Btn{
                required property int index
                required property string modelData
                objectName:"podcastTab"+index
                active:workspace.step===index
                symbol:["text","mic-2","list-music"][index]
                hint:modelData+(index===2&&workspace.parts.length?"  "+workspace.parts.length:"")
                text:workspace.tight&&!active?"":hint
                font.weight:Font.DemiBold;pad:workspace.tight?ui.px(6):ui.px(13);implicitHeight:ui.px(36)
                onClicked:workspace.step=index
            }
        }
        Item{Layout.fillWidth:true}
        Txt{
            visible:workspace.width>=ui.px(943)&&!workspace.busy
            font.pixelSize:ui.sm;color:ui.muted
            text:workspace.dirty?qsTr("Saving…"):workspace.hasInput?qsTr("Draft saved locally"):""
        }
        Btn {
            objectName:"podcastVoiceOver";symbol:workspace.previewId?"bookmark":"mic"
            text:workspace.narrow?"":hint
            hint:workspace.previewId?qsTr("Save voice-over"):qsTr("New voice")
            ink:ui.active;textSize:ui.sm;pad:ui.px(9);implicitHeight:ui.px(36)
            enabled:!workspace.busy
            onClicked:if(workspace.previewId)voiceStudio.useTake();else voiceStudio.show()
        }
        Btn {
            objectName:"podcastSources";symbol:"files";text:workspace.tight?"":workspace.sourceLabel
            hint:workspace.tight?qsTr("Sources")+" · "+workspace.sourceLabel:qsTr("Sources")
            textSize:ui.sm;pad:ui.px(9);implicitHeight:ui.px(36)
            active:workspace.project.lookup!=="none";enabled:!workspace.busy
            onClicked:workspace.sources()
        }
    }
    Divider {Layout.fillWidth:true}
    PodcastScript {desk:workspace;Layout.fillWidth:true;Layout.fillHeight:true;visible:workspace.step===0;enabled:!workspace.busy}
    PodcastVoices {desk:workspace;Layout.fillWidth:true;Layout.fillHeight:true;visible:workspace.step===1;enabled:!workspace.busy}
    PodcastOrder {id:order;desk:workspace;Layout.fillWidth:true;Layout.fillHeight:true;visible:workspace.step===2;enabled:!workspace.busy}
    PodcastProgress {desk:workspace;visible:workspace.busy;Layout.fillWidth:true}
    Item{implicitHeight:ui.px(1)}
    PodcastSources {id:sourceDialog;desk:workspace}
    PodcastWriter {id:writerDialog;desk:workspace}
    PodcastEngines {id:engineDialog;desk:workspace}
    PodcastTurn {id:partDialog;desk:workspace}
    PodcastHistory {id:episodeDialog;desk:workspace}
    PodcastPicker {id:mediaDialog;desk:workspace}
}
