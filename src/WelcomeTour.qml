pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: tour
    objectName: "welcomeTour"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(win.width-32, ui.px(900))
    height: Math.min(win.height-32, ui.px(win.rtl?640:566))
    padding: 1
    modal: true
    dim: true
    focus: true
    closePolicy: Popup.NoAutoClose
    property int step: 1
    property bool firstRun: false
    readonly property bool topmost: opened && win.dialogDepth===1 && !options.visible
    readonly property bool small: width<ui.px(790) || height<ui.px(win.rtl?614:530)
    readonly property int gutter: ui.px(small?19:30)
    // The last field is the saved chapter ID. Keep existing IDs stable so a
    // tour paused on Library before Podcast was added still opens on Library.
    readonly property var chapters: [
        [qsTr("Get started"), "sparkles", "opal", 1],
        [qsTr("Studio"), "audio-lines", "terrain", 2],
        [qsTr("Podcast"), "mic", "silk", 7],
        [qsTr("Library"), "library", "aurora", 3],
        [qsTr("Playback"), "headphones", "harbor", 4],
        [qsTr("DJ & broadcast"), "radio", "warp", 5],
        [qsTr("Preferences"), "settings", "eclipse", 6]
    ]
    readonly property int chapterId: chapters[step-1][3]
    readonly property var titles: [
        qsTr("Welcome to Gen Tracks"), qsTr("Start with a prompt"),
        qsTr("Create a podcast"), qsTr("Keep your takes organized"), qsTr("Listen your way"),
        qsTr("Mix a set or go live"), qsTr("Make it yours")
    ]
    readonly property var intro: [
        qsTr("Choose a starting point or select Podcast to set up a show."),
        qsTr("Describe the sound, then choose Enhance to refine it. The arrow beside Enhance lets you pick a writer."),
        qsTr("Start with a topic or paste your script. Gen Tracks unloads its own writer before music or speech starts."),
        qsTr("Tracks keep their prompts and settings. Use the track menu to compare versions, rate takes or mark a favorite."),
        qsTr("Click a cover to play and the waveform to seek. Press Space to pause or resume."),
        qsTr("Mix a playlist live, create a DJ set from a prompt or broadcast a finished show."),
        qsTr("Change these choices anytime in Settings. Replay this tour with Ctrl + Shift + F1.")
    ]
    readonly property bool hasKey: accounts.services.some(s=>accounts.state(s.id).configured)
    readonly property bool sample: !!compose.prompt && compose.prompt===compose.lastIdea
    readonly property bool writerReady: podcast.project.writer==="managed" &&
        podcast.localWriters.some(w=>w.id===podcast.project.model && w.ready)
    readonly property string contextName: podcast.project.writerContext ?
        (podcast.project.writerContext/1024)+"K" : qsTr("Auto")
    // The cards link to the same dialogs as the studio. Visiting a chapter
    // never starts a download, a payment, playback or a broadcast.
    readonly property var cards: {
        if (!visible) return []
        switch (chapterId) {
        case 1: return [
            ["layers",qsTr("Generate on this computer"),
             win.installingId?qsTr("Installing %1…").arg(ui.model(win.installingId)):
             win.modelCount?qsTr("Ready to use · %1").arg(win.models.map(m=>ui.model(m.id)).join(", ")):
             qsTr("Find music models for your CPU or GPU. Try Stable Audio 3, ACE-Step or MiniMax. Check the size before downloading."),
             ()=>settingsDialog.show(1),win.modelCount>0],
            ["cloud",qsTr("Connect a cloud service"),
             hasKey?qsTr("Keys saved in your desktop keyring. Review connections and API usage."):
             qsTr("Add keys for ACE Cloud, Google Lyria, ElevenLabs or OpenRouter. Cloud requests may cost money."),
             ()=>settingsDialog.show(3),hasKey],
            ["folder-input",qsTr("Bring your own music"),
             backend.mediaJobs?qsTr("Indexing audio…"):win.activeTracks.length?
             qsTr("Your library is ready. Add more audio files anytime."):
             qsTr("Import audio without a model or API key. Your originals stay where they are."),
             ()=>backend.importFiles(),win.activeTracks.length>0]
        ]
        case 2: return [
            ["wand-sparkles",sample?qsTr("Sample prompt added"):compose.prompt?qsTr("Your draft is ready"):qsTr("Try a sample prompt"),
             sample?compose.prompt:compose.prompt?qsTr("Choose Enhance to refine your idea for the selected music model. The arrow beside it opens Prompt writer."):
             qsTr("Put an editable idea in Studio. No audio will be generated."),
             compose.prompt?null:()=>compose.applyIdea(false),sample],
            ["sliders-horizontal",qsTr("Track details"),
             qsTr("Choose a playlist, tempo, key and duration. Use Lyrics for vocals or Reference to guide a compatible model."),
             ()=>detailsDialog.show()],
            ["layers",qsTr("Generate one take or a batch"),
             qsTr("Open Batch for variations, a collection of distinct songs or a cohesive album. Review your plan, then follow each song in Queue.")]
        ]
        case 7: return [
            ["monitor",writerReady?qsTr("Script writer · %1").arg(podcast.writerName):qsTr("Choose a script writer"),
             writerReady?qsTr("Context is set to %1. Open writer settings to change the model or the context size.").arg(contextName):
             qsTr("Try Neutrino-2, Gemma, Qwen or Llama. Check the download size and leave context on Auto (16K or 32K)."),
             podcast.busy?null:()=>podcast.writer(true),writerReady],
            ["audio-lines",qsTr("Set up voices"),
             qsTr("Choose Kokoro, Qwen3-TTS or Chatterbox Turbo for speech. In Voices, preview and assign voices to one to three hosts."),
             ()=>podcast.engines(),podcast.enginesList.some(e=>e.ready)],
            ["mic",firstRun?qsTr("Finish and open Podcast"):qsTr("Open Podcast"),
             qsTr("Add songs and station IDs in Show order. Use Save voice-over to keep a take for a playlist or pad. Ctrl + 0 reopens Podcast."),
             ()=>{tour.finish();win.go("podcast")}]
        ]
        case 3: return [
            ["list-plus",qsTr("New playlist"),
             win.destinationList?qsTr("New takes go to %1. Change the destination beside the track title.").arg(win.destinationList.name):
             qsTr("Create a destination for new takes. Smart playlists collect matches automatically."),
             ()=>nameDialog.playlist(null,null,id=>compose.destination=id),!!win.destinationList],
            ["image",qsTr("Artwork"),
             qsTr("Use F2 to edit titles, genres and covers. Drop in an image or install FLUX or Qwen-Image for custom artwork."),
             ()=>settingsDialog.show(1,true)],
            ["files",qsTr("Media manager"),
             qsTr("Press Ctrl + 8 to tag, move or export files. Filter by Speech to create a voice-over or drag a recording onto a pad.")]
        ]
        case 4: return [
            ["sliders-horizontal",qsTr("Equalizer"),
             qsTr("Shape playback with the equalizer. The original audio stays untouched."),()=>equalizerDialog.open()],
            ["picture-in-picture-2",qsTr("Mini player"),
             qsTr("Press Ctrl + Shift + Space to float the player. Press T there to choose from six themes.")],
            ["sparkles",qsTr("Party mode"),
             qsTr("Press F11 for full-screen playback and timed lyrics. F10 opens Party mode. Press G for the gallery or 9 for the Night Lights fireworks show.")]
        ]
        case 5: return [
            ["auto-dj",qsTr("Auto DJ"),
             qsTr("Mix a playlist with a profile like House or Festival. In Voice-overs, place a station ID over a song or between tracks."),()=>autoDjDialog.show()],
            ["disc-3",qsTr("Create DJ set"),
             qsTr("Describe the intro, middle and ending. Choose a length and keep both the playlist and a continuous mix."),()=>djDialog.show()],
            ["radio",qsTr("Broadcast"),
             qsTr("Press Ctrl + 9. Add songs, playlists or speech to the broadcast queue. Preview privately in the bottom player. Set Monitor for you and On air for listeners.")]
        ]
        default: return [
            ["settings",qsTr("Settings"),
             qsTr("Pick a music folder, adjust appearance and manage automatic updates in About."),()=>settingsDialog.show()],
            ["database-backup",qsTr("Backups"),
             qsTr("Review daily backups of the library and covers. Back up your audio files separately."),()=>settingsDialog.show(2)],
            ["keyboard",qsTr("Help and shortcuts"),
             qsTr("Press F1 for feature guides and keyboard shortcuts. Ctrl + Shift + P searches actions."),()=>help.show()]
        ]
        }
    }
    function show(initial=0) {
        if (visible) return
        firstRun=initial>0
        step=Math.max(1,chapters.findIndex(c=>c[3]===initial)+1)
        open()
    }
    function visit(n) {
        if (n<1 || n>chapters.length || n===step) return
        step=n
        viewport.contentY=0
        next.forceActiveFocus()
        if (firstRun) backend.request({op:"tour",step:chapters[n-1][3]})
    }
    function finish() {
        if (firstRun) backend.request({op:"tour",step:0})
        close()
    }
    onAboutToShow: {win.dialogDepth++;viewport.contentY=0}
    onOpened: next.forceActiveFocus()
    onClosed: win.dialogDepth=Math.max(0,win.dialogDepth-1)
    Shortcut {sequence:"Escape";enabled:tour.topmost;onActivated:tour.finish()}
    Shortcut {sequence:"Right";enabled:tour.topmost;onActivated:tour.visit(tour.step+(win.rtl?-1:1))}
    Shortcut {sequence:"Left";enabled:tour.topmost;onActivated:tour.visit(tour.step+(win.rtl?1:-1))}
    Overlay.modal: Rectangle {color:ui.light?"#85202238":"#b0060710"}
    enter: Transition {
        NumberAnimation {property:"opacity";from:0;to:1;duration:ui.ms(135)}
        NumberAnimation {property:"scale";from:0.98;to:1;duration:ui.ms(165);easing.type:Easing.OutCubic}
    }
    exit: Transition {NumberAnimation {property:"opacity";to:0;duration:ui.ms(85)}}
    background: Rectangle {radius:ui.panel;color:ui.modal;border.color:ui.border}
    contentItem: RowLayout {
        LayoutMirroring.enabled: win.rtl
        LayoutMirroring.childrenInherit: true
        spacing:0
        Rectangle {
            Layout.fillHeight:true
            Layout.preferredWidth:Math.round(tour.width*0.305)
            color:"#101020"
            topLeftRadius:win.rtl?0:ui.panel
            bottomLeftRadius:topLeftRadius
            topRightRadius:win.rtl?ui.panel:0
            bottomRightRadius:topRightRadius
            Image {
                anchors.left:parent.left;anchors.right:parent.right
                anchors.top:parent.top;anchors.topMargin:ui.px(35)
                anchors.bottom:chapterList.top;anchors.bottomMargin:-ui.px(15)
                source:"qrc:/scenes/"+tour.chapters[tour.step-1][2]+".jpg"
                fillMode:Image.PreserveAspectCrop
                sourceSize.width:900
                Loader {
                    anchors.fill:parent
                    active:tour.visible && tour.chapterId===7
                    sourceComponent:PodcastArt {centered:true;hosts:3;bright:false;tint:"#ebb6ff"}
                }
                Rectangle {
                    anchors.fill:parent
                    gradient:Gradient {
                        GradientStop {position:0;color:"#101020"}
                        GradientStop {position:0.35;color:"#00101020"}
                        GradientStop {position:0.65;color:"#00101020"}
                        GradientStop {position:1;color:"#101020"}
                    }
                }
            }
            Brand {
                anchors.top:parent.top;anchors.topMargin:ui.px(24)
                anchors.horizontalCenter:parent.horizontalCenter
                onPhoto:true
                scale:Math.min(1,(parent.width-22)/implicitWidth)
            }
            ColumnLayout {
                id:chapterList
                readonly property bool narrow:width<ui.px(155)
                anchors.left:parent.left;anchors.right:parent.right;anchors.bottom:parent.bottom
                anchors.margins:ui.px(tour.small?10:16)
                spacing:ui.px(3)
                Repeater {
                    model:tour.chapters
                    delegate:AbstractButton {
                        id: chapter
                        required property int index
                        required property var modelData
                        readonly property bool current:tour.step===index+1
                        objectName:"tourStep"+(index+1)
                        Layout.fillWidth:true
                        implicitHeight:Math.min(ui.px(39),Math.floor(tour.height*0.5/tour.chapters.length))
                        leftPadding:ui.px(chapterList.narrow?6:13);rightPadding:leftPadding
                        hoverEnabled:true
                        Accessible.name:modelData[0]
                        Accessible.role:Accessible.PageTab
                        Accessible.checked:current
                        onClicked:tour.visit(index+1)
                        background:Rectangle {
                            color:chapter.current?"#2bffffff":chapter.hovered?"#14ffffff":"transparent"
                            radius:ui.radius
                            border.color:chapter.visualFocus?"white":"transparent"
                        }
                        contentItem:RowLayout {
                            spacing:ui.px(12)
                            Glyph {visible:!chapterList.narrow;name:chapter.modelData[1];edge:ui.px(17);tint:chapter.current?"#86ebd5":"#bdbdd4"}
                            Txt {
                                Layout.fillWidth:true;text:chapter.modelData[0]
                                color:chapter.current?"white":"#cecde1"
                                font.pixelSize:ui.px(tour.small?13:14)
                                font.weight:chapter.current?Font.Bold:Font.Medium
                            }
                        }
                        HoverHandler {cursorShape:Qt.PointingHandCursor}
                    }
                }
            }
        }
        ColumnLayout {
            Layout.fillWidth:true;Layout.fillHeight:true
            Layout.margins:tour.gutter
            spacing:ui.px(tour.small?12:18)
            RowLayout {
                Layout.fillWidth:true
                spacing:ui.px(5)
                Txt {
                    text:qsTr("Step %1 of %2").arg(tour.step).arg(tour.chapters.length)
                    color:ui.active;font.pixelSize:ui.sm;font.weight:Font.DemiBold
                    Layout.rightMargin:ui.px(8)
                }
                Repeater {
                    model:tour.chapters.length
                    delegate:Rectangle {
                        required property int index
                        implicitWidth:ui.px(18);implicitHeight:ui.px(3);radius:2
                        color:index<tour.step?ui.active:ui.border
                    }
                }
                Item {Layout.fillWidth:true}
                Btn {
                    objectName:"skipTour"
                    text:tour.firstRun&&tour.step<tour.chapters.length?qsTr("Skip tour"):qsTr("Close")
                    ink:ui.muted;hint:"Esc";pad:ui.px(6);implicitHeight:ui.px(28)
                    onClicked:tour.finish()
                }
            }
            Flickable {
                id:viewport
                Layout.fillWidth:true;Layout.fillHeight:true
                clip:true
                boundsBehavior:Flickable.StopAtBounds
                contentWidth:width;contentHeight:details.implicitHeight+2
                ScrollBar.vertical:ScrollBar {policy:ScrollBar.AsNeeded}
                ColumnLayout {
                    id:details
                    width:viewport.width-(viewport.contentHeight>viewport.height?ui.px(10):0)
                    spacing:ui.px(tour.small?9:12)
                    Txt {
                        objectName:"tourTitle"
                        Layout.fillWidth:true;wrapMode:Text.Wrap
                        text:tour.titles[tour.step-1]
                        font.pixelSize:ui.px(tour.small?25:30);font.weight:Font.Bold;font.letterSpacing:-0.65
                    }
                    Txt {
                        Layout.fillWidth:true;wrapMode:Text.Wrap
                        text:tour.intro[tour.step-1];color:ui.soft
                        lineHeight:1.12;Layout.bottomMargin:ui.px(6)
                    }
                    Repeater {
                        model:tour.cards
                        delegate:AbstractButton {
                            id:card
                            required property int index
                            required property var modelData
                            readonly property bool link:!!modelData[3]
                            objectName:"tourCard"+index
                            Layout.fillWidth:true
                            enabled:link
                            hoverEnabled:link
                            Accessible.name:modelData[1]
                            Accessible.description:modelData[2]
                            Accessible.role:link?Accessible.Button:Accessible.StaticText
                            padding:ui.px(tour.small?11:14)
                            implicitHeight:row.implicitHeight+padding*2
                            onClicked:modelData[3]()
                            onActiveFocusChanged:if(activeFocus){
                                viewport.contentY=Math.max(0,Math.min(y,Math.max(viewport.contentY,y+height-viewport.height)))
                            }
                            background:Rectangle {
                                color:card.hovered||card.visualFocus?ui.selected:ui.raised
                                border.color:card.visualFocus||card.hovered?ui.active:ui.line
                                radius:ui.radius
                            }
                            contentItem:RowLayout {
                                id:row
                                spacing:ui.px(tour.small?10:14)
                                Rectangle {
                                    readonly property color tone:[ui.active,ui.pink,ui.blue][card.index]
                                    implicitWidth:ui.px(tour.small?32:39);implicitHeight:implicitWidth
                                    color:ui.alpha(tone,0.13);radius:Math.min(ui.radius,ui.px(10))
                                    Glyph {anchors.centerIn:parent;name:card.modelData[0];edge:ui.px(19);tint:parent.tone}
                                }
                                ColumnLayout {
                                    Layout.fillWidth:true;spacing:ui.px(4)
                                    Txt {
                                        Layout.fillWidth:true;wrapMode:Text.Wrap
                                        text:card.modelData[1];font.weight:Font.DemiBold
                                        font.pixelSize:ui.px(15)
                                    }
                                    Txt {
                                        Layout.fillWidth:true;wrapMode:Text.Wrap
                                        text:card.modelData[2];color:ui.soft
                                        font.pixelSize:ui.px(13);lineHeight:1.08
                                    }
                                }
                                Glyph {
                                    visible:card.link
                                    name:card.modelData[4]?"circle-check":"chevron-right"
                                    tint:card.modelData[4]?ui.green:ui.muted;edge:ui.px(17)
                                    rotation:win.rtl&&!card.modelData[4]?180:0
                                }
                            }
                            HoverHandler {enabled:card.link;cursorShape:Qt.PointingHandCursor}
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth:true;spacing:ui.px(9)
                Btn {
                    objectName:"tourBack";visible:tour.step>1
                    text:qsTr("Back");symbol:win.rtl?"arrow-right":"arrow-left"
                    onClicked:tour.visit(tour.step-1)
                }
                Item {Layout.fillWidth:true}
                Btn {
                    id:next
                    objectName:"tourNext"
                    text:tour.step===tour.chapters.length?qsTr("Done"):qsTr("Next")
                    symbol:tour.step===tour.chapters.length?"check":win.rtl?"arrow-left":"arrow-right"
                    kind:"primary";pad:ui.px(20);implicitHeight:ui.px(40)
                    onClicked:if(tour.step===tour.chapters.length)tour.finish();else tour.visit(tour.step+1)
                }
            }
        }
    }
}
