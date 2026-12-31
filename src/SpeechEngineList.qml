pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id:voices
    required property var desk
    required property ModelFilter filter
    property bool pathChanged:false
    spacing:ui.px(10)
    Txt {
        visible:!win.compactHeight&&voices.filter.results.length>0
        Layout.fillWidth:true;wrapMode:Text.Wrap;elide:Text.ElideNone;color:ui.soft
        text:qsTr("Choose the engines for your hosts. Each one runs locally in its own environment. Setup checks for existing files first.")
    }
    Repeater{
        model:voices.visible?voices.filter.results:[]
        delegate:Rectangle {
            id:card
            required property var modelData
            readonly property int index:voices.desk.enginesList.findIndex(e=>e.id===modelData.id)
            Layout.fillWidth:true;implicitHeight:info.implicitHeight+ui.px(win.compactHeight?16:28)
            color:ui.input;radius:ui.radius;border.color:ui.line
            RowLayout{
                id:info;anchors.verticalCenter:parent.verticalCenter;anchors.left:parent.left;anchors.right:parent.right
                anchors.margins:ui.px(14);spacing:ui.px(14)
                Glyph{name:"audio-lines";edge:ui.px(26);tint:voices.desk.colorFor(card.index)}
                ColumnLayout{
                    Layout.fillWidth:true;spacing:ui.px(5)
                    Txt{Layout.fillWidth:true;text:card.modelData.name;font.weight:Font.DemiBold}
                    Txt{
                        Layout.fillWidth:true;font.pixelSize:ui.sm;color:ui.muted;wrapMode:Text.Wrap;elide:Text.ElideNone
                        text:card.modelData.id==="kokoro"?qsTr("Lightweight voices for fast drafts and narration"):
                            card.modelData.id==="qwen"?qsTr("Nine multilingual voices for conversation"):
                            qsTr("Expressive English speech. Extra voices use Kokoro.")
                    }
                    Txt{
                        Layout.fillWidth:true;font.pixelSize:ui.sm;color:card.modelData.compatible===false?ui.orange:ui.faint
                        wrapMode:Text.Wrap;elide:Text.ElideNone
                        text:card.modelData.deviceError||((card.modelData.requires?.length?
                            qsTr("Install these tools first, then rescan. %1").arg(card.modelData.requires.join(", ")):
                            qsTr("%Ln voices","",card.modelData.voices.length)+"   ·   "+ui.modelSize(card.modelData.bytes)+"   ·   "+ui.hardwareLabel(card.modelData,voices.filter.target!=="compatible")))
                    }
                }
                Btn{
                    objectName:"setupVoice"+card.index
                    enabled:(!card.modelData.ready||!!card.modelData.cudaUpgrade)&&card.modelData.compatible!==false&&!voices.desk.busy&&!voices.pathChanged
                    text:card.modelData.cudaUpgrade?qsTr("Enable CUDA"):card.modelData.ready?qsTr("Installed"):card.modelData.repair?qsTr("Repair"):
                        card.modelData.partial?qsTr("Resume"):qsTr("Set up")
                    symbol:card.modelData.ready&&!card.modelData.cudaUpgrade?"circle-check":"download"
                    ink:card.modelData.ready?ui.green:ui.active
                    kind:card.modelData.ready&&!card.modelData.cudaUpgrade?"plain":"outline"
                    opacity:card.modelData.ready||!voices.desk.busy?1:.5
                    onClicked:voices.desk.install(card.modelData)
                }
            }
        }
    }
    PodcastProgress{desk:voices.desk;Layout.fillWidth:true;visible:voices.desk.action==="install"}
    Txt{
        Layout.fillWidth:true;font.pixelSize:ui.sm;color:ui.muted
        text:voices.desk.enginesList[0]?.path?.replace(/\/[^/]+$/,"")||"";elide:Text.ElideMiddle
    }
}
