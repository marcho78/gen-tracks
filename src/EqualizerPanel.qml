pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id:panel
    property bool compact:false
    readonly property string prefix:compact?"miniEq":"eq"
    readonly property int size:ui.px(compact?11:13)
    readonly property int button:ui.px(compact?28:36)
    readonly property var values:visible&&win.motion&&player.playing?backend.spectrum.bands:[]
    readonly property var labels:[qsTr("Preamp"),"31","63","125","250","500","1k","2k","4k","8k","16k"]
    readonly property int selected:listening.curves.findIndex(c=>c.id===listening.preset)
    spacing:ui.px(compact?5:13)
    function step(delta){
        const presets=listening.curves
        listening.select(presets[(selected+delta+presets.length)%presets.length].id)
    }
    RowLayout {
        Layout.fillWidth:true
        spacing:ui.px(panel.compact?3:8)
        Flip {
            objectName:panel.prefix+"Switch"
            Accessible.name:qsTr("Equalizer")
            text:listening.enabled?qsTr("On"):qsTr("Off")
            on:listening.enabled
            onToggledTo:listening.toggle()
        }
        Item{Layout.fillWidth:true}
        Btn {
            objectName:panel.prefix+"Prev"
            hint:qsTr("Previous preset");symbol:win.rtl?"chevron-right":"chevron-left"
            implicitHeight:panel.button;onClicked:panel.step(-1)
        }
        Btn {
            objectName:panel.prefix+"Preset"
            Layout.fillWidth:true
            Layout.preferredWidth:ui.px(panel.compact?124:172)
            Layout.maximumWidth:Layout.preferredWidth
            text:listening.curve.name;hint:text
            textSize:panel.compact?ui.sm:ui.body
            implicitHeight:panel.button;kind:"outline";pad:6
            arrow:!panel.compact
            onClicked:{
                if(panel.compact){panel.step(1);return}
                const choices=listening.curves.map(c=>({key:c.id,label:c.name,selected:c.id===listening.preset}))
                options.show(this,choices,key=>listening.select(key),ui.px(208))
            }
        }
        Btn {
            objectName:panel.prefix+"Next"
            hint:qsTr("Next preset");symbol:win.rtl?"chevron-left":"chevron-right"
            implicitHeight:panel.button;onClicked:panel.step(1)
        }
        Item{Layout.fillWidth:true}
        Btn {
            objectName:panel.prefix+"Reset"
            implicitHeight:panel.button;symbol:"rotate-ccw"
            hint:qsTr("Reset");text:panel.compact?"":hint
            onClicked:listening.select("flat")
        }
    }
    Rectangle {
        Layout.fillWidth:true
        implicitHeight:ui.px(panel.compact?148:248)
        color:ui.base;radius:ui.radius
        LayoutMirroring.enabled:false
        LayoutMirroring.childrenInherit:true
        RowLayout {
            anchors.fill:parent
            anchors.margins:ui.px(panel.compact?4:12)
            spacing:0
            Repeater {
                model:panel.labels
                delegate:ColumnLayout {
                    id:band
                    required property string modelData
                    required property int index
                    readonly property int value:index===0?listening.curve.trim:listening.curve.db[index-1]
                    readonly property string db:(value>0?"+":"")+Number(value).toLocaleString(Qt.locale(),"f",0)
                    readonly property color tint:listening.enabled?(index===0?ui.orange:ui.active):ui.muted
                    Layout.fillHeight:true;Layout.fillWidth:true
                    Layout.preferredWidth:index===0?1.42:1
                    spacing:ui.px(panel.compact?1:6)
                    Txt {
                        Layout.fillWidth:true
                        text:band.db;color:band.value?band.tint:ui.muted
                        horizontalAlignment:Text.AlignHCenter
                        font.weight:Font.DemiBold;font.pixelSize:panel.size
                    }
                    Slider {
                        id:control
                        objectName:panel.prefix+"Band"+band.index
                        Layout.fillHeight:true;Layout.fillWidth:true
                        orientation:Qt.Vertical
                        from:-12;to:12;stepSize:1;snapMode:Slider.SnapAlways
                        padding:0;topPadding:ui.px(7);bottomPadding:topPadding
                        value:band.value
                        focusPolicy:Qt.StrongFocus
                        wheelEnabled:true
                        Accessible.name:band.index?band.modelData+" Hz":band.modelData
                        Accessible.description:band.db+" dB"
                        onMoved:listening.adjust(band.index-1,value)
                        Keys.onPressed:e=>{
                            if(e.key===Qt.Key_0||e.key===Qt.Key_Delete){
                                listening.adjust(band.index-1,0)
                                e.accepted=true
                            }
                        }
                        TapHandler {
                            // Let Slider finish processing the release before
                            // replacing the clicked value with neutral gain.
                            onDoubleTapped:Qt.callLater(listening.adjust,band.index-1,0)
                        }
                        HoverHandler {cursorShape:Qt.SizeVerCursor}
                        background:Item {
                            id:rail
                            y:control.topPadding
                            height:control.availableHeight
                            width:control.width
                            Rectangle{
                                visible:band.index===0
                                anchors.right:parent.right;width:1;height:parent.height;color:ui.line
                            }
                            Repeater {
                                model:5
                                delegate:Rectangle {
                                    required property int index
                                    width:rail.width-2;x:1;height:1
                                    y:Math.round(rail.height*index/4)
                                    color:index===2?ui.border:ui.line
                                }
                            }
                            Rectangle {
                                anchors.horizontalCenter:parent.horizontalCenter
                                anchors.bottom:parent.bottom
                                visible:band.index>0
                                width:parent.width*.68
                                radius:Math.min(ui.radius,3)
                                height:(panel.values[band.index-1]||0)*parent.height
                                gradient:Gradient{
                                    GradientStop{position:0;color:ui.alpha(band.tint,.29)}
                                    GradientStop{position:1;color:ui.alpha(band.tint,.055)}
                                }
                                Behavior on height{NumberAnimation{duration:ui.ms(108);easing.type:Easing.OutCubic}}
                            }
                            Rectangle{
                                anchors.horizontalCenter:parent.horizontalCenter
                                height:parent.height;width:ui.px(4);radius:2
                                color:ui.border
                                Rectangle{
                                    width:parent.width;radius:2
                                    height:Math.abs(control.visualPosition-.5)*parent.height
                                    y:Math.min(control.visualPosition,.5)*parent.height
                                    color:band.tint
                                }
                            }
                        }
                        handle:Rectangle {
                            x:(control.width-width)/2
                            y:control.topPadding+control.visualPosition*control.availableHeight-height/2
                            implicitHeight:ui.px(panel.compact?10:14);implicitWidth:ui.px(panel.compact?19:26)
                            radius:Math.min(ui.radius,4)
                            color:control.pressed||control.hovered||band.value?band.tint:ui.soft
                            border.color:control.visualFocus?ui.ink:ui.alpha(ui.base,.22)
                            border.width:control.visualFocus?2:1
                            Rectangle{anchors.centerIn:parent;width:parent.width*.55;height:1;color:ui.base}
                        }
                    }
                    Txt{
                        Layout.fillWidth:true;horizontalAlignment:Text.AlignHCenter
                        text:band.modelData;color:ui.soft
                        font.pixelSize:band.index?panel.size:panel.size-1
                        font.weight:Font.Medium
                    }
                }
            }
        }
    }
}
