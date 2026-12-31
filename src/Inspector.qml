import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: panel
    readonly property Design ui: Design { followZoom: visible }
    property var track:null
    property bool inlinePanel:true
    readonly property var r: track ? track.recipe : null
    readonly property var meta: track ? track.meta : null
    readonly property real desiredHeight: scroll.contentHeight
    readonly property bool hasLyrics: !!r && !!r.lyrics && r.lyrics.trim().toLowerCase()!=="[instrumental]"
    readonly property bool playable: !!meta && !meta.trashed
    readonly property bool episode:track?.source==="podcast"
    readonly property bool spoken:track?.source==="voice"
    readonly property int inset: inlinePanel ? ui.px(25) : 0
    color: inlinePanel ? ui.side : "transparent"
    Divider {visible:panel.inlinePanel;height:parent.height}
    function closeInfo(){ if(!inlinePanel)infoDialog.close() }
    function act(k){const track=panel.track;closeInfo();win.handleTrack(track,k)}
    onTrackChanged: if(scroll)scroll.contentY=0
    ColumnLayout {
        anchors.fill:parent
        anchors.leftMargin:panel.inset
        anchors.rightMargin:panel.inset
        spacing:0
        visible:!!panel.track
        RowLayout {
            visible:panel.inlinePanel
            Layout.fillWidth:true
            Layout.preferredHeight:win.headerHeight
            Txt {Layout.fillWidth:true;text:qsTr("Track info");font.pixelSize:ui.px(19);font.weight:Font.DemiBold}
            Btn {symbol:"x";hint:qsTr("Hide track info");onClicked:win.showPanel=false}
        }
        Flickable {
            id:scroll
            Layout.fillWidth:true;Layout.fillHeight:true
            boundsBehavior:Flickable.StopAtBounds
            clip:true
            contentWidth:width
            contentHeight:panelBody.implicitHeight+15
            ScrollBar.vertical: ScrollBar {width:4}
            ColumnLayout {
                id:panelBody
                width:scroll.width
                spacing:ui.px(14)
                RowLayout {
                    visible:!panel.inlinePanel
                    Layout.fillWidth:true
                    spacing:12
                    Cover {meta:panel.meta;edge:ui.px(84)}
                    ColumnLayout {
                        Layout.fillWidth:true
                        Txt {Layout.fillWidth:true;wrapMode:Text.Wrap;text:panel.meta?panel.meta.title:"";font.pixelSize:ui.px(19);font.weight:Font.Bold}
                        Txt {Layout.fillWidth:true;text:panel.meta?[panel.meta.artist,panel.meta.genre,ui.time(Math.round(panel.track.duration))].filter(Boolean).join(" · "):"";color:ui.muted}
                    }
                }
                Item {
                    visible:panel.inlinePanel
                    Layout.fillWidth:true
                    Layout.preferredHeight:coverArt.edge
                    Cover {
                        id:coverArt;anchors.horizontalCenter:parent.horizontalCenter
                        meta:panel.meta
                        edge:Math.max(1,Math.min(Math.round(parent.width),Math.round(win.height*0.31)))
                    }
                    Btn {
                        anchors.horizontalCenter:coverArt.horizontalCenter;anchors.bottom:parent.bottom;anchors.bottomMargin:14
                        symbol:panel.track&&player.idNow===panel.track.id&&player.playing?"pause":"play"
                        hint:qsTr("Play or pause")
                        solid:true;implicitHeight:42;corners:width/2
                        fill:"#c2080910";ink:"white"
                        onClicked:player.toggle(panel.track,win.activeTracks)
                    }
                }
                ColumnLayout {
                    Layout.fillWidth:true;visible:panel.inlinePanel
                    spacing:6
                    Txt {
                        Layout.fillWidth:true
                        font.pixelSize:ui.px(21);font.letterSpacing:-0.3;font.weight:Font.Bold
                        wrapMode:Text.Wrap;maximumLineCount:3
                        text:panel.meta?panel.meta.title:""
                    }
                    Txt {Layout.fillWidth:true;text:panel.meta?[panel.meta.artist,panel.meta.genre,ui.time(Math.round(panel.track.duration))].filter(Boolean).join(" · "):"";color:ui.muted}
                }
                RowLayout {
                    visible:panel.playable
                    Layout.fillWidth:true
                    spacing:6
                    Btn {
                        visible:!panel.inlinePanel
                        kind:"primary";symbol:panel.track&&player.idNow===panel.track.id&&player.playing?"pause":"play"
                        hint:qsTr("Play or pause");solid:true
                        onClicked:player.toggle(panel.track,win.activeTracks)
                    }
                    Btn {Layout.fillWidth:true;kind:"outline";symbol:"pencil";text:qsTr("Edit");onClicked:panel.act("edit")}
                    Btn {objectName:"infoGenerateCover";kind:"outline";symbol:"image";hint:qsTr("Generate cover");onClicked:panel.act("cover")}
                    Btn {Layout.fillWidth:true;kind:"outline";symbol:"download";text:qsTr("Export");onClicked:panel.act("export")}
                    Btn {kind:"outline";symbol:"list-plus";hint:qsTr("Add to playlist");onClicked:panel.act("playlist")}
                }
                RowLayout {
                    visible:panel.playable
                    Layout.fillWidth:true;spacing:4
                    Stars {
                        objectName:"infoStars"
                        edge:ui.px(26);value:panel.meta?panel.meta.rating||0:0
                        onRated:n=>win.mark([panel.track.id],{rating:n})
                    }
                    Item {Layout.fillWidth:true}
                    Btn {
                        readonly property var choice:ui.decision(panel.meta?panel.meta.review:"")
                        Layout.maximumWidth:panel.width*0.48
                        text:panel.meta && panel.meta.review?choice.label:qsTr("Review")
                        ink:choice.color;symbol:choice.icon;pad:6;textSize:ui.px(13);arrow:true
                        hint:qsTr("Rate & review")
                        onClicked:reviewDialog.show([panel.track.id])
                    }
                }
                Divider {Layout.fillWidth:true}
                Btn {
                    visible:panel.playable&&!!panel.track?.dj
                    Layout.fillWidth:true;kind:"outline";symbol:"list-music";text:qsTr("Cue points")
                    onClicked:panel.act("cues")
                }
                GridLayout {
                    columns:2
                    rowSpacing:10;columnSpacing:16
                    Layout.fillWidth:true
                    Tagline{text:qsTr("Model")}
                    Txt {text:panel.r?ui.model(panel.r.model):"";Layout.fillWidth:true}
                    Tagline{text:qsTr("Format")}
                    Txt {text:panel.track?panel.track.format+" · "+(panel.track.sample_rate/1000)+" kHz · "+(panel.track.channels===2?qsTr("Stereo"):panel.track.channels+" ch"):""; Layout.fillWidth:true}
                    Tagline{visible:!!panel.meta&&!!panel.meta.album;text:qsTr("Album")}
                    Txt {visible:!!panel.meta&&!!panel.meta.album;text:panel.meta?panel.meta.album:"";Layout.fillWidth:true}
                    Tagline{visible:!!panel.meta&&!!(panel.meta.bpm||panel.meta.key);text:qsTr("Tempo & key")}
                    Txt {visible:!!panel.meta&&!!(panel.meta.bpm||panel.meta.key);text:panel.meta?[panel.meta.bpm?panel.meta.bpm+" BPM":"",panel.meta.key].filter(Boolean).join("  ·  "):"";Layout.fillWidth:true}
                    Tagline{visible:!!panel.r&&panel.r.seed!==null;text:qsTr("Seed")}
                    Txt {visible:!!panel.r&&panel.r.seed!==null;text:visible?String(panel.r.seed):"";Layout.fillWidth:true}
                    Tagline{visible:!!panel.r&&!!panel.r.settings;text:qsTr("Steps")}
                    Txt {visible:!!panel.r&&!!panel.r.settings;text:visible?String(panel.r.settings.steps):"";Layout.fillWidth:true}
                    Tagline{text:qsTr("Added")}
                    Txt {text:{void translator.language;return panel.track?new Date(panel.track.added).toLocaleDateString(Qt.locale(),Locale.ShortFormat):""}
                        Layout.fillWidth:true}
                    Tagline{visible:!!panel.r&&!!panel.r.reference;text:qsTr("Reference")}
                    Txt {visible:!!panel.r&&!!panel.r.reference;text:visible?panel.r.reference.title:"";Layout.fillWidth:true}
                    Tagline{visible:!!panel.meta&&!!panel.meta.tags;text:qsTr("Tags")}
                    Txt {visible:!!panel.meta&&!!panel.meta.tags;text:panel.meta?panel.meta.tags:"";Layout.fillWidth:true;wrapMode:Text.Wrap}
                }
                Divider {Layout.fillWidth:true}
                RowLayout {
                    visible:panel.playable
                    Layout.fillWidth:true
                    Btn {objectName:"newVersion";Layout.fillWidth:true;kind:"outline";text:panel.episode?qsTr("Open episode"):panel.spoken?qsTr("Reuse dialogue"):qsTr("Create variation");symbol:panel.episode||panel.spoken?"mic":"git-branch";onClicked:panel.act("variation")}
                    Btn {objectName:"viewVersions";Layout.fillWidth:true;kind:"outline";text:qsTr("Versions");symbol:"git-fork";onClicked:panel.act("versions")}
                }
                RowLayout {
                    Layout.fillWidth:true;visible:panel.playable
                    Btn {Layout.fillWidth:true;kind:"outline";text:qsTr("Edit audio");symbol:"scissors";onClicked:panel.act("editAudio")}
                    Btn {Layout.fillWidth:true;kind:"outline";text:qsTr("Audio analysis");symbol:"scan-line";onClicked:panel.act("analyze")}
                }
                Btn {visible:panel.playable;Layout.fillWidth:true;kind:"outline";text:qsTr("Use as reference");symbol:"audio-waveform";onClicked:panel.act("ref")}
                RowLayout {
                    visible:!!panel.r&&!!panel.r.prompt
                    Layout.fillWidth:true
                    Txt {Layout.fillWidth:true;text:qsTr("Prompt");font.weight:Font.DemiBold}
                    Btn {symbol:"copy";hint:qsTr("Copy prompt");implicitHeight:26;iconSize:15;onClicked:{backend.copy(panel.r.prompt);win.notice(qsTr("Copied prompt"))}}
                }
                Txt {
                    Layout.fillWidth:true;visible:!!text;color:ui.soft
                    text:panel.r?panel.r.prompt:"";wrapMode:Text.Wrap;lineHeight:1.20
                }
                Btn {visible:!!panel.r&&!!panel.r.prompt&&!panel.episode&&!panel.spoken;Layout.fillWidth:true;kind:"outline";symbol:"rotate-ccw";text:qsTr("Reuse prompt");onClicked:panel.act("reuse")}
                Txt {visible:!!panel.meta&&!!panel.meta.notes;text:qsTr("Notes");font.weight:Font.DemiBold}
                Txt {Layout.fillWidth:true;visible:!!text;color:ui.soft;text:panel.meta?panel.meta.notes:"";wrapMode:Text.Wrap}
                RowLayout {
                    Layout.fillWidth:true;visible:panel.hasLyrics
                    Txt {Layout.fillWidth:true;text:panel.spoken||panel.episode?qsTr("Transcript"):qsTr("Lyrics");font.weight:Font.DemiBold}
                    Btn {symbol:"copy";hint:panel.spoken||panel.episode?qsTr("Copy transcript"):qsTr("Copy lyrics");implicitHeight:26;iconSize:15;onClicked:{backend.copy(panel.r.lyrics);win.notice(panel.spoken||panel.episode?qsTr("Transcript copied"):qsTr("Copied lyrics"))}}
                }
                Txt {Layout.fillWidth:true;visible:!!text;color:ui.soft;text:panel.hasLyrics?panel.r.lyrics:"";wrapMode:Text.Wrap;lineHeight:1.22}
                Btn {symbol:"folder-open";text:qsTr("Show in folder");onClicked:if(panel.track)backend.showFile(panel.track.path)}
            }
        }
    }
}
