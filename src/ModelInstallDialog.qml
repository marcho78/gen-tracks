pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Modal {
    id:dialog
    objectName:"modelInstallDialog"
    property var entry:({})
    readonly property bool miniMax:ui.miniMax(entry.id)
    readonly property bool gguf:entry.id==="minimax-gguf"
    readonly property bool bundled:gguf||!!entry.bundled||!!entry.artwork
    readonly property bool missing:!!entry.requires?.length
    readonly property bool shortOnSpace:entry.spaceFree!==null&&entry.spaceFree!==undefined&&entry.spaceFree<entry.spaceNeeded
    function show(model) { entry=model;open() }
    heading:bundled?entry.name:qsTr("Set up %1").arg(entry.name||"")
    targetWidth:ui.px(520)
    canAccept:!missing&&!shortOnSpace&&!entry.deviceError&&!win.installingId
    confirmText:entry.repair?qsTr("Repair and enable"):entry.downloadBytes?qsTr("Download and enable"):
        bundled?qsTr("Check files"):qsTr("Set up and enable")
    confirmIcon:"download"
    extraText:qsTr("Model terms")
    extraIcon:"external-link"
    onExtra:Qt.openUrlExternally(entry.source)
    onAccepted:{
        if(!canAccept)return
        backend.request({op:"installModel",model:entry.id})
        close()
    }
    Rectangle {
        Layout.fillWidth:true;implicitHeight:Math.max(ui.px(74),fileInfo.implicitHeight+ui.px(26));radius:ui.radius;color:ui.base
        RowLayout {
            anchors.fill:parent;anchors.margins:ui.px(13);spacing:ui.px(14)
            Glyph {edge:ui.px(28);name:ui.modelIcon(dialog.entry.id);tint:ui.modelColor(dialog.entry.id)}
            ColumnLayout {
                id:fileInfo
                Layout.fillWidth:true;spacing:ui.px(4)
                Txt {
                    objectName:"modelDownloadSize"
                    Layout.fillWidth:true;font.weight:Font.DemiBold;wrapMode:Text.Wrap;elide:Text.ElideNone
                    text:!dialog.entry.downloadBytes?qsTr("Check existing model files"):
                        dialog.entry.downloadBytes<dialog.entry.weightBytes?
                            qsTr("%1 left to download · %2 total").arg(ui.modelSize(dialog.entry.downloadBytes)).arg(ui.modelSize(dialog.entry.weightBytes)):
                            qsTr("%1 of model weights").arg(ui.modelSize(dialog.entry.downloadBytes))
                }
                Txt {
                    Layout.fillWidth:true;elide:Text.ElideMiddle;text:dialog.entry.path||""
                    font.pixelSize:ui.sm;color:ui.muted
                }
            }
        }
    }
    Txt {
        visible:!!dialog.entry.spaceNeeded&&(!dialog.bundled||dialog.shortOnSpace||dialog.entry.spaceNeeded!==dialog.entry.downloadBytes)
        Layout.fillWidth:true;wrapMode:Text.Wrap;elide:Text.ElideNone
        color:dialog.shortOnSpace?ui.orange:ui.soft;font.weight:Font.Medium
        text:qsTr("Allow %1 for setup").arg(ui.modelSize(dialog.entry.spaceNeeded||0))
            +(dialog.entry.spaceFree?("  ·  "+qsTr("%1 free").arg(ui.modelSize(dialog.entry.spaceFree))):"")
    }
    Txt {
        visible:!!dialog.entry.repair
        Layout.fillWidth:true;wrapMode:Text.Wrap;elide:Text.ElideNone;color:ui.soft
        text:qsTr("Setup will check the installation and replace missing or damaged files. Your music stays in place.")
    }
    Txt {
        visible:!!dialog.entry.cachedBytes
        Layout.fillWidth:true;wrapMode:Text.Wrap;elide:Text.ElideNone;color:ui.soft
        text:qsTr("Found %1 on disk. Setup reuses verified files and downloads replacements if needed.").arg(ui.modelSize(dialog.entry.cachedBytes||0))
    }
    Txt {
        Layout.fillWidth:true;wrapMode:Text.Wrap;elide:Text.ElideNone;color:dialog.entry.deviceError?ui.orange:ui.soft
        text:dialog.entry.deviceError||(dialog.bundled?
            (dialog.entry.device?.backend==="CPU"?qsTr("On CPU, long tracks can take hours. Try a 10-second clip first."):
                qsTr("%1 on %2").arg(dialog.entry.device?.backend||"Vulkan").arg(dialog.entry.device?.name||"")):
            qsTr("Gen Tracks will set up a private Python environment for your NVIDIA GPU. New runtimes need additional disk space."))
    }
    Txt {
        Layout.fillWidth:true;wrapMode:Text.Wrap;elide:Text.ElideNone;color:ui.soft
        text:dialog.bundled?qsTr("Only the weights are downloaded. Gen Tracks verifies each file with SHA-256 before use."):
            qsTr("Setup downloads code and dependencies, then checks each model file. Your prompts and audio stay on this computer.")
    }
    Txt {
        visible:ui.stableAudio(dialog.entry.id)
        Layout.fillWidth:true;wrapMode:Text.Wrap;elide:Text.ElideNone;font.pixelSize:ui.sm;color:ui.muted
        text:"Stable Audio 3 · Stability AI Community License\nT5Gemma · Gemma Terms of Use"
    }
    Txt {
        visible:dialog.miniMax;Layout.fillWidth:true;wrapMode:Text.Wrap;elide:Text.ElideNone;font.pixelSize:ui.sm;color:ui.muted
        text:"MiniMax-Music3 · MiniMax Music 3 Community License\n"+(dialog.gguf?
             "Serveurperso · Q5_K_M / Q8_0 / Q4_K_M":"neuregex + Comfy-Org · W4A8 / INT8")
    }
    Txt {
        Layout.fillWidth:true;wrapMode:Text.Wrap;elide:Text.ElideNone
        visible:dialog.missing;color:ui.orange
        text:qsTr("Install these tools first, then rescan. %1").arg((dialog.entry.requires||[]).join(", "))
    }
}
