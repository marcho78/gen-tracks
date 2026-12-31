pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Flickable {
    id:view
    required property var desk
    objectName:"voiceCast"
    readonly property bool compact:width<ui.px(855)
    readonly property bool dense:height<ui.px(510)
    clip:true
    boundsBehavior:Flickable.StopAtBounds
    contentHeight:body.implicitHeight+ui.px(2)
    flickableDirection:Flickable.VerticalFlick
    ScrollBar.vertical:ScrollBar{}
    function name(id){
        const prefix=id[2]==="_"?id.slice(0,2):""
        const label=({"af":"US","am":"US","bf":"UK","bm":"UK","ef":"ES","em":"ES","ff":"FR","if":"IT","im":"IT","pf":"BR","pm":"BR"})[prefix]
        const words=(label?id.slice(3):id).split("_").join(" ")
        return words.charAt(0).toUpperCase()+words.slice(1)+(label?"  ·  "+label:"")
    }
    ColumnLayout{
        id:body
        width:view.width-(view.contentHeight>view.height?ui.px(12):0)
        spacing:ui.px(view.dense?10:16)
        RowLayout {
            Layout.fillWidth:true
            Txt {
                Layout.fillWidth:true;font.pixelSize:ui.px(19);font.weight:Font.DemiBold
                text:qsTr("Cast your hosts")
            }
            Pick{
                objectName:"voiceCount"
                items:[1,2,3].map(n=>({key:n,label:qsTr("%Ln hosts","",n)}))
                value:view.desk.speakers.length;onSelected:n=>view.desk.count(n)
            }
            Flip{
                objectName:"voiceCPU";text:qsTr("CPU only")
                on:view.desk.project.cpu
                onToggledTo:b=>view.desk.update({cpu:b})
            }
        }
        Field{
            id:sample
            Layout.fillWidth:true;objectName:"voiceSample"
            placeholderText:qsTr("Enter a custom preview line")
            maximumLength:320;symbol:"text"
            text:qsTr("Welcome back. You’re listening to the evening show, live from the city.")
        }
        Repeater{
            model:view.desk.speakers.length
            delegate:Rectangle{
                id:card
                required property int index
                readonly property var host:view.desk.speakers[index]||{}
                readonly property color tint:view.desk.colorFor(index)
                readonly property var engine:view.desk.engine(host.engine)
                readonly property string source:"host"+index
                readonly property bool playing:view.desk.previewing===source
                Layout.fillWidth:true
                implicitHeight:controls.implicitHeight+ui.px(view.dense?22:32)
                radius:ui.panel
                color:ui.raised;border.color:ui.line
                RowLayout{
                    id:controls
                    anchors.left:parent.left;anchors.right:parent.right;anchors.verticalCenter:parent.verticalCenter
                    anchors.margins:ui.px(16)
                    spacing:ui.px(view.compact?9:15)
                    Rectangle {
                        implicitWidth:ui.px(view.compact?39:50);implicitHeight:width;radius:width/2
                        color:ui.alpha(card.tint,.14);border.color:ui.alpha(card.tint,.26)
                        Txt{anchors.centerIn:parent;font.pixelSize:ui.px(19);font.bold:true;color:card.tint;text:card.host.name?.slice(0,1).toUpperCase()||String(card.index+1)}
                    }
                    GridLayout{
                        Layout.fillWidth:true
                        columns:view.compact?2:4
                        // The speed control shares the second column with the engine.
                        // Its fixed width must not squeeze the name and voice to zero.
                        uniformCellWidths:view.compact
                        columnSpacing:ui.px(10);rowSpacing:ui.px(8)
                        ColumnLayout {
                            Layout.fillWidth:true;Layout.preferredWidth:1.25
                            spacing:ui.px(5)
                            Tagline {text:qsTr("Host %1").arg(card.index+1);color:card.tint}
                            Field{
                                objectName:"hostName"+card.index
                                Layout.fillWidth:true;implicitHeight:ui.px(37)
                                maximumLength:48;text:card.host.name||"";placeholderText:qsTr("Name")
                                onTextEdited:view.desk.setHost(card.index,{name:text.split(":").join("")})
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth:true;Layout.preferredWidth:1.55
                            spacing:ui.px(5)
                            Tagline {text:qsTr("Speech engine")}
                            Pick {
                                objectName:"hostEngine"+card.index
                                Layout.fillWidth:true;implicitHeight:ui.px(37);menuWidth:ui.px(250);pad:9
                                items:view.desk.enginesList.map(e=>({key:e.id,label:e.id==="qwen"?"Qwen3-TTS":e.name}))
                                value:card.host.engine
                                onSelected:key=>{
                                    const engine=view.desk.engine(key)
                                    if(!engine)return
                                    view.desk.setHost(card.index,{engine:key,voice:engine.voices[card.index%engine.voices.length]})
                                    if(!engine.ready)view.desk.engines()
                                }
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth:true;Layout.preferredWidth:1.3
                            spacing:ui.px(5)
                            Tagline{text:qsTr("Voice")}
                            Pick {
                                objectName:"hostVoice"+card.index
                                Layout.fillWidth:true;implicitHeight:ui.px(37);menuWidth:ui.px(231);pad:9
                                items:(card.engine?.voices||[]).map(id=>({key:id,label:view.name(id)}))
                                value:card.host.voice
                                onSelected:key=>view.desk.setHost(card.index,{voice:key})
                            }
                        }
                        ColumnLayout{
                            Layout.fillWidth:view.compact
                            spacing:ui.px(5)
                            Tagline{text:qsTr("Speed") + "  ×"}
                            StepBox {
                                objectName:"hostSpeed"+card.index
                                Layout.fillWidth:view.compact
                                label:qsTr("Speed");value:Math.round((card.host.speed||1)*100);decimals:2;step:5;low:75;high:135
                                onEdited:n=>view.desk.setHost(card.index,{speed:n/100})
                            }
                        }
                    }
                    Btn {
                        objectName:"previewHost"+card.index
                        symbol:!card.engine?.ready?"download":card.playing?"square":"play"
                        hint:backend.broadcast.active?qsTr("End the broadcast before previewing"):!card.engine?.ready?qsTr("Set up"):card.playing?qsTr("Stop"):qsTr("Preview")
                        text:!view.compact&&view.width>ui.px(995)?hint:""
                        kind:"outline";ink:card.tint;solid:true
                        enabled:!backend.broadcast.active&&!!sample.text.trim()
                        onClicked:if(!card.engine?.ready)view.desk.engines();else view.desk.sample(card.host,sample.text,card.source)
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth:true
            Txt{
                Layout.fillWidth:true;wrapMode:Text.Wrap;elide:Text.ElideNone;color:ui.muted;font.pixelSize:ui.sm
                text:qsTr("All three engines run on CPU. Qwen and Chatterbox can also use NVIDIA CUDA. Each engine exits as soon as its lines are ready.")
            }
            Btn{
                objectName:"voicesNext";kind:"primary";symbol:"arrow-right"
                text:view.desk.parts.length?qsTr("Show order"):qsTr("Write script")
                onClicked:view.desk.step=view.desk.parts.length?2:0
            }
        }
    }
}
