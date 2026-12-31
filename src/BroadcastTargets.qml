pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id:panel
    required property var desk
    readonly property var air:desk.air
    readonly property int inset:ui.px(win.compactHeight?12:16)
    property bool expanded:false
    readonly property bool connectionProblem:desk.channels.some(c=>c.state==="failed"||c.state==="reconnecting")
    onConnectionProblemChanged:if(connectionProblem)expanded=true
    spacing:ui.px(win.compactHeight?10:15)

    function sent(n) {
        if(n<1000000)return qsTr("%1 KB").arg(Math.ceil(n/1000).toLocaleString(Qt.locale(),"f",0))
        if(n<1000000000)return qsTr("%1 MB").arg(Number(n/1000000).toLocaleString(Qt.locale(),"f",1))
        return ui.modelSize(n)
    }

    component Card:Rectangle {
        default property alias rows:body.data
        Layout.fillWidth:true
        implicitHeight:body.implicitHeight+2*panel.inset
        color:ui.raised;border.color:ui.line;radius:ui.panel
        ColumnLayout {
            id:body
            anchors.fill:parent;anchors.margins:panel.inset
            spacing:ui.px(win.compactHeight?8:11)
        }
    }
    component Heading:Txt {
        Layout.fillWidth:true
        font.pixelSize:ui.px(17)
        font.weight:Font.Bold
    }
    Card {
        BroadcastMixer { desk:panel.desk;Layout.fillWidth:true }
    }
    Card {
        RowLayout {
            Layout.fillWidth:true
            spacing:ui.px(7)
            Btn {
                objectName:"broadcastDestinations"
                symbol:panel.expanded?"chevron-down":win.rtl?"chevron-left":"chevron-right"
                text:qsTr("Destinations");textSize:ui.px(16)
                pad:ui.px(2);ink:ui.ink
                implicitHeight:ui.px(26);iconSize:ui.px(15)
                hint:qsTr("Show or hide streaming destinations")
                onClicked:panel.expanded=!panel.expanded
            }
            Txt {
                Layout.fillWidth:true
                visible:!panel.expanded
                horizontalAlignment:Text.AlignRight
                text:(panel.desk.enabledChannels.length?panel.desk.enabledChannels:panel.desk.channels)
                    .map(c=>panel.desk.serviceName(c.service)).join(" · ")
                color:panel.connectionProblem?ui.orange:panel.air.active?ui.green:ui.soft;font.pixelSize:ui.sm
                TapHandler {onTapped:panel.expanded=true}
                HoverHandler {cursorShape:Qt.PointingHandCursor}
            }
            Item {visible:panel.expanded;Layout.fillWidth:true}
            Btn {
                visible:!panel.expanded&&!panel.desk.enabledChannels.length&&panel.width>=ui.px(370)
                text:qsTr("Set up");kind:"outline";pad:ui.px(8)
                textSize:ui.sm;implicitHeight:ui.px(26)
                onClicked:panel.expanded=true
            }
            Tagline {
                visible:panel.expanded||panel.air.active
                color:panel.desk.enabledChannels.length?ui.active:ui.muted
                text:panel.air.active?panel.air.liveCount+" / "+panel.desk.enabledChannels.length:
                     panel.desk.enabledChannels.length+" / 3"
            }
        }
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap
            color:ui.muted;font.pixelSize:ui.px(13)
            visible:panel.expanded
            text:panel.air.loading?qsTr("Checking keyring…"):panel.air.active?
                qsTr("Live indicates a connection to the server. Check your event for public visibility."):
                panel.desk.enabledChannels.length>1?qsTr("Simulcast to all selected services."):
                qsTr("Select one service or stream to several at once.")
        }
        Repeater {
            model:panel.desk.channels
            delegate:ColumnLayout {
                id:row
                visible:panel.expanded
                required property var modelData
                readonly property var channel:modelData
                readonly property string service:channel.service
                readonly property string label:panel.desk.serviceName(service)
                readonly property bool busy:panel.air.loading||channel.busy
                readonly property bool streaming:panel.air.active&&channel.selected
                readonly property bool retryable:channel.state==="failed"||channel.state==="reconnecting"
                readonly property bool sending:channel.state==="live"
                readonly property string status:!channel.configured?
                    (service==="icecast"?qsTr("Audio only"):qsTr("Video + audio")):
                    sending?qsTr("Live")+"  ·  "+panel.sent(channel.bytes):
                    channel.state==="connecting"?qsTr("Connecting"):channel.state==="reconnecting"?qsTr("Retry %1/3").arg(channel.retries):
                    channel.state==="failed"?qsTr("Disconnected"):channel.selected?qsTr("Ready"):qsTr("Off")
                Layout.fillWidth:true
                spacing:ui.px(9)
                Divider {Layout.fillWidth:true}
                RowLayout {
                    Layout.fillWidth:true
                    spacing:ui.px(10)
                    Rectangle {
                        implicitWidth:ui.px(35);implicitHeight:width;radius:ui.px(10)
                        color:row.service==="icecast"?ui.alpha(ui.blue,.13):row.service==="youtube"?"#f71839":"#090a0d"
                        border.color:row.service==="x"?"#38ffffff":"transparent"
                        Glyph {
                            anchors.centerIn:parent
                            visible:row.service!=="x"
                            name:row.service==="icecast"?"radio":"play"
                            edge:ui.px(row.service==="icecast"?20:17)
                            solid:row.service==="youtube";tint:row.service==="icecast"?ui.blue:"white"
                        }
                        Txt {
                            anchors.centerIn:parent
                            visible:row.service==="x";text:"𝕏";color:"#ffffff"
                            font.pixelSize:ui.px(20);font.weight:Font.Medium
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth:true;spacing:ui.px(2)
                        Txt {
                            Layout.fillWidth:true;font.weight:Font.DemiBold
                            horizontalAlignment:Text.AlignLeft;text:row.label
                        }
                        Txt {
                            Layout.fillWidth:true
                            text:row.status;font.pixelSize:ui.sm
                            color:row.sending?ui.green:row.retryable?ui.orange:row.channel.selected?ui.active:ui.muted
                        }
                    }
                    Btn {
                        visible:!panel.air.active
                        objectName:"broadcastSetup"+row.service
                        text:row.channel.configured?"":qsTr("Set up")
                        symbol:row.channel.configured?"settings-2":""
                        kind:row.channel.configured?"plain":"outline"
                        hint:qsTr("Set up %1").arg(row.label)
                        enabled:!row.busy
                        textSize:ui.px(13)
                        implicitHeight:ui.px(32)
                        onClicked:panel.desk.setup(row.channel)
                    }
                    Flip {
                        visible:!panel.air.active&&row.channel.configured
                        objectName:"broadcastEnable"+row.service
                        Accessible.name:row.label
                        enabled:!row.busy
                        on:row.channel.selected
                        onToggledTo:value=>row.channel.selected=value
                    }
                    Btn {
                        visible:row.streaming&&row.retryable
                        symbol:"refresh-cw";hint:qsTr("Retry")
                        onClicked:row.channel.retry()
                    }
                    Btn {
                        visible:row.streaming
                        objectName:"broadcastStop"+row.service
                        symbol:"square";hint:qsTr("Stop %1").arg(row.label)
                        kind:"danger";implicitHeight:ui.px(32)
                        onClicked:row.channel.disconnectStream()
                    }
                }
                Txt {
                    Layout.fillWidth:true;wrapMode:Text.Wrap
                    visible:row.retryable&&!!text
                    text:row.channel.error
                    color:ui.orange;font.pixelSize:ui.sm
                }
            }
        }
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap
            color:ui.orange;font.pixelSize:ui.sm
            visible:!!text
            text:panel.air.error||(panel.desk.videoSound&&!panel.desk.sendsVideo?
                qsTr("Choose YouTube or X to stream this video."):
                !panel.desk.hasAudio&&panel.desk.enabledChannels.length?qsTr("Add to the broadcast queue or enable an audio input."):
                panel.desk.sendsVideo&&!panel.desk.feed.ready?qsTr("Set up a video source to go live."):"")
        }
        Txt {
            visible:panel.air.active&&panel.air.drops>0
            color:ui.orange;font.pixelSize:ui.sm
            text:qsTr("Dropped frames: %1").arg(panel.air.drops)
        }
    }
    Card {
        BroadcastQueueCard {}
    }
    Card {
        Heading {text:qsTr("Station name")}
        Field {
            Layout.fillWidth:true
            objectName:"broadcastName"
            symbol:"radio"
            maximumLength:80
            placeholderText:"Gen Tracks Radio"
            text:panel.desk.name
            enabled:!panel.air.active
            onTextEdited:panel.desk.name=text
        }
    }
}
