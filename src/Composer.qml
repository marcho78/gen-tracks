import QtQuick
import QtQuick.Layouts

Rectangle {
    id: creator
    readonly property Design ui: Design { followZoom: creator.visible }
    objectName: "studio"
    property string modelId: "flash"
    property string genre: ""
    property int seconds: 120
    property int count: 1
    property string batchMode: "variations"
    property int diversity: 75
    property var batchPlan: null
    readonly property bool planned: batchMode!=="variations"
    readonly property string modeName: batchMode==="album"?qsTr("Album"):planned?qsTr("Collection"):qsTr("Variations")
    readonly property var batchDestinations: [{key:0,label:qsTr("New playlist"),icon:"list-music"}].concat(win.destinations.slice(1))
    readonly property string planKey: JSON.stringify([batchMode,count,title,prompt,genre,seconds,modelId,bpm,keyName,instrumental,language,seed])
    readonly property bool resumable: planned&&batchPlan?.key===planKey&&batchPlan?.plan?.tracks?.length===count
    function chooseBatch(anchor) {
        countEditor.commit()
        const choices=[
            {key:"variations",label:qsTr("Variations"),icon:"layers",sub:qsTr("One prompt, different takes")},
            {key:"collection",label:qsTr("Collection"),icon:"list-music",sub:qsTr("Distinct songs in one genre")},
            {key:"album",label:qsTr("Album"),icon:"disc-3",sub:qsTr("A shared sound from opener to finale")}
        ]
        options.show(anchor,choices.map(c=>Object.assign(c,{selected:c.key===batchMode})),key=>{
            if(key===batchMode)return
            batchMode=key
            if(planned){
                if(count===1)count=5
                diversity=key==="album"?45:75
            }
        },ui.px(332),true)
    }
    property int bpm: 0
    property string keyName: ""
    property string seed: ""
    property bool sameSeed:false
    property string lyrics: ""
    property bool instrumental: true
    property string language: "en"
    property int destination: 0
    property int sourceId:0
    readonly property var sourceTrack:win.findTrack(sourceId)
    property var reference: null
    property var overrideOptions: null
    property alias title: titleInput.text
    property var batchTitles:[]
    onCountChanged:if(batchTitles.length&&batchTitles.length!==count)batchTitles=[]
    property alias prompt: promptBox.text
    property bool submitting: false
    property int suggestion: 0
    readonly property bool compact: win.compactLayout||win.narrowWindow||width<ui.px(815)
    readonly property bool mini: width<ui.px(700)
    readonly property bool tight: width<ui.px(550)
    readonly property int inset: ui.px(mini?12:compact?15:21)
    readonly property int toolsHeight: ui.barHeight(win.compactHeight?50:win.shortWindow?62:72)
    readonly property int toolSize: Math.min(toolsHeight-10,ui.px(win.compactHeight||mini?34:39))
    readonly property int actionSize: ui.barHeight(win.compactHeight?28:32)
    readonly property var modelInfo: win.allModels.find(m=>m.id===creator.modelId)
    readonly property bool cloud: !!modelInfo?.provider
    readonly property bool usable: cloud || ui.usableLocal(modelInfo)
    readonly property bool miniMax: ui.miniMax(modelId)
    readonly property bool stableAudio: ui.stableAudio(modelId)
    readonly property int minimum: modelInfo?.min||10
    readonly property int maximum: modelInfo?.max||600
    function bounded(n){return Math.max(minimum,Math.min(maximum,n))}
    readonly property var modelSettings: cloud?null:overrideOptions || (backend.status.options ? backend.status.options.tuning[modelId] : null)
    readonly property var recipe: ({model:modelId, title:title, prompt:prompt,genre:genre,seconds:seconds, key:keyName, bpm:bpm,
        parent:sourceId||null, reference:reference, instrumental:instrumental, lyrics:lyrics, language:language, seed:cloud||seed==="" ? null : Number(seed), same_seed:!cloud&&seed!==""&&sameSeed, settings:modelSettings})
    readonly property var draft: ({recipe:recipe, count:count, batchTitles:batchTitles, batchMode:batchMode,diversity:diversity,batchPlan:batchPlan, destination:destination, overridden:!!overrideOptions})
    readonly property bool changed: planned || !!sourceId || !!reference || !!title || !!prompt || !!lyrics || !!genre || bpm!==0 || !!keyName || !!seed
    readonly property bool activeDetails: !!keyName || !!seed || !!bpm
    signal edited()
    onDraftChanged: edited()
    implicitHeight: toolsHeight + (win.compactHeight?2*actionSize+20+ui.px(36):ui.px(win.shortWindow?134:win.tallWindow?198:164))
    radius: ui.panel
    color: ui.light ? "#ffffff" : ui.mix(ui.raised,ui.accent,0.035)
    border.color: titleInput.activeFocus || promptBox.editor.activeFocus ? ui.alpha(ui.active,0.76) : ui.alpha(ui.active,ui.light?0.41:0.29)
    border.width: 1

    function restore(r) {
        if (!r) return
        batchTitles=[]
        batchMode="variations"
        batchPlan=null
        sourceId=r.parent||0
        reference=r.reference||null
        title=r.title||""
        prompt=r.prompt||""
        modelId=r.model||"flash"
        genre=r.genre||""
        seconds=bounded(r.seconds||120)
        instrumental=r.instrumental!==false
        lyrics=r.lyrics||""
        language=r.language||"en"
        bpm=r.bpm||0
        keyName=r.key||""
        seed=r.seed===null||r.seed===undefined ? "" : String(r.seed)
        sameSeed=!!r.same_seed&&seed!==""
        overrideOptions=cloud?null:r.settings || null
        if(cloud)seed=""
    }
    function loadDraft(data) {
        if (data && data.recipe) {
            restore(data.recipe)
            count=data.count || 1
            if(count>=2&&["album","collection"].includes(data.batchMode))batchMode=data.batchMode
            diversity=Number.isInteger(data.diversity)?Math.min(100,Math.max(0,data.diversity)):75
            batchPlan=data.batchPlan||null
            if(count>1&&data.batchTitles?.length===count)batchTitles=data.batchTitles.slice()
            destination=win.manualPlaylists.some(p=>p.id===data.destination) ? data.destination : 0
            if(!data.overridden) overrideOptions=null
        } else if (!usable) {
            let first=win.models.find(m=>m.ready)
            if(first) modelId=first.id
        }
    }
    function reset() {
        const oldModel=modelId
        restore({model:oldModel})
        count=1
        focusPrompt()
    }
    function focusPrompt() { promptBox.editor.forceActiveFocus() }
    property string lastIdea: ""
    function inspire() {
        if(prompt.trim() && prompt!==lastIdea) {
            win.ask(qsTr("Replace your prompt?"),qsTr("This will replace the prompt with a new idea. Your other settings stay the same."),qsTr("Replace"),()=>applyIdea(),false)
        } else applyIdea()
    }
    function applyIdea(focus=true) {
        const ideas=[
            [qsTr("Luminous analog synths, a rolling bassline and soft gated drums. Start intimate, then open into a soaring nighttime chorus."),"Synthwave"],
            [qsTr("An upright piano beside an open window, brushed snare, warm double bass and a mellow horn trading short phrases."),"Jazz"],
            [qsTr("Fingerpicked acoustic guitar with a gentle pulse, bowed cello and a bright mandolin refrain."),"Acoustic Folk"],
            [qsTr("Dusty electric piano, vinyl texture and a loose kick drum, with a quiet rain shower in the background."),"Lo-Fi"],
            [qsTr("Muted strings give way to sweeping brass and spacious percussion. Build slowly to a triumphant ending."),"Cinematic"],
            [qsTr("Tight four-on-the-floor drums, a pulsing synth sequence and crisp claps. Bring the groove back after a weightless breakdown."),"House"]]
        const idea=ideas[suggestion%ideas.length]
        suggestion++
        const cycling=prompt===lastIdea
        prompt=idea[0]
        lastIdea=idea[0]
        if(!genre || (cycling && ideas.some(i=>i[1]===genre))) genre=idea[1]
        if(focus)focusPrompt()
        promptBox.editor.cursorPosition=prompt.length
    }
    function selectModel(id) {
        if (id!==modelId){
            overrideOptions=null
            modelId=id
            seconds=bounded(seconds)
            if(cloud){seed="";accounts.check(modelInfo.provider)}
        }
    }
    function requireModel() {
        if(usable)return true
        if(modelInfo?.deviceError)settingsDialog.showDevice(modelId)
        else settingsDialog.show(1)
        return false
    }
    function generate(compare=false) {
        if(submitting)return
        countEditor.commit()
        // Planning needs a writer. Only rendering needs the music model.
        if((!planned||compare)&&!requireModel())return
        if(planned&&!compare&&!prompt.trim()&&genre.trim())prompt=genre
        if(!prompt.trim()) { focusPrompt(); win.notice(qsTr("Describe your music to start.")); return }
        if(compare&&cloud){win.notice(qsTr("Select a local model to compare matched takes."));return}
        if(!instrumental&&stableAudio){lyricsDialog.show();return}
        if(!instrumental&&!lyrics.trim()){lyricsDialog.show();return}
        genreReview.check(prompt,genre,choice=>{
            genre=choice
            if(compare)modelBatchDialog.show()
            else if(planned)batchPlanner.show()
            else submit(count,[])
        })
    }
    function submit(takes,additional) {
        if(submitting)return
        const action={op:"generate",recipe:ui.clone(recipe),count:takes,compare:additional,playlist:destination||null}
        if(batchTitles.length===takes)action.titles=batchTitles.slice()
        const dispatch=titles=>{
            if(submitting)return
            if(titles.length===takes)action.titles=titles
            submitting=true
            backend.request(action)
        }
        const send=()=>{
            if(submitting)return
            if(action.recipe.title.trim()||action.titles)dispatch([])
            else trackTitles.prepare(trackTitles.draftRows(action.recipe,takes),dispatch)
        }
        if(cloud) {
            cloudConfirm.show(action.recipe,takes,false,()=>{
                action.allow_cloud=true
                action.allow_reference_upload=!!action.recipe.reference
                send()
            })
        } else win.checkDevices([modelId,...additional],send)
    }
    function showGenre(anchor) {
        let rows=[{key:"",label:qsTr("Any genre"),selected:!genre},{key:"custom",label:qsTr("Custom genre"),icon:"plus"},{line:true}]
        for (let name of win.genreChoices) rows.push({key:name,label:name,selected:name===genre})
        options.show(anchor,rows,k=>{if(k==="custom") nameDialog.genre(); else genre=k},ui.px(216))
    }
    function showDuration(anchor) {
        if(minimum===maximum){detailsDialog.show();return}
        let times=[15,30,60,90,120,180,210,240,300,360,600]
        if(cloud||miniMax||stableAudio)times=[...new Set([minimum,...times,maximum])].filter(n=>n>=minimum&&n<=maximum)
        let rows=times.map(n=>({key:n,label:ui.time(n),selected:n===seconds}))
        rows.unshift({key:-1,label:qsTr("Custom time"),icon:"timer"})
        options.show(anchor,rows,k=>{if(k===-1) detailsDialog.show(); else seconds=k},ui.px(186))
    }
    function showModel(anchor) {
        const rows=win.models.map(m=>({key:m.id,label:m.name,icon:ui.modelIcon(m.id),color:ui.modelColor(m.id),selected:m.id===modelId,
                                      summary:m.deviceError?undefined:m.device?.backend||"",
                                      disabled:!!reference&&!ui.supportsReference(m)||!instrumental&&ui.stableAudio(m.id),
                                      sub:reference&&!ui.supportsReference(m)?qsTr("Remove the reference to use this model"):
                                          !instrumental&&ui.stableAudio(m.id)?qsTr("Switch to Instrumental to use this model"):ui.modelDescription(m)}))
        if(win.cloudModels.length) {
            const choices=[]
            for(const m of win.cloudModels) {
                if(m.id==="lyria-4"||m.id==="elevenlabs")choices.push({line:true})
                choices.push({key:m.id,label:m.id==="ace-hermes"?"ACE · Agent DJ (Hermes)":m.name,
                    icon:accounts.service(m.provider).symbol,color:ui.modelColor(m.id),selected:m.id===modelId,
                    disabled:!!reference&&!m.reference})
            }
            choices.push({line:true},{key:"keys",label:qsTr("Cloud API keys"),icon:"key-round"})
            if(rows.length)rows.push({line:true})
            rows.push({key:"cloud",label:qsTr("Cloud models"),icon:"cloud",color:ui.blue,items:choices,summary:"",
                selected:cloud,sub:reference?qsTr("Lyria 4 · Instrumental clips"):"ACE Cloud · Google Lyria · ElevenLabs"})
        }
        if(rows.length)rows.push({line:true})
        rows.push({key:"manage",label:qsTr("Local models"),icon:"layers",summary:"",sub:qsTr("Download, enable or turn off")})
        if(usable)rows.push({key:"settings",label:qsTr("Model settings"),icon:"sliders-horizontal"})
        if(usable)rows.push(cloud?{key:"usage",label:qsTr("API usage"),icon:"chart-column"}:{key:"compare",label:qsTr("Compare models"),icon:"columns-2"})
        options.show(anchor,rows,k=>{
            if(k==="manage"){
                if(reference)settingsDialog.showAce()
                else settingsDialog.show(1)
            }
            else if(k==="settings")tuningDialog.show()
            else if(k==="compare")generate(true)
            else if(k==="keys")settingsDialog.show(3)
            else if(k==="usage")usageDialog.show()
            else selectModel(k)
        },ui.px(366))
    }

    Item {
        id: composeTop
        anchors { left:parent.left; right:parent.right; top:parent.top; margins:1 }
        height: parent.height-creator.toolsHeight-1
        clip: true
        Item {
            id: ribbon
            transform:Scale {origin.x:ribbon.width/2; xScale:win.rtl?-1:1}
            anchors.right: parent.right
            anchors.top: parent.top
            readonly property bool crowded: promptBox.editor.lineCount>1 || (creator.prompt.length>0 && promptBox.editor.contentWidth>composeTop.width*0.72)
            readonly property real freeSpace: composeTop.width-promptBox.editor.contentWidth
            width: Math.min(composeTop.width*0.62, ui.px(880), creator.prompt && !crowded && !promptBox.editor.activeFocus ? freeSpace+22 : composeTop.width)
            height: parent.height
            opacity: promptBox.editor.activeFocus || crowded ? 0.14 : creator.compact ? 0.64 : 1
            Behavior on opacity { NumberAnimation {duration:ui.ms(220)} }
            Ribbon {}
        }
        ColumnLayout {
            anchors.fill:parent
            anchors.leftMargin: creator.inset
            anchors.rightMargin: creator.inset
            anchors.topMargin: win.compactHeight ? 7 : win.shortWindow ? 10 : ui.px(16)
            anchors.bottomMargin: win.compactHeight ? 4 : win.shortWindow ? 7 : ui.px(12)
            spacing: win.shortWindow ? 4 : 7
            RowLayout {
                Layout.fillWidth:true; spacing: 6
                Field {
                    id: titleInput
                    objectName: "titleInput"
                    visible:creator.planned||!creator.batchTitles.length
                    placeholderText: creator.planned?(creator.batchMode==="album"?qsTr("Album title"):qsTr("Collection name")):creator.prompt.trim()?qsTr("Auto title"):qsTr("Untitled track")
                    maximumLength: 160
                    font.pixelSize: ui.px(win.compactHeight?18:21)
                    font.weight: Font.DemiBold
                    font.letterSpacing: -0.36
                    leftPadding:0
                    rightPadding:0
                    implicitHeight: creator.actionSize
                    Layout.maximumWidth: composeTop.width*0.75
                    Layout.fillWidth: true
                    onAccepted: creator.focusPrompt()
                    background: Item {
                        visible: !titleInput.text && !titleInput.preeditText
                        Row {
                            spacing: 9
                            width:Math.min(titleInput.width,implicitWidth)
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            Txt { text: titleInput.placeholderText; font: titleInput.font; color: ui.ink
                                width:Math.max(0,Math.min(implicitWidth,titleInput.width-ui.px(25))) }
                            Glyph { name: "pencil"; edge: ui.px(14); tint: ui.faint; anchors.verticalCenter: parent.verticalCenter }
                        }
                    }
                }
                Btn {
                    objectName:"studioTitles"
                    visible:!creator.planned&&(!!creator.prompt.trim()||!!creator.batchTitles.length)
                    implicitHeight:creator.actionSize
                    symbol:creator.batchTitles.length?"list-music":"wand-sparkles"
                    text:creator.batchTitles.length?qsTr("Titles")+"  ·  "+creator.batchTitles.length:creator.mini?"":qsTr("Suggest titles")
                    textSize:ui.px(13)
                    ink:ui.active
                    hint:qsTr("Suggest titles")
                    enabled:!creator.submitting
                    onClicked:{countEditor.commit();trackTitles.studio()}
                }
                Item { Layout.fillWidth:true }
                Pick {
                    objectName:"trackDestination"
                    value:creator.destination
                    items:creator.planned?creator.batchDestinations:win.destinations.concat([{line:true},{key:"new",label:qsTr("New playlist"),icon:"plus"}])
                    hint:qsTr("Add finished tracks to")+"  ·  "+text
                    implicitHeight:creator.actionSize;textSize:ui.px(13);pad:ui.px(10)
                    menuWidth:ui.px(286)
                    Layout.maximumWidth:Math.min(ui.px(264),creator.width*(creator.sourceId?0.26:0.39))
                    active:!!creator.destination
                    iconColor:active?ui.active:ui.soft
                    fill:active?ui.selected:ui.raised
                    onSelected:key=>{
                        if(key==="new")nameDialog.playlist(null,null,id=>win.chooseDestination(id))
                        else win.chooseDestination(key)
                    }
                }
                Btn {
                    visible:!!creator.sourceId
                    objectName:"unlinkSource"
                    symbol:"git-branch";active:true
                    implicitHeight:creator.actionSize
                    text:creator.mini?qsTr("Variation"):creator.sourceTrack?qsTr("From %1").arg(creator.sourceTrack.meta.title):qsTr("Source removed")
                    textSize:ui.sm
                    Layout.maximumWidth:creator.mini?ui.px(121):Math.min(ui.px(250),creator.width*0.32)
                    hint:qsTr("Unlink source")
                    onClicked:creator.sourceId=0
                }
                Btn {
                    visible: creator.changed
                    objectName:"resetDraft"
                    hint: qsTr("Clear draft"); symbol:"rotate-ccw"
                    implicitHeight:creator.actionSize
                    onClicked: win.ask(qsTr("Clear this draft?"),qsTr("This clears the prompt, lyrics and track details."),qsTr("Clear draft"),()=>creator.reset())
                }
            }
            Memo {
                id: promptBox
                objectName: "prompt"
                Layout.fillWidth:true; Layout.fillHeight:true
                Layout.preferredHeight: 40
                textSize: ui.px(win.compactHeight?14:16)
                emptyColor: ui.muted
                framed: false
                placeholder: qsTr("Describe the sound, mood, and instruments…")
            }
            RowLayout {
                Layout.fillWidth:true
                spacing: creator.mini ? 3 : 8
                Btn {
                    objectName: "inspire"
                    symbol: "dices"; text: creator.mini?"":qsTr("Inspire me");hint:qsTr("Inspire me")
                    implicitHeight: creator.actionSize;textSize:ui.px(13)
                    iconColor: ui.active
                    pad:9;Layout.leftMargin: -9
                    onClicked:creator.inspire()
                }
                RowLayout {
                    spacing:0
                    Btn {
                        objectName:"enhance"
                        symbol:"wand-sparkles";text:creator.compact?"":qsTr("Enhance")
                        hint:qsTr("Enhance prompt")+" · "+promptWriter.label+"  (Ctrl+J)"
                        iconColor:ui.active
                        implicitHeight:creator.actionSize;textSize:ui.px(13);pad:creator.compact?0:7
                        onClicked:assistDialog.show("prompt")
                    }
                    Btn {
                        objectName:"enhanceOptions"
                        symbol:"chevron-down";iconSize:ui.px(14)
                        hint:qsTr("Prompt writer")+" · "+promptWriter.settingsLabel
                        iconColor:ui.active
                        implicitHeight:creator.actionSize;implicitWidth:ui.px(23)
                        onClicked:assistDialog.show("settings")
                    }
                }
                Divider { implicitHeight: 15; color: ui.border }
                Btn {
                    objectName:"lyrics"
                    symbol:creator.instrumental?"music-2":"mic-2"; text:creator.instrumental?qsTr("Instrumental"):qsTr("Lyrics")
                    implicitHeight:creator.actionSize;textSize:ui.px(13);pad:9
                    active: !creator.instrumental
                    hint: qsTr("Instrumental or vocals")
                    onClicked: lyricsDialog.show()
                }
                Btn {
                    objectName: "details"
                    symbol:"settings-2";text:creator.compact ? qsTr("Details") : qsTr("Track details")
                    implicitHeight:creator.actionSize;textSize:ui.px(13);pad:9
                    hint:qsTr("Duration, tempo, key, seed and playlist")
                    active:creator.activeDetails
                    onClicked:detailsDialog.show()
                }
                Btn {
                    objectName:"reference"
                    symbol:"audio-waveform";text:creator.width<ui.px(475)?"":creator.reference?creator.reference.title:qsTr("Reference")
                    Layout.maximumWidth:Math.min(ui.px(185),creator.width*0.25)
                    implicitHeight:creator.actionSize;textSize:ui.px(13);pad:9
                    active:!!creator.reference
                    hint:creator.reference?creator.reference.title:qsTr("Add reference audio")
                    onClicked:referenceDialog.show(null)
                }
                Item {Layout.fillWidth:true}
                Btn {
                    symbol: "bookmark"; hint:qsTr("Save prompt")
                    objectName:"savePrompt"
                    implicitHeight:creator.actionSize;pad:9
                    fill: creator.prompt ? ui.hover : "transparent"
                    onClicked: {if(creator.prompt.trim())nameDialog.preset();else {creator.focusPrompt();win.notice(qsTr("Enter a prompt to save it."))}}
                }
            }
        }
    }
    Divider {
        anchors.left:parent.left;anchors.right:parent.right;anchors.top:composeTop.bottom
        anchors.leftMargin: 1; anchors.rightMargin: 1
        color: ui.alpha(ui.active,0.16)
    }
    RowLayout {
        id: tools
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.leftMargin:creator.inset;anchors.rightMargin:creator.inset
        height: creator.toolsHeight
        spacing: ui.px(creator.mini?5:creator.compact?6:10)
        Btn {
            id:modelButton
            objectName: "model"
            text: creator.usable?ui.model(creator.modelId):qsTr("Models")
            symbol: creator.tight?"":creator.usable?ui.modelIcon(creator.modelId):"layers"
            iconColor: creator.usable?ui.modelColor(creator.modelId):ui.active
            arrow:creator.width>=ui.px(475);kind:"outline"; pad:creator.mini?8:12
            hint: creator.usable ? creator.modelInfo.name : qsTr("Select model")
            implicitHeight: creator.toolSize
            textSize:creator.mini?ui.px(13):ui.body
            Layout.fillWidth:true
            Layout.minimumWidth:Math.min(implicitWidth,ui.px(creator.tight?120:144))
            Layout.maximumWidth:Math.min(implicitWidth,ui.px(creator.tight?122:creator.mini?154:194))
            onClicked: creator.showModel(modelButton)
        }
        Btn {
            id:genreButton
            objectName: "genre"
            readonly property bool iconOnly:creator.width<ui.px(500)
            text:iconOnly?"":creator.genre||qsTr("Genre");symbol:creator.compact&&!iconOnly?"":"guitar"
            hint:creator.genre?creator.genre+" · "+qsTr("This genre is included in the music prompt."):qsTr("Use the style in your prompt")
            active:iconOnly&&!!creator.genre
            Layout.fillWidth:true
            Layout.minimumWidth:implicitHeight
            Layout.maximumWidth:Math.min(implicitWidth,ui.px(creator.mini?156:creator.compact?204:235))
            implicitHeight:creator.toolSize
            textSize:creator.mini?ui.px(13):ui.body
            kind:"outline";arrow:!creator.tight;pad:iconOnly?0:creator.mini?7:12
            onClicked: creator.showGenre(genreButton)
        }
        Btn {
            id:timeButton
            objectName: "duration"
            symbol: creator.compact?"":"clock-3"
            text:ui.time(creator.seconds);kind:"outline";arrow:!creator.compact
            hint:qsTr("Duration")
            implicitHeight:creator.toolSize;pad:creator.tight?5:creator.compact?8:12
            onClicked:creator.showDuration(timeButton)
        }
        Btn {
            objectName:"modelSettings"
            enabled:creator.usable
            symbol:"sliders-horizontal"
            hint:qsTr("Model settings")
            kind:"outline";active:!!creator.overrideOptions
            implicitHeight:creator.toolSize
            onClicked:tuningDialog.show()
        }
        Item {Layout.fillWidth:true}
        Btn {
            id:modeButton
            objectName:"batchMode"
            readonly property bool tiny:creator.width<ui.px(610)||
                (creator.compact&&tools.width-modelButton.implicitWidth-genreButton.implicitWidth<ui.px(479))
            text:tiny?"":creator.planned||creator.count>1?creator.modeName:qsTr("Batch")
            symbol:!tiny&&creator.mini?"":creator.planned?(creator.batchMode==="album"?"disc-3":"list-music"):"layers"
            hint:qsTr("Batch mode")+"  ·  "+creator.modeName
            kind:"outline";active:creator.planned;arrow:!tiny
            implicitHeight:creator.toolSize
            pad:tiny?0:creator.compact?7:10
            textSize:ui.px(13)
            Layout.maximumWidth:ui.px(creator.compact?125:162)
            onClicked:creator.chooseBatch(modeButton)
        }
        Txt {
            visible: creator.width>=ui.px(1010)
            text:qsTr("Tracks"); color:ui.muted; font.pixelSize:ui.px(13);font.weight:Font.Medium
        }
        StepBox {
            id:countEditor
            objectName:"count"
            label: qsTr("Tracks")
            low:creator.planned?2:1
            value:creator.count
            implicitWidth:creator.compact?Math.min(58,ui.px(58))+ui.px(30):ui.px(102)
            implicitHeight:creator.toolSize
            onEdited: n=>creator.count=n
        }
        Btn {
            objectName:"generate"
            text: creator.width<ui.px(525) ? "" : creator.planned?(creator.resumable?qsTr("Review tracks"):qsTr("Plan tracks")):!creator.usable?qsTr("Choose model"):creator.submitting ? qsTr("Queuing…") : qsTr("Generate")
            symbol:modeButton.tiny&&!!text?"":creator.planned?"list-music":!creator.usable?"layers":creator.cloud?"cloud":"sparkles"
            hint:creator.planned?qsTr("Review tracks")+"  ·  Ctrl+Enter":creator.usable?qsTr("Generate %Ln tracks","",creator.count) + "  ·  Ctrl+Enter":qsTr("Local models")
            enabled:!creator.submitting
            kind:"primary"
            implicitHeight:creator.toolSize+ui.px(2)
            textSize:creator.mini?ui.px(13):ui.body
            pad: !text ? 0 : creator.mini?10:creator.compact?12:20
            onClicked:creator.generate()
        }
    }
}
