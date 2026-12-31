pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Modal {
    id:dialog
    required property var desk
    objectName:"speechEngines"
    heading:qsTr("Speech engines")
    targetWidth:ui.px(630)
    cancelText:""
    confirmText:qsTr("Done")
    extraText:qsTr("Refresh");extraIcon:"refresh-cw"
    onAccepted:close()
    onExtra:backend.request({op:"scanModels"})
    onOpened:{
        engineFilter.reset()
        if(!desk.busy)backend.request({op:"scanModels"})
    }
    ModelFilter {
        id:engineFilter
        Layout.fillWidth:true
        prefix:"speech"
        entries:dialog.desk.enginesList
        installing:dialog.desk.installId
    }
    SpeechEngineList {
        Layout.fillWidth:true
        desk:dialog.desk
        filter:engineFilter
    }
}
