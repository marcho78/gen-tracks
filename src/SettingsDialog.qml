pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Modal {
    id:dialog
    objectName:"settingsDialog"
    targetWidth:ui.px(658)
    gap:win.compactHeight&&pane===1?ui.px(5):ui.px(13)
    heading:qsTr("Settings")
    readonly property bool compactModels:win.height<ui.px(620)
    readonly property bool folderEditable:!win.installingId&&podcast.action!=="install"
    titleAccessory:pane===1&&compactModels?folderBar:null
    readonly property RowLayout folderBar:RowLayout {
        spacing:ui.px(6)
        Field {
            id:modelsRoot;objectName:"modelsRoot";Layout.fillWidth:true
            Layout.preferredHeight:dialog.compactModels?ui.barHeight(36):ui.px(42)
            enabled:dialog.folderEditable
            placeholderText:qsTr("Models folder")
            Accessible.name:qsTr("Models folder")
        }
        Btn {
            symbol:"folder-open";kind:"outline";hint:qsTr("Choose folder")
            enabled:dialog.folderEditable
            onClicked:backend.pickFolder("models",modelsRoot.text)
        }
        Btn {
            objectName:"scanModels";symbol:"refresh-cw";kind:"outline";hint:qsTr("Rescan models")
            enabled:dialog.folderEditable&&!dialog.modelPathChanged&&!modelPanel.deviceChanged
            onClicked:backend.request({op:"scanModels"})
        }
    }
    property bool savedRoot:false
    property bool automaticBackups:true
    property bool notifications:false
    property bool backingUp:false
    property bool launchTour:false
    property string backupPath:""
    property int pane:0
    property string importResult:""
    readonly property bool instant:pane===1||pane===3||pane===4
    readonly property bool modelPathChanged: modelsRoot.text.trim()!==backend.status.config?.models
    function showAce() {show(1,false,"ACE-Step")}
    function showDevice(id,reason="") {
        show(1,win.artModels.some(m=>m.id===id))
        modelPanel.reviewDevice(id,reason)
    }
    function show(page=0,artwork=false,search="") {
        savedRoot=false
        modelPanel.resetFilter(artwork,search)
        if(page===1&&pane===1)backend.request({op:"scanModels"})
        pane=page
        importResult=""
        const cfg=backend.status.config
        if(!cfg)return
        automaticBackups=cfg.automatic_backups!==false
        notifications=!!cfg.notifications
        modelPanel.ggufBackend=cfg.gguf_backend||"auto"
        modelPanel.gpuKey=cfg.gguf_gpu||""
        modelsRoot.text=cfg.models
        musicRoot.text=cfg.music
        open()
    }
    readonly property bool changed:modelPathChanged || modelPanel.deviceChanged || musicRoot.text.trim()!==backend.status.config?.music ||
        automaticBackups!==(backend.status.config?.automatic_backups!==false) || notifications!==!!backend.status.config?.notifications
    readonly property bool unsaved:changed||cloudPane.hasInput||cloudPane.saving
    function saveOptions(){
        if(!changed && instant){close();return}
        savedRoot=pane===1&&(modelPathChanged||modelPanel.deviceChanged)
        backend.request({op:"settings",config:{models:modelsRoot.text.trim(),music:musicRoot.text.trim(),
            gguf_backend:modelPanel.ggufBackend,gguf_gpu:modelPanel.gpuKey,
            automatic_backups:automaticBackups,notifications:notifications}})
    }
    onPaneChanged:if(pane===1)backend.request({op:"scanModels"})
    onClosed:{
        cloudPane.clearInputs()
        if(launchTour){launchTour=false;welcome.show()}
    }
    confirmText:cloudPane.hasInput?qsTr("Save keys"):instant&&!changed?qsTr("Done"):pane===1&&(modelPathChanged||modelPanel.deviceChanged)?qsTr("Save and rescan"):qsTr("Save")
    cancelText:instant&&!changed&&!cloudPane.hasInput?"":qsTr("Cancel")
    canAccept:!cloudPane.saving && (!cloudPane.hasInput||!cloudPane.busy) && !!modelsRoot.text.trim() && !!musicRoot.text.trim()
    onAccepted:{if(cloudPane.hasInput)cloudPane.apply();else saveOptions()}
    extraText:pane===4?"GitHub":pane===3?qsTr("API usage"):qsTr("Library data")
    extraIcon:pane===4?"external-link":pane===3?"chart-column":"database"
    onExtra:{
        if(pane===4)Qt.openUrlExternally("https://github.com/marcho78/gen-tracks")
        else if(pane===3)usageDialog.show()
        else backend.openFolder(backend.status.storage)
    }
    Connections {
        target:backend
        function onEventReceived(e){
            if(e.event==="imported"&&dialog.visible){
                dialog.importResult=e.value.added?qsTr("Added %Ln tracks","",e.value.added):qsTr("No new audio files found.")
            }
            if(e.event==="backupComplete"){
                dialog.backupPath=e.path
                dialog.backingUp=false
            }
        }
        function onFailed(message){dialog.backingUp=false}
        function onFolderSelected(kind,path) {
            if(kind==="models")modelsRoot.text=path
            if(kind==="music")musicRoot.text=path
        }
    }
    Rectangle {
        id:settingsTabs
        Layout.fillWidth:true
        implicitHeight:ui.px(44);radius:ui.radius;color:ui.base
        RowLayout {
            anchors.fill:parent;anchors.margins:ui.px(4);spacing:ui.px(3)
            Repeater {
                model:[qsTr("General"),qsTr("Local models"),qsTr("Backups"),qsTr("Cloud"),qsTr("About")]
                delegate:Btn {
                    required property int index
                    required property string modelData
                    objectName:"settingsPane"+index
                    Layout.fillWidth:true;Layout.preferredWidth:Math.max(ui.px(80),implicitWidth);Layout.fillHeight:true
                    active:dialog.pane===index
                    Accessible.role:Accessible.PageTab
                    Accessible.checked:active
                    text:modelData;hint:text
                    textSize:dialog.width<ui.px(540)?ui.sm:ui.body
                    pad:5
                    symbol:dialog.width<ui.px(630)?"":["settings","layers","database-backup","cloud","info"][index]
                    onClicked:dialog.pane=index
                }
            }
        }
    }
    AboutPanel {visible:dialog.pane===4;Layout.fillWidth:true}
    CloudSettings {
        id:cloudPane
        Layout.fillWidth:true
        visible:dialog.pane===3
        onVisibleChanged:if(visible)accounts.refresh()
        onSavedAll:dialog.saveOptions()
    }
    ColumnLayout {
        Layout.fillWidth:true;Layout.minimumHeight:ui.px(300)
        visible:dialog.pane===0;spacing:ui.px(13)
        RowLayout {
            Layout.fillWidth:true
            Btn {
                objectName:"appearanceSettings";text:qsTr("Appearance")
                kind:"outline";symbol:"palette";hint:"Ctrl + ."
                onClicked:appearanceDialog.show()
            }
            Txt {
                Layout.fillWidth:true;Layout.leftMargin:6;font.pixelSize:ui.sm;color:ui.muted
                text:qsTr("Accent color, spacing, corners and motion")
            }
            Btn {
                objectName:"replayTour";symbol:"sparkles";text:qsTr("Setup and tour")
                visible:!welcome.visible&&!help.visible
                enabled:!dialog.changed&&!cloudPane.hasInput&&!cloudPane.saving
                hint:enabled?"Ctrl + Shift + F1":qsTr("Save your changes first.")
                onClicked:{dialog.launchTour=true;dialog.close()}
            }
        }
        Flip {
            Layout.fillWidth:true;objectName:"notifications"
            enabled:backend.status.canNotify!==false
            text:enabled?qsTr("Notify me when a batch finishes"):qsTr("Install notify-send for desktop notifications")
            on:dialog.notifications;onToggledTo:b=>dialog.notifications=b
        }
        RowLayout {
            Layout.fillWidth:true
            Btn {
                objectName:"titleSettings"
                text:qsTr("Title writer")
                kind:"outline";symbol:"wand-sparkles"
                onClicked:trackTitles.settings()
            }
            Txt {
                Layout.fillWidth:true;Layout.leftMargin:6;font.pixelSize:ui.sm;color:ui.muted
                text:trackTitles.settingLabel
            }
        }
        RowLayout {
            Layout.fillWidth:true
            Btn {
                objectName:"promptSettings"
                text:qsTr("Prompt writer")
                kind:"outline";symbol:"wand-sparkles"
                onClicked:assistDialog.show("settings")
            }
            Txt {
                Layout.fillWidth:true;Layout.leftMargin:6;font.pixelSize:ui.sm;color:ui.muted
                text:promptWriter.settingsLabel
            }
        }
        Tagline{text:qsTr("Generated audio")}
        RowLayout {
            Layout.fillWidth:true
            Field {id:musicRoot;objectName:"musicRoot";Layout.fillWidth:true;placeholderText:qsTr("Output folder")}
            Btn {symbol:"folder-open";kind:"outline";hint:qsTr("Choose folder");onClicked:backend.pickFolder("music",musicRoot.text)}
        }
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap;color:ui.muted;font.pixelSize:ui.sm
            text:qsTr("New tracks are saved as FLAC. Imported files stay in place. Rescan audio checks test_outputs in your saved models folder.")
        }
        RowLayout {
            Layout.fillWidth:true
            Btn {
                text:qsTr("Import folder");symbol:"folder-input";kind:"outline"
                onClicked:backend.pickFolder("import","")
            }
            Btn {
                objectName:"rescan";text:qsTr("Rescan audio");symbol:"refresh-cw";kind:"outline"
                enabled:!dialog.modelPathChanged&&!backend.mediaJobs
                onClicked:{dialog.importResult="";backend.request({op:"discover"})}
            }
            Item{Layout.fillWidth:true}
            Btn {symbol:"keyboard";hint:qsTr("Help and shortcuts");visible:!help.visible;onClicked:help.show(true)}
        }
        Txt {
            Layout.fillWidth:true;visible:!!text;wrapMode:Text.Wrap;font.pixelSize:ui.sm;color:ui.active
            text:dialog.modelPathChanged?qsTr("Save the models folder before rescanning."):win.loadMessage||dialog.importResult
        }
        Item{Layout.fillHeight:true}
    }
    ColumnLayout {
        // Keep the category tabs and footer stationary while filtering or rescanning.
        Layout.fillWidth:true
        Layout.preferredHeight:Math.max(implicitHeight,Math.min(ui.px(600),dialog.maxBodyHeight-settingsTabs.implicitHeight-dialog.gap))
        visible:dialog.pane===1;spacing:ui.px(win.compactHeight?4:8)
        LayoutItemProxy {target:dialog.folderBar;visible:!dialog.compactModels;Layout.fillWidth:true}
        Txt {
            visible:dialog.modelPathChanged
            Layout.fillWidth:true;wrapMode:Text.Wrap;font.pixelSize:ui.sm;color:ui.orange
            text:qsTr("Save to check the new folder. The list shows the current installation.")
        }
        LocalModels {
            id:modelPanel
            Layout.fillWidth:true;Layout.fillHeight:true
            pathChanged:dialog.modelPathChanged
        }
    }
    ColumnLayout {
        Layout.fillWidth:true;Layout.minimumHeight:ui.px(300)
        visible:dialog.pane===2;spacing:ui.px(13)
        Flip {
            Layout.fillWidth:true;objectName:"automaticBackups"
            text:qsTr("Back up the library daily on launch")
            on:dialog.automaticBackups;onToggledTo:b=>dialog.automaticBackups=b
        }
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap;color:ui.muted;font.pixelSize:ui.sm
            text:qsTr("Keep seven daily backups of the library and cover art. Audio stays in its original folders. Manual backups are kept until you remove them.")
        }
        RowLayout {
            Layout.fillWidth:true
            Btn {
                objectName:"backup";kind:"outline";symbol:"database-backup"
                enabled:!dialog.backingUp;text:dialog.backingUp?qsTr("Backing up…"):qsTr("Back up now")
                onClicked:{dialog.backingUp=true;backend.request({op:"backup"})}
            }
            Btn {
                visible:!!dialog.backupPath
                text:qsTr("Show in folder");symbol:"folder-open"
                onClicked:backend.showFile(dialog.backupPath)
            }
        }
        Divider {Layout.fillWidth:true}
        Tagline {text:qsTr("Backup folder")}
        RowLayout {
            Layout.fillWidth:true
            Txt {
                text:backend.status.storage?backend.status.storage+"/backups":""
                elide:Text.ElideMiddle;Layout.fillWidth:true;color:ui.soft
            }
            Btn {
                symbol:"folder-open";hint:qsTr("Show in folder")
                enabled:!!dialog.backupPath||!!backend.status.backupFolder
                onClicked:backend.openFolder(backend.status.storage+"/backups")
            }
        }
        Item{Layout.fillHeight:true}
    }
}
