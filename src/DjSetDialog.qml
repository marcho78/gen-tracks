pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Modal {
    id: dialog
    objectName: "djSetDialog"
    targetWidth: ui.px(744)
    readonly property bool compact:win.height<ui.px(680)
    gap: ui.px(compact?8:12)
    inset: ui.px(compact?18:23)
    heading: review ? qsTr("Review DJ set") : details ? qsTr("Mix settings") : qsTr("Create DJ set")
    property var draft: null
    property var plan: null
    property var tuning: null
    property var ideas: []
    property string modelId: ""
    property int destination: 0
    readonly property var selectedList:win.manualPlaylists.find(p=>p.id===destination)
    property int minutes: 0
    property int cap: 300
    property int fade: 16
    property bool details: false
    property bool review: false
    property bool submitting: false
    property string issue: ""
    property int token: 0
    property bool stale: true
    property bool loading: false
    property bool reviewWhenReady: false
    readonly property bool form: !details && !review
    readonly property var model: win.allModels.find(m=>m.id===modelId)
    readonly property bool cloud: !!model?.provider
    readonly property bool usable: cloud || ui.usableLocal(model)
    readonly property bool described: [idea.text,opening.text,bodyNote.text,finish.text,style.text].some(s=>!!s.trim())
    readonly property var brief: ({
        title:nameField.text, prompt:idea.text, intro:opening.text, middle:bodyNote.text, ending:finish.text,
        genre:style.text, key:keyName.text, bpm:Number(tempo.text)||0, model:modelId,
        minutes:minutes||null, track_seconds:cap,crossfade:fade,
        seed:cloud||!seed.text?null:Number(seed.text), same_seed:!cloud&&seed.fixed, settings:cloud?null:tuning, ideas:ideas
    })
    readonly property int length: minutes || plan?.brief?.minutes || 60
    readonly property bool duplicate: !destination && !!plan && win.playlists.some(p=>p.name.toLowerCase()===plan.brief.title.toLowerCase())
    readonly property string problem: !usable ? qsTr("Choose an available model or set one up in Local models.") :
        issue || (!stale && duplicate ? qsTr("That playlist already exists. Give this set another name.") : "")
    // Automatic names never replace hand-edited arrangements. Keep them
    // through Back / Review and ignore them if the musical brief changes.
    property var written:[]
    property string writtenFor:""
    readonly property string titleKey:JSON.stringify([brief.prompt,brief.intro,brief.middle,brief.ending,brief.genre,
        brief.minutes,brief.track_seconds,brief.crossfade,brief.model,trackTitles.preference,trackTitles.defaultRemote])
    readonly property bool named:written.length>0&&writtenFor===titleKey&&written.length===plan?.parts?.length
    readonly property var parts:!named?plan?.parts||[]:plan.parts.map((p,i)=>ideas[i]?p:
        Object.assign({},p,{recipe:Object.assign({},p.recipe,{title:written[i]})}))
    function reviewNames(){
        if(named){review=true;return}
        const key=titleKey
        trackTitles.prepare(trackTitles.setRows(),titles=>{
            if(!visible||key!==titleKey)return
            written=titles
            writtenFor=key
            remember()
            review=true
        })
    }
    function remember(){
        draft=Object.assign(ui.clone(brief),{written:written,writtenFor:writtenFor})
        draftTimer.restart()
    }
    readonly property string plannedDuration: {
        if(!parts.length)return ""
        const times=parts.map(part=>part.recipe.seconds)
        const shortest=Math.min(...times),longest=Math.max(...times)
        return shortest===longest?ui.time(shortest):ui.time(shortest)+"–"+ui.time(longest)
    }
    readonly property string modelName: model?.name||""
    readonly property var choices: win.models.concat(win.cloudModels.filter(m=>m.max>=60)).map(m=>({
        key:m.id,label:m.name,icon:ui.modelIcon(m.id),color:ui.modelColor(m.id),
        sub:m.provider?accounts.service(m.provider).name:qsTr("Local")
    })).concat([{line:true},{key:"local",icon:"layers",label:qsTr("Local models")}])

    function load(b) {
        loading=true
        review=false
        details=false
        submitting=false
        plan=null
        nameField.text=(b.title||"").slice(0,90)
        idea.text=b.prompt||""
        opening.text=b.intro||""
        bodyNote.text=b.middle||""
        finish.text=b.ending||""
        style.text=b.genre||""
        keyName.text=b.key||""
        tempo.text=b.bpm?String(b.bpm):""
        seed.reset(b.seed,b.same_seed)
        modelId=b.model&&choices.some(m=>m.key===b.model)?b.model:win.models[0]?.id||""
        tuning=modelId===b.model?b.settings||null:null
        ideas=b.ideas||[]
        written=b.written||[]
        writtenFor=b.writtenFor||""
        minutes=b.minutes||0
        cap=b.track_seconds||300
        fade=b.crossfade||16
        loading=false
    }
    function show(saved=null,listId=compose.destination) {
        destination=listId
        load(saved||draft||Object.assign({},compose.recipe,{settings:compose.overrideOptions}))
        open()
        schedule()
    }
    function chooseModel(id) {
        if(id!==modelId){modelId=id;tuning=null}
        const next=win.allModels.find(m=>m.id===id)
        if(next?.min&&cap<next.min)cap=next.min
    }
    function example() {
        nameField.text=qsTr("After the tide")
        idea.text=qsTr("Deep house at 120 BPM, warm bass, hand drums and glassy electric piano.")
        opening.text=qsTr("Distant waves and a quiet pulse")
        bodyNote.text=qsTr("Build to a bright, percussion-heavy peak")
        finish.text=qsTr("Let a solo piano close the set")
        tempo.text=""
        style.text="Deep House"
        keyName.text=""
    }
    function schedule() {
        if(!visible||loading||submitting)return
        reviewWhenReady=false
        token++
        stale=true
        issue=""
        refresh.stop()
        if(!described||!modelId){plan=null;return}
        refresh.restart()
    }
    function receive(e) {
        if(!visible||token!==e.token)return
        issue=e.error||""
        if(e.plan)plan=e.plan
        else if(!review)plan=null
        stale=false
        if(reviewWhenReady&&canAccept&&!review&&!details)reviewNames()
        reviewWhenReady=false
    }
    function advance() {
        if(details){trackCap.commit();fadeBox.commit();details=false;return}
        if(!review){
            runtime.commit()
            cues.expandedRow=-1
        }
        if(!review){
            genreReview.check(idea.text,style.text,choice=>{
                style.text=choice
                if(stale)reviewWhenReady=true
                else if(canAccept)reviewNames()
            })
            return
        }
        if(!canAccept)return
        const data=Object.assign({},brief,{seed:plan.brief.seed,settings:plan.brief.settings})
        if(named)data.ideas=parts.map((part,i)=>ideas[i]||{title:part.recipe.title,arrangement:part.arrangement})
        const count=parts.length
        const submit=()=>{
            if(submitting)return
            submitting=true
            backend.request({op:"generateSet",brief:data,playlist:destination||null,expected:count,allow_cloud:!!accounts.lookup(data.model)})
        }
        if(cloud)cloudConfirm.show(parts[0].recipe,count,false,submit,false,plan.source_seconds)
        else win.checkDevices([data.model],submit)
    }
    function queued() {
        draft=null
        close()
        win.saveDraft()
    }
    onBriefChanged: if(visible&&!loading&&!submitting){
        remember()
        schedule()
    }
    onOpened: if(!described)idea.editor.forceActiveFocus()
    onClosed:{ refresh.stop(); token++; submitting=false }
    Timer { id:refresh; interval:145;onTriggered:backend.request({op:"planSet",brief:dialog.brief,token:dialog.token}) }
    protect: submitting
    confirmText: details?qsTr("Done"):review?(submitting?qsTr("Queueing…"):qsTr("Create set")):qsTr("Review set")
    confirmIcon: details?"check":review?"disc-3":win.rtl?"arrow-left":"arrow-right"
    extraText: details?"":review?qsTr("Back"):qsTr("Mix settings")
    extraIcon: details||review?(win.rtl?"arrow-right":"arrow-left"):"sliders-horizontal"
    canAccept: !submitting&&(cloud||seed.valid)&&(details||(!problem&&!stale&&!!plan&&described&&(!destination||!!selectedList)))
    onAccepted: advance()
    onExtra: {
        if(submitting)return
        if(details||review){review=false;details=false}
        else details=true
    }

    GridLayout {
        id:setup
        readonly property bool stacked:dialog.width<ui.px(650)
        visible:dialog.form
        Layout.fillWidth:true
        columns:stacked?3:4
        columnSpacing:ui.px(8);rowSpacing:ui.px(6)
        Field {
            id:nameField
            objectName:"setName"
            Layout.fillWidth:true
            Layout.columnSpan:setup.stacked?3:1
            symbol:"list-music"
            maximumLength:90
            placeholderText:dialog.plan?.brief?.title||qsTr("Set name · optional")
        }
        Pick {
            objectName:"setDestination"
            Layout.fillWidth:setup.stacked
            Layout.preferredWidth:ui.px(174)
            implicitHeight:ui.px(42);menuWidth:ui.px(264)
            placeholder:qsTr("Choose playlist")
            items:[{key:0,label:qsTr("New playlist"),icon:"list-plus"}].concat(win.destinations.slice(1))
            value:dialog.destination
            onSelected:key=>dialog.destination=key
        }
        Pick {
            objectName:"setModel"
            Layout.fillWidth:setup.stacked
            Layout.preferredWidth:ui.px(218)
            text:(setup.stacked||dialog.compact)&&dialog.model?ui.model(dialog.modelId):chosen?.label||placeholder
            hint:chosen?.label||placeholder
            implicitHeight:ui.px(42); menuWidth:ui.px(300)
            placeholder:qsTr("Choose model")
            items:dialog.choices;value:dialog.modelId
            onSelected:key=>{
                if(key==="local"){settingsDialog.show(1);return}
                dialog.chooseModel(key)
            }
        }
        Btn {
            visible:!dialog.cloud
            objectName:"setTuning";symbol:"settings-2";kind:"outline"
            implicitHeight:ui.px(42);hint:qsTr("Model settings")
            onClicked:if(dialog.usable)tuningDialog.forSet(dialog.modelId,dialog.tuning);else settingsDialog.show(1)
        }
    }
    Txt {
        visible:!dialog.details&&!!dialog.selectedList
        Layout.fillWidth:true;wrapMode:Text.Wrap;color:ui.muted;font.pixelSize:ui.sm
        text:qsTr("New tracks go to %1. This mix includes only the new tracks.").arg(dialog.selectedList?.name||"")
    }
    ColumnLayout {
        Layout.fillWidth:true;visible:dialog.form;spacing:ui.px(6)
        RowLayout {
            Layout.fillWidth:true
            Tagline {Layout.fillWidth:true;text:qsTr("Musical direction")}
            Btn {
                visible:!dialog.described
                objectName:"setExample";symbol:"sparkles";text:qsTr("Try an example")
                textSize:ui.sm;ink:ui.active;implicitHeight:ui.px(25)
                onClicked:dialog.example()
            }
            Btn {
                visible:dialog.described
                objectName:"resetSet";text:qsTr("Clear");textSize:ui.sm;implicitHeight:ui.px(25)
                onClicked:{
                    dialog.load({model:dialog.modelId})
                    dialog.draft=null
                    dialog.schedule()
                    win.saveDraft()
                    idea.editor.forceActiveFocus()
                }
            }
        }
        Memo {
            id:idea;objectName:"setIdea"
            Layout.fillWidth:true;Layout.preferredHeight:dialog.compact?ui.px(36)+2*inset:ui.px(72)
            placeholder:qsTr("Describe the sound and mood. Try “90 minutes of warm, rolling house at sunset.”")
        }
    }
    RowLayout {
        visible:dialog.form;Layout.fillWidth:true;spacing:ui.px(6)
        Tagline {text:qsTr("Length");Layout.fillWidth:true}
        Repeater {
            model:dialog.width<ui.px(630)?[60,90]:[30,60,90,120]
            delegate:Btn {
                required property int modelData
                objectName:"setLength"+modelData
                text:qsTr("%1 min").arg(modelData)
                active:dialog.length===modelData;kind:active?"plain":"outline"
                pad:ui.px(12);onClicked:dialog.minutes=modelData
            }
        }
        StepBox {
            id:runtime;objectName:"setMinutes";low:1;high:240
            label:qsTr("Minutes");value:dialog.length
            onEdited:n=>dialog.minutes=n
        }
        Txt {text:qsTr("min");color:ui.muted}
        Btn {
            objectName:"setAutoLength";visible:dialog.minutes!==0;symbol:"rotate-ccw"
            hint:qsTr("Use length from prompt");onClicked:dialog.minutes=0
        }
    }
    ColumnLayout {
        Layout.fillWidth:true;visible:dialog.form;spacing:ui.px(dialog.compact?5:7)
        component Note: RowLayout {
            id:note
            required property string label
            required property color tone
            required property string hint
            property alias text:input.text
            Layout.fillWidth:true;spacing:ui.px(10)
            Rectangle{color:note.tone;implicitWidth:ui.px(4);implicitHeight:ui.px(25);radius:2}
            Txt {text:note.label;Layout.preferredWidth:ui.px(76);font.weight:Font.Medium}
            Field {
                id:input;objectName:note.objectName+"Input"
                Layout.fillWidth:true;implicitHeight:ui.px(dialog.compact?34:38)
                placeholderText:note.hint;Accessible.name:note.label
            }
        }
        Note{id:opening;objectName:"setIntro";label:qsTr("Intro");tone:ui.blue;hint:qsTr("Start spacious and introduce the pulse")}
        Note{id:bodyNote;objectName:"setMiddle";label:qsTr("Middle");tone:ui.active;hint:qsTr("Develop the groove and reach a peak")}
        Note{id:finish;objectName:"setEnding";label:qsTr("Ending");tone:ui.orange;hint:qsTr("Ease out and resolve the theme")}
    }

    ColumnLayout {
        Layout.fillWidth:true;visible:dialog.details;spacing:ui.px(14)
        RowLayout {
            Layout.fillWidth:true
            Txt {Layout.fillWidth:true;text:qsTr("Genre")}
            Field {id:style;objectName:"setGenre";placeholderText:qsTr("Optional");maximumLength:80}
        }
        RowLayout {
            Layout.fillWidth:true
            Txt {Layout.fillWidth:true;text:qsTr("Tempo")}
            Field {
                id:tempo;objectName:"setBpm";maximumLength:3
                placeholderText:qsTr("From prompt or genre");validator:IntValidator{bottom:30;top:300;locale:"C"}
            }
            Txt {text:"BPM";color:ui.muted}
        }
        RowLayout {
            Layout.fillWidth:true
            Txt {Layout.fillWidth:true;text:qsTr("Musical key")}
            Field {id:keyName;objectName:"setKey";maximumLength:19;placeholderText:qsTr("Related keys")}
        }
        SeedChoice {id:seed;fieldName:"setSeed";Layout.fillWidth:true;visible:!dialog.cloud}
        Divider {Layout.fillWidth:true}
        RowLayout {
            Layout.fillWidth:true
            Txt {Layout.fillWidth:true;text:qsTr("Maximum track length")}
            Txt {text:ui.time(trackCap.value);color:ui.active;font.weight:Font.DemiBold;Layout.rightMargin:8}
            StepBox {
                id:trackCap;objectName:"setCap";label:qsTr("Maximum track length")
                low:Math.max(30,dialog.model?.min||0);high:Math.min(300,dialog.model?.max||300)
                step:30;value:Math.min(high,dialog.cap);onEdited:n=>dialog.cap=n
            }
            Txt{text:qsTr("sec");color:ui.muted}
        }
        RowLayout {
            Layout.fillWidth:true
            Txt {Layout.fillWidth:true;text:qsTr("Crossfade")}
            StepBox {
                id:fadeBox;objectName:"setFade";label:qsTr("Crossfade")
                low:2;high:32;value:dialog.fade;onEdited:n=>dialog.fade=n
            }
            Txt{text:qsTr("sec");color:ui.muted}
        }
        Txt {
            Layout.fillWidth:true;color:ui.muted;wrapMode:Text.Wrap
            text:qsTr("Transitions adapt to the recorded lengths and rhythm. Your original files stay intact.")
        }
    }

    Rectangle {
        id:arc
        visible:!dialog.details
        Layout.fillWidth:true
        radius:ui.radius
        color:ui.mix(ui.input,ui.active,0.055)
        implicitHeight:arcLayout.implicitHeight+ui.px(dialog.compact?16:26)
        ColumnLayout {
            id:arcLayout
            anchors.left:parent.left;anchors.right:parent.right;anchors.verticalCenter:parent.verticalCenter
            anchors.margins:ui.px(15);spacing:ui.px(dialog.compact?6:9)
            RowLayout {
                Layout.fillWidth:true;spacing:ui.px(9)
                Glyph {name:"disc-3";tint:ui.active;edge:ui.px(20)}
                Txt {
                    objectName:"setSummary";Layout.fillWidth:true;font.weight:Font.DemiBold
                    text:dialog.review?dialog.plan?.brief.title||"":dialog.plan?
                        [qsTr("%Ln tracks","",dialog.parts.length),qsTr("%1 each").arg(dialog.plannedDuration),
                         qsTr("1 continuous mix")].join("  ·  "):
                        qsTr("One playlist and a continuous mix")
                }
                Txt {
                    text:ui.time(dialog.length*60);color:ui.active;font.pixelSize:ui.px(18);font.weight:Font.Bold
                }
            }
            RowLayout {
                visible:!!dialog.plan;Layout.fillWidth:true;Layout.preferredHeight:ui.px(dialog.compact?20:38)
                spacing:dialog.parts.length>45?1:ui.px(4)
                Repeater {
                    model:dialog.parts
                    delegate:Rectangle {
                        id:bar
                        required property var modelData
                        required property int index
                        Layout.fillWidth:true;Layout.fillHeight:true
                        radius:Math.min(width/3,ui.px(4))
                        readonly property color tone:dialog.tint(modelData.section)
                        color:ui.alpha(tone,0.10)
                        Rectangle {
                            width:parent.width;anchors.bottom:parent.bottom
                            height:parent.height*bar.modelData.energy/100;radius:parent.radius
                            color:ui.alpha(bar.tone,hover.hovered?1:0.77)
                        }
                        HoverHandler{id:hover}
                        ToolTip.visible:hover.hovered
                        ToolTip.text:ui.time(modelData.start)+"   "+modelData.recipe.title
                    }
                }
            }
            RowLayout {
                Layout.fillWidth:true
                Txt {
                    Layout.fillWidth:true;color:ui.soft;font.pixelSize:ui.sm
                    text:dialog.plan?[dialog.modelName,dialog.plan.brief.bpm+" BPM",
                        qsTr("%1 s crossfade").arg(dialog.plan.brief.crossfade)].join("   ·   "):
                        qsTr("Describe the whole set, or fill in the sections you want to guide.")
                }
                Txt {
                    visible:!!dialog.plan;color:ui.muted;font.pixelSize:ui.sm
                    text:qsTr("Planned energy")
                }
            }
        }
    }
    function tint(section) {return section==="intro"?ui.blue:section==="ending"?ui.orange:ui.active}
    function sectionName(section) {return section==="intro"?qsTr("Intro"):section==="ending"?qsTr("Ending"):qsTr("Middle")}
    ColumnLayout {
        Layout.fillWidth:true;visible:dialog.review;spacing:ui.px(8)
        RowLayout {
            Layout.fillWidth:true
            Txt {text:qsTr("Running order");font.weight:Font.DemiBold;Layout.fillWidth:true}
            Txt {text:qsTr("%Ln tracks","",dialog.parts.length)+"  ·  "+qsTr("%1 before mixing").arg(ui.time(dialog.plan?.source_seconds||0));color:ui.muted;font.pixelSize:ui.sm}
            Btn {
                objectName:"suggestSetTitles";text:dialog.width<ui.px(660)?"":qsTr("Titles")
                symbol:"pencil";hint:qsTr("Suggest titles");textSize:ui.sm;implicitHeight:ui.px(31)
                enabled:!!dialog.plan&&!dialog.stale&&!dialog.submitting&&!dialog.issue
                onClicked:trackTitles.set()
            }
            Btn {
                objectName:"suggestSet";text:qsTr("Suggest ideas");ink:ui.active
                symbol:"wand-sparkles";textSize:ui.sm;implicitHeight:ui.px(31)
                enabled:!!dialog.plan&&!dialog.stale&&!dialog.submitting&&!dialog.issue
                onClicked:djWriter.show()
            }
        }
        ListView {
            id:cues
            objectName:"setTrackList"
            property int expandedRow:-1
            Layout.fillWidth:true;Layout.preferredHeight:Math.min(ui.px(346),win.height*0.37)
            clip:true;boundsBehavior:Flickable.StopAtBounds
            ScrollBar.vertical:ScrollBar{}
            model:dialog.review?dialog.parts:[]
            currentIndex:-1
            delegate:Rectangle {
                id:part
                required property int index
                required property var modelData
                readonly property var recipe:modelData.recipe
                readonly property bool expanded:cues.expandedRow===index
                objectName:"setPart"+index
                width:cues.width-ui.px(10)
                height:row.implicitHeight+ui.px(21)
                radius:ui.radius
                color:expanded?ui.selected:point.hovered?ui.hover:"transparent"
                HoverHandler{id:point;cursorShape:Qt.PointingHandCursor}
                TapHandler{onTapped:cues.expandedRow=part.expanded?-1:part.index}
                ColumnLayout {
                    id:row
                    anchors.left:parent.left;anchors.right:parent.right;anchors.verticalCenter:parent.verticalCenter
                    anchors.margins:ui.px(8);spacing:ui.px(9)
                    RowLayout {
                        Layout.fillWidth:true;spacing:ui.px(10)
                        Txt{text:ui.time(part.modelData.start);font.weight:Font.DemiBold;Layout.preferredWidth:ui.px(63)}
                        Txt{
                            text:dialog.sectionName(part.modelData.section);color:dialog.tint(part.modelData.section)
                            font.pixelSize:ui.sm;font.weight:Font.DemiBold;Layout.preferredWidth:ui.px(70)
                        }
                        Txt{Layout.fillWidth:true;text:part.recipe.title}
                        Txt{text:part.recipe.key;color:ui.muted;font.pixelSize:ui.sm}
                        Txt{text:ui.time(part.recipe.seconds);color:ui.soft}
                        Btn {
                            objectName:"editSetPart"+part.index;symbol:"pencil"
                            iconSize:ui.px(14);hint:qsTr("Edit track idea")
                            implicitHeight:ui.px(25);implicitWidth:ui.px(25)
                            enabled:!dialog.submitting&&!dialog.stale
                            onClicked:djPartDialog.show(part.index)
                        }
                        Glyph{name:part.expanded?"chevron-down":win.rtl?"chevron-left":"chevron-right";edge:ui.px(14)}
                    }
                    Txt {
                        visible:part.expanded;Layout.fillWidth:true;text:ui.musicCaption(part.recipe.prompt,part.recipe.genre)
                        wrapMode:Text.Wrap;color:ui.soft;font.pixelSize:ui.sm
                    }
                }
                Divider{width:parent.width;anchors.bottom:parent.bottom}
            }
        }
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap;font.pixelSize:ui.sm;color:ui.muted
            text:dialog.cloud?qsTr("Only approved tracks go to the provider. If the recordings are short, you can approve extra tracks in the queue."):
                qsTr("Tracks render one at a time. Short recordings may need an extra local track. The mix is saved separately as a FLAC file.")
        }
    }
    RowLayout {
        visible:!!dialog.problem;Layout.fillWidth:true
        Txt {Layout.fillWidth:true;color:ui.danger;wrapMode:Text.Wrap;text:dialog.problem}
        Btn {visible:!!dialog.ideas.length;text:qsTr("Reset ideas");onClicked:dialog.ideas=[]}
        Btn {objectName:"setSetup";visible:!dialog.usable;text:qsTr("Local models");symbol:"layers";onClicked:settingsDialog.show(1)}
    }
}
