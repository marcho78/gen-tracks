pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Modal {
    id: dialog
    objectName:"batchPlanner"
    property bool review:false
    property bool editing:false
    property int token:0
    property real progress:0
    property string issue:""
    property int destination:0
    property string writer:"instant"
    property string remote:""
    property var tracks:[]
    property var captionLimits:[]
    property var instantPrompts:[]
    property bool tempoLocked:false
    property bool keyLocked:false
    property int current:0
    property int resultDiversity:0
    property string previousWriter:""
    property string previousRemote:""
    readonly property bool busy:token!==0
    readonly property bool small:width<ui.px(658)
    readonly property bool album:compose.batchMode==="album"
    readonly property bool external:writer==="openrouter"
    readonly property var account:accounts.state("openrouter")
    readonly property var rate:external?routerPicker.catalog.find(m=>m.id===remote):null
    readonly property var writers:trackTitles.writerOptions.filter(w=>w.key!=="auto"&&w.icon!=="download")
    readonly property bool unavailable:writer!=="instant"&&!external&&
        (!!backend.mediaJobs||!!win.running||!!win.installingId||!!win.coverRendering||podcast.busy)
    readonly property bool duplicateName:!destination&&win.playlists.some(p=>p.name.trim().toLowerCase()===groupName.text.trim().toLowerCase())
    readonly property var destinationList:win.manualPlaylists.find(p=>p.id===destination)
    readonly property bool validName:!!groupName.text.trim()&&!duplicateName&&(!destination||!!destinationList)
    readonly property var problem:findInvalid()
    readonly property int invalid:problem?.index??-1
    readonly property var plan:({name:groupName.text.trim(),mode:compose.batchMode,diversity:resultDiversity,tracks:tracks})
    readonly property string summary:[compose.genre||qsTr("Any genre"),qsTr("%Ln tracks","",compose.count),ui.time(compose.seconds),ui.model(compose.modelId)].join("  ·  ")
    targetWidth:ui.px(review?846:602)
    gap:ui.px(win.compactHeight?8:13)
    heading:review?qsTr("Review tracks"):compose.modeName
    protect:true
    confirmText:compose.submitting?qsTr("Queuing…"):busy?qsTr("Planning…"):
        review?(!compose.usable?qsTr("Choose model"):small?qsTr("Generate"):qsTr("Generate %Ln tracks","",tracks.length)):
        external?(!account.configured?qsTr("Add API key"):qsTr("Send to OpenRouter")):qsTr("Create plan")
    confirmIcon:review?(compose.cloud?"cloud":"sparkles"):external?"cloud":"wand-sparkles"
    canAccept:!busy&&!compose.submitting&&validName&&
        (review?(tracks.length===compose.count&&invalid<0):!unavailable&&(!external||(!account.busy&&!!remote)))
    cancelText:busy?qsTr("Stop"):review?qsTr("Save draft"):qsTr("Cancel")
    extraText:busy?"":review?qsTr("Replan"):tracks.length?qsTr("Back to tracks"):""
    extraIcon:review?"sliders-horizontal":"arrow-left"
    onExtra:{
        if(compose.submitting)return
        issue=""
        review=!review
    }
    onDismiss:{
        if(compose.submitting)return
        if(busy){stop();return}
        if(tracks.length)save()
        close()
    }
    onAboutToHide:stop()
    onAccepted:{
        if(!canAccept)return
        if(review){submit();return}
        if(external&&!account.configured){settingsDialog.show(3);return}
        if(tracks.length){
            win.ask(qsTr("Replace this plan?"),qsTr("A new plan replaces all edited titles and prompts."),qsTr("Replace"),()=>request(),false)
        }else request()
    }
    function lengthOf(text){
        return /[\uD800-\uDBFF]/.test(text)?ui.characters(text).length:text.length
    }
    function limit(index,text){
        if(captionLimits[index]==null||captionLimits[index]>=2002+lengthOf(compose.genre))return 2000
        const prefix=lengthOf(ui.musicCaption(text,compose.genre))-lengthOf(text.trim())
        return Math.max(0,Math.min(2000,captionLimits[index]-prefix))
    }
    function findInvalid(){
        const titles=new Map(), prompts=new Map()
        for(let i=0;i<tracks.length;i++){
            const song=tracks[i], n=i+1
            const name=song.title.trim().toLowerCase().replace(/\s+/g," ")
            const text=song.prompt.toLowerCase().replace(/[\s.,:;!?_+&\/()\x27\x22\[\]{}-]+/g,"")
            if(!name||lengthOf(song.title)>160)
                return {index:i,field:trackName,message:qsTr("Give track %1 a title of up to 160 characters.").arg(n)}
            if(titles.has(name))
                return {index:i,field:trackName,message:qsTr("Tracks %1 and %2 have the same title.").arg(titles.get(name)).arg(n)}
            if(!text)
                return {index:i,field:trackPrompt.editor,message:qsTr("Add a prompt for track %1.").arg(n)}
            if(prompts.has(text))
                return {index:i,field:trackPrompt.editor,message:qsTr("Tracks %1 and %2 have the same prompt.").arg(prompts.get(text)).arg(n)}
            const budget=limit(i,song.prompt)
            if(lengthOf(song.prompt)>budget)
                return {index:i,field:trackPrompt.editor,message:qsTr("Shorten the prompt for track %1 to %2 characters.").arg(n).arg(budget)}
            if(song.bpm!==0&&(song.bpm<30||song.bpm>300))
                return {index:i,field:tempo,message:qsTr("Set track %1 to 30–300 BPM or clear the field for Auto.").arg(n)}
            titles.set(name,n)
            prompts.set(text,n)
        }
        return null
    }
    function fix(){
        if(!problem)return
        const field=problem.field
        select(problem.index)
        field.forceActiveFocus()
        field.selectAll()
    }
    function chooseWriter(id){
        writer=id
        issue=""
        if(external)accounts.check("openrouter")
    }
    function show(){
        const saved=compose.resumable?compose.batchPlan:null
        const preferred=promptWriter.resolve(promptWriter.preference)
        const choice=saved?.writer||preferred
        remote=saved?.remote||(promptWriter.preference==="follow"?trackTitles.defaultRemote:promptWriter.savedModel||backend.status.writer)||"openrouter/free"
        chooseWriter(writers.some(w=>w.key===choice)?choice:trackTitles.preferred?.id||"instant")
        destination=compose.destination
        let name=compose.title.trim()||[compose.genre,compose.modeName].filter(Boolean).join(" ")
        if(!compose.title.trim()&&!destination){
            const base=name.slice(0,84)
            let i=2
            name=base
            while(win.playlists.some(p=>p.name.toLowerCase()===name.toLowerCase()))name=base+" "+i++
        }
        groupName.text=saved?.plan?.name||name
        tracks=[]
        review=false
        issue=""
        if(saved)receive(saved)
        open()
    }
    function request(){
        if(!canAccept)return
        issue=""
        progress=0
        token=++win.operation
        // The primary button becomes disabled. Keep Escape on this dialog.
        contentItem.forceActiveFocus()
        const recipe=ui.clone(compose.recipe)
        recipe.title=groupName.text.trim()
        const request={recipe,writer,count:compose.count,mode:compose.batchMode,diversity:compose.diversity}
        if(external){request.remote=remote;request.allow_cloud=true}
        backend.request({op:"local",token,task:{kind:"planBatch",request}})
    }
    function stop(){
        if(!busy)return
        backend.request({op:"stopLocal",token})
        token=0
    }
    function receive(value){
        captionLimits=value.captionLimits||[]
        instantPrompts=value.plan.instant_prompts||[]
        tempoLocked=!!value.tempoLocked
        keyLocked=!!value.keyLocked
        resultDiversity=value.plan.diversity
        previousWriter=writer
        previousRemote=remote
        tracks=ui.clone(value.plan.tracks)
        review=true
        select(Math.min(value.current||0,tracks.length-1))
    }
    function select(index){
        if(!tracks[index])return
        editing=false
        current=index
        const song=tracks[index]
        trackName.text=song.title
        trackPrompt.text=song.prompt
        tempo.text=song.bpm?String(song.bpm):""
        editing=true
        Qt.callLater(()=>songs.positionViewAtIndex(current,ListView.Contain))
    }
    function update(field,value){
        if(!editing||!tracks[current]||tracks[current][field]===value)return
        const next=tracks.slice()
        const t=Object.assign({},next[current])
        t[field]=value
        next[current]=t
        tracks=next
        if(field==="prompt"&&instantPrompts.includes(current+1))instantPrompts=instantPrompts.filter(n=>n!==current+1)
        issue=""
    }
    function save(){
        if(!tracks.length)return
        compose.title=groupName.text.trim()
        compose.destination=destination
        compose.batchPlan={key:compose.planKey,plan:ui.clone(Object.assign({},plan,{instant_prompts:instantPrompts})),tempoLocked,keyLocked,captionLimits,current,writer:previousWriter,remote:previousRemote}
        win.saveDraft()
    }
    function submit(){
        if(!compose.requireModel())return
        save()
        const action={op:"generate",recipe:ui.clone(compose.recipe),count:tracks.length,playlist:destination||null,plan:ui.clone(plan)}
        action.recipe.title=plan.name
        const send=()=>{
            if(compose.submitting)return
            compose.submitting=true
            backend.request(action)
        }
        if(compose.cloud)cloudConfirm.show(action.recipe,tracks.length,false,()=>{
            action.allow_cloud=true
            action.allow_reference_upload=!!action.recipe.reference
            send()
        })
        else win.checkDevices([action.recipe.model],send)
    }
    Connections {
        target:backend
        function onFailed(message){if(dialog.busy){dialog.token=0;dialog.issue=message}}
        function onEventReceived(e){
            if(!dialog.busy||e.token!==dialog.token)return
            if(e.event==="localProgress"){dialog.progress=Math.max(dialog.progress,e.progress);return}
            if(e.event!=="localResult")return
            dialog.token=0
            if(e.error||e.value?.plan?.tracks?.length!==compose.count){
                dialog.issue=e.error||qsTr("The plan was incomplete. Try another writer or use Instant.")
                return
            }
            dialog.receive(e.value)
            dialog.save()
        }
    }

    RowLayout {
        Layout.fillWidth:true;spacing:ui.px(8)
        Glyph{name:dialog.album?"disc-3":"list-music";tint:ui.active}
        Txt {
            text:dialog.summary;Layout.fillWidth:true;horizontalAlignment:Text.AlignLeft
            font.weight:Font.Medium;color:ui.soft
        }
        Txt {
            visible:dialog.review&&!dialog.small
            text:compose.modeName+"  ·  "+qsTr("Diversity")+"  "+dialog.resultDiversity+"%"
            color:ui.active;font.pixelSize:ui.sm
        }
    }
    GridLayout {
        Layout.fillWidth:true;columns:2
        columnSpacing:ui.px(12);rowSpacing:ui.px(6)
        enabled:!dialog.busy&&!compose.submitting
        Txt {text:dialog.album?qsTr("Album title"):qsTr("Collection name");color:ui.muted;font.pixelSize:ui.sm}
        Txt {text:qsTr("Playlist");color:ui.muted;font.pixelSize:ui.sm}
        Field {
            id:groupName;objectName:"batchName"
            Layout.fillWidth:true;Layout.preferredWidth:1
            placeholderText:dialog.album?qsTr("Album title"):qsTr("Collection name")
            maximumLength:90
            onTextEdited:dialog.issue=""
        }
        Pick {
            objectName:"batchDestination"
            Layout.fillWidth:true;Layout.preferredWidth:1;implicitHeight:groupName.implicitHeight
            value:dialog.destination;items:compose.batchDestinations
            placeholder:qsTr("Choose playlist")
            menuWidth:ui.px(286)
            onSelected:key=>{dialog.destination=key;dialog.issue=""}
        }
    }
    Txt {
        visible:dialog.duplicateName||!!dialog.destination&&!dialog.destinationList
        text:dialog.duplicateName?qsTr("That playlist exists. Choose it above or enter a new name."):qsTr("Choose another playlist.")
        color:ui.orange;Layout.fillWidth:true;wrapMode:Text.Wrap;font.pixelSize:ui.sm
    }
    ColumnLayout {
        visible:!dialog.review&&!dialog.busy
        Layout.fillWidth:true;spacing:dialog.gap
        Rectangle {
            Layout.fillWidth:true
            implicitHeight:diversityCard.implicitHeight+2*ui.px(15)
            color:ui.alpha(ui.active,ui.light?0.07:0.05)
            border.color:ui.alpha(ui.active,0.18);radius:ui.panel
            ColumnLayout {
                id:diversityCard
                anchors.fill:parent;anchors.margins:ui.px(15);spacing:ui.px(6)
                RowLayout {
                    Layout.fillWidth:true
                    Txt {text:qsTr("Diversity");font.weight:Font.DemiBold}
                    // Each shape represents a track. As diversity grows their
                    // contours and colours diverge, while the album keeps a common hue.
                    RowLayout {
                        Layout.fillWidth:true;Layout.leftMargin:ui.px(14);Layout.rightMargin:ui.px(14)
                        spacing:ui.px(8);visible:dialog.width>ui.px(430)
                        Repeater {
                            model:dialog.visible&&!dialog.review?Math.min(compose.count,7):0
                            Item {
                                id:wave
                                required property int index
                                Layout.fillWidth:true;Layout.preferredHeight:ui.px(25)
                                readonly property real spread:compose.diversity/100
                                readonly property color tint:ui.mix(ui.active,index%2?ui.pink:ui.orange,spread*(index%4)* (dialog.album?0.12:0.29))
                                Repeater {
                                    model:11
                                    Rectangle {
                                        required property int index
                                        readonly property real shape:Math.sin(index*0.47)
                                        readonly property real shift:Math.sin((wave.index+1)*0.83+index*(0.34+wave.index*0.09))
                                        width:Math.max(1,wave.width/16);radius:width/2
                                        x:(index+0.5)*wave.width/11-width/2
                                        y:(wave.height-height)/2
                                        height:wave.height*(0.16+0.77*Math.abs(shape*(1-wave.spread)+shift*wave.spread))
                                        color:wave.tint
                                    }
                                }
                            }
                        }
                    }
                    Item{Layout.fillWidth:true;visible:dialog.width<=ui.px(430)}
                    Txt {text:compose.diversity+"%";color:ui.active;font.weight:Font.DemiBold;horizontalAlignment:Text.AlignRight;Layout.minimumWidth:ui.px(45)}
                }
                Slider {
                    id:diversitySlider;objectName:"batchDiversity"
                    Layout.fillWidth:true
                    from:0;to:100;stepSize:1;value:compose.diversity
                    implicitHeight:ui.px(26);leftPadding:ui.px(8);rightPadding:leftPadding
                    Accessible.name:qsTr("Diversity")
                    onMoved:compose.diversity=Math.round(value)
                    background:Rectangle {
                        x:diversitySlider.leftPadding;width:diversitySlider.availableWidth
                        anchors.verticalCenter:parent.verticalCenter;height:ui.px(5);radius:height/2
                        color:ui.border
                        Rectangle {
                            x:diversitySlider.mirrored?parent.width-width:0
                            width:diversitySlider.position*parent.width;height:parent.height
                            radius:height/2;color:ui.active
                        }
                    }
                    handle:Rectangle {
                        x:diversitySlider.leftPadding+diversitySlider.visualPosition*diversitySlider.availableWidth-width/2
                        y:(diversitySlider.height-height)/2
                        width:ui.px(17);height:width;radius:width/2
                        border.color:ui.active;border.width:diversitySlider.visualFocus?4:2
                        color:ui.ink
                    }
                }
                RowLayout {
                    Layout.fillWidth:true
                    Txt {text:qsTr("Subtle");color:ui.muted;font.pixelSize:ui.sm}
                    Item {Layout.fillWidth:true}
                    Txt {text:qsTr("Adventurous");color:ui.muted;font.pixelSize:ui.sm}
                }
                Txt {
                    Layout.fillWidth:true;Layout.topMargin:ui.px(4);wrapMode:Text.Wrap;color:ui.soft;font.pixelSize:ui.sm
                    text:dialog.album?qsTr("A shared sound connects the opening, peak and finale. Finished songs also appear together in Albums."):
                        qsTr("Vary the melodies, instruments, grooves and arrangements while keeping the genre.")
                }
            }
        }
        RowLayout {
            Layout.fillWidth:true
            Txt {text:qsTr("Plan writer");Layout.fillWidth:true}
            Pick {
                objectName:"batchWriter";items:dialog.writers;value:dialog.writer
                menuWidth:ui.px(290);Layout.maximumWidth:dialog.width*0.59
                onSelected:key=>dialog.chooseWriter(key)
            }
        }
        RowLayout {
            visible:dialog.external;Layout.fillWidth:true
            Btn {
                objectName:"batchRouterModel";Layout.fillWidth:true;kind:"outline";symbol:"cloud";iconColor:ui.pink;arrow:true
                text:dialog.remote
                onClicked:routerPicker.show(dialog.remote,id=>{dialog.remote=id;dialog.issue=""})
            }
            Btn {symbol:"chart-column";hint:qsTr("API usage");onClicked:usageDialog.show()}
            Btn {symbol:"key-round";hint:qsTr("Cloud API keys");onClicked:settingsDialog.show(3)}
        }
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap;font.pixelSize:ui.sm
            visible:dialog.external&&!!dialog.rate
            text:dialog.rate?qsTr("Input / output per million tokens")+"  ·  "+routerPicker.cost(dialog.rate):""
            color:dialog.rate?.free?ui.green:ui.muted
        }
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap;font.pixelSize:ui.sm
            color:dialog.unavailable?ui.orange:ui.muted
            text:dialog.unavailable?qsTr("The local writer is busy. Wait or choose Instant."):
                dialog.external?qsTr("OpenRouter receives the name, prompt and musical directions. Text requests may cost money. Lyrics and audio stay private.")+"  ·  "+qsTr("%Ln requests","",Math.ceil(compose.count/10)):
                dialog.writer==="instant"?qsTr("Plan offline without loading a model. Review every track before generating audio."):
                qsTr("The local writer unloads before audio generation. Review every track first.")
        }
    }
    RowLayout {
        visible:dialog.busy;Layout.fillWidth:true;Layout.minimumHeight:ui.px(88);spacing:ui.px(15)
        BusyIndicator{implicitHeight:ui.px(35);implicitWidth:implicitHeight;running:dialog.busy}
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap
            text:qsTr("Planning tracks with %1…").arg(dialog.external?dialog.remote:dialog.writers.find(w=>w.key===dialog.writer)?.label||"")
        }
        Txt {text:Math.round(dialog.progress*100)+"%";color:ui.active}
    }
    Divider {visible:dialog.review;Layout.fillWidth:true}
    GridLayout {
        visible:dialog.review
        enabled:!compose.submitting
        Layout.fillWidth:true
        columns:dialog.small?1:2
        rowSpacing:ui.px(9);columnSpacing:ui.px(18)
        ListView {
            id:songs;objectName:"batchSongs"
            readonly property real rowHeight:dialog.small?ui.px(44):editor.implicitHeight/5
            Layout.preferredHeight:dialog.small?Math.min(2.4,count)*rowHeight:editor.implicitHeight
            Layout.preferredWidth:ui.px(250)
            Layout.fillWidth:dialog.small
            model:dialog.tracks.length
            currentIndex:dialog.current
            clip:true
            boundsBehavior:Flickable.StopAtBounds
            ScrollBar.vertical:ScrollBar {
                width:ui.px(6)
                policy:songs.contentHeight>songs.height+1?ScrollBar.AlwaysOn:ScrollBar.AlwaysOff
            }
            Keys.onUpPressed:if(dialog.current>0)dialog.select(dialog.current-1)
            Keys.onDownPressed:if(dialog.current+1<count)dialog.select(dialog.current+1)
            delegate:AbstractButton {
                id:row
                required property int index
                readonly property var song:dialog.tracks[index]||{}
                readonly property bool selected:dialog.current===index
                objectName:"batchRow"+index
                width:songs.width-ui.px(10);height:songs.rowHeight
                Accessible.name:(index+1)+" "+song.title
                Accessible.role:Accessible.ListItem
                Accessible.selected:selected
                hoverEnabled:true
                focusPolicy:Qt.ClickFocus
                onClicked:dialog.select(index)
                HoverHandler{cursorShape:Qt.PointingHandCursor}
                background:Rectangle {
                    radius:ui.radius
                    color:row.selected?ui.selected:row.hovered?ui.hover:"transparent"
                    border.color:row.visualFocus?ui.active:"transparent"
                }
                contentItem:RowLayout {
                    spacing:ui.px(9)
                    Txt {
                        Layout.leftMargin:ui.px(9);font.pixelSize:ui.sm;font.weight:Font.DemiBold
                        text:String(row.index+1).padStart(2,"0")
                        color:dialog.invalid===row.index?ui.orange:row.selected?ui.active:ui.muted
                    }
                    ColumnLayout {
                        Layout.fillWidth:true;spacing:ui.px(2)
                        Txt {Layout.fillWidth:true;text:row.song.title||qsTr("Track title");font.weight:Font.DemiBold;color:row.selected?ui.active:ui.ink}
                        Txt {
                            visible:!dialog.small;Layout.fillWidth:true;font.pixelSize:ui.sm;color:ui.muted
                            text:[row.song.bpm?qsTr("%1 BPM").arg(row.song.bpm):"",row.song.key].filter(Boolean).join("  ·  ")
                        }
                    }
                    Glyph {
                        visible:dialog.invalid===row.index||row.selected
                        Layout.rightMargin:ui.px(6);edge:ui.px(15)
                        name:dialog.invalid===row.index?"circle-alert":win.rtl?"chevron-left":"chevron-right"
                        tint:dialog.invalid===row.index?ui.orange:ui.active
                    }
                }
            }
        }
        ColumnLayout {
            id:editor
            Layout.fillWidth:true;spacing:ui.px(7)
            RowLayout {
                Layout.fillWidth:true
                Txt {
                    text:qsTr("Track %1 of %2").arg(dialog.current+1).arg(dialog.tracks.length)
                    color:ui.active;font.weight:Font.DemiBold;Layout.fillWidth:true
                }
                Btn {
                    objectName:"batchPrevious";hint:qsTr("Previous track");symbol:win.rtl?"chevron-right":"chevron-left"
                    implicitHeight:ui.px(27);enabled:dialog.current>0
                    onClicked:dialog.select(dialog.current-1)
                }
                Btn {
                    objectName:"batchNext";hint:qsTr("Next track");symbol:win.rtl?"chevron-left":"chevron-right"
                    implicitHeight:ui.px(27);enabled:dialog.current+1<dialog.tracks.length
                    onClicked:dialog.select(dialog.current+1)
                }
            }
            Field {
                id:trackName;objectName:"batchTrackTitle"
                Layout.fillWidth:true;maximumLength:160
                font.weight:Font.DemiBold;placeholderText:qsTr("Track title")
                onTextEdited:dialog.update("title",text)
            }
            RowLayout {
                Layout.fillWidth:true
                Txt {
                    objectName:"batchPromptLabel"
                    text:dialog.instantPrompts.includes(dialog.current+1)?qsTr("Prompt")+"  ·  "+qsTr("Instant"):qsTr("Prompt")
                    font.pixelSize:ui.sm;color:ui.muted;Layout.fillWidth:true
                }
                Txt {
                    readonly property int used:dialog.lengthOf(trackPrompt.text)
                    readonly property int budget:dialog.limit(dialog.current,trackPrompt.text)
                    text:used+" / "+budget;font.pixelSize:ui.sm;color:used>budget?ui.orange:ui.muted
                }
            }
            Memo {
                id:trackPrompt;objectName:"batchTrackPrompt"
                Layout.fillWidth:true
                Layout.preferredHeight:ui.px(dialog.small?118:win.compactHeight?126:148)
                placeholder:qsTr("Describe this track")
                onTextChanged:dialog.update("prompt",text)
            }
            RowLayout {
                Layout.fillWidth:true;spacing:ui.px(8)
                Field {
                    id:tempo;objectName:"batchTempo";placeholderText:qsTr("Auto");Accessible.name:qsTr("Tempo")
                    validator:IntValidator{bottom:30;top:300;locale:"C"}
                    enabled:!dialog.tempoLocked;maximumLength:3
                    implicitWidth:ui.px(82)
                    onTextEdited:dialog.update("bpm",Number(text)||0)
                }
                Txt {text:"BPM";font.pixelSize:ui.sm;color:ui.muted}
                Item {Layout.fillWidth:true}
                Txt {text:qsTr("Musical key");color:ui.muted;font.pixelSize:ui.sm;visible:dialog.width>=ui.px(750)}
                Pick {
                    objectName:"batchKey";value:dialog.tracks[dialog.current]?.key||"";enabled:!dialog.keyLocked
                    placeholder:value||qsTr("Auto")
                    Layout.minimumWidth:ui.px(136);implicitHeight:tempo.implicitHeight
                    items:ui.musicalKeys
                    onSelected:key=>dialog.update("key",key)
                }
            }
        }
    }
    Txt {
        visible:dialog.review&&(dialog.instantPrompts.length>0||dialog.tempoLocked||dialog.keyLocked||!compose.instrumental||!!compose.reference||compose.sameSeed)
        Layout.fillWidth:true;wrapMode:Text.Wrap;color:ui.muted;font.pixelSize:ui.sm
        text:[dialog.instantPrompts.length?qsTr("Instant filled in missing or repeated prompts."):"",
            dialog.tempoLocked||dialog.keyLocked?qsTr("Tempo or key set in Studio stays fixed."):"",
            !compose.instrumental?qsTr("All songs use the same lyrics."):"",
            compose.reference?qsTr("All songs use the same reference."):"",
            compose.sameSeed?qsTr("All songs use the same seed."):""].filter(Boolean).join(" ")
    }
    RowLayout {
        visible:!!dialog.issue||(dialog.review&&!!dialog.problem)
        Layout.fillWidth:true
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap;font.pixelSize:ui.sm;color:ui.orange
            text:dialog.issue||dialog.problem?.message||""
        }
        Btn {
            objectName:"batchFix"
            visible:dialog.review&&!!dialog.problem&&!dialog.issue
            symbol:"pencil";text:qsTr("Edit track");kind:"subtle";textSize:ui.sm
            onClicked:dialog.fix()
        }
    }
}
