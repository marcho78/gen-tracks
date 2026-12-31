pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id:panel
    required property var desk
    readonly property var feed:desk.feed
    readonly property var air:desk.air
    readonly property bool area:feed.mode==="area"
    readonly property bool party:feed.mode==="party"
    readonly property bool radio:feed.mode==="radio"
    readonly property bool film:desk.videoFile
    property bool awaitingArea:false
    spacing:ui.px(14)

    function requestScreen(anchor){
        function begin(index) {
            panel.awaitingArea=panel.area
            panel.feed.share(index)
        }
        if(feed.monitors.length>1)
            options.show(anchor,Array.from(feed.monitors,(n,i)=>({key:i,label:n,icon:"monitor"})),begin,ui.px(240))
        else begin(-1)
    }

    Connections {
        target:panel.feed
        function onChanged(){
            if(!panel.feed.sharing)panel.awaitingArea=false
            else if(panel.awaitingArea&&panel.area&&panel.feed.hasScreen){
                panel.awaitingArea=false
                Qt.callLater(()=>{if(panel.feed.hasScreen&&panel.area)region.select()})
            }
        }
    }
    BroadcastArea { id:region;feed:panel.feed }
    Rectangle {
        id:preview
        objectName:"broadcastPreview"
        // Only the monitor is resized. Keep the source picker and the active
        // sharing or video controls above the player, even in two columns.
        readonly property real controlsHeight:panel.desk.desktop?sharingControls.implicitHeight:
            videoControls.visible?videoControls.implicitHeight:0
        readonly property real availableHeight:Math.max(1,panel.desk.height-tools.implicitHeight-panel.spacing-ui.px(8)
            -(controlsHeight>0?controlsHeight+panel.spacing:0))
        readonly property real fitWidth:Math.min(panel.width,availableHeight*16/9)
        // A shared desktop, region or MP4 must show the full program frame.
        readonly property bool zoomable:panel.feed.ready&&(panel.party||panel.radio||panel.feed.mode==="cover")
        property int zoom:100
        onZoomableChanged:if(!zoomable)zoom=100
        Layout.fillWidth:true
        Layout.alignment:Qt.AlignHCenter
        Layout.maximumWidth:Math.floor(fitWidth*Math.min(1,zoom/100))
        Layout.preferredHeight:Math.round(width*9/16)
        color:"#090a11"
        clip:zoom>100
        Item {
            id:picture
            objectName:"broadcastPicture"
            visible:panel.feed.ready
            width:Math.round(preview.width*Math.max(1,preview.zoom/100))
            height:Math.round(preview.height*Math.max(1,preview.zoom/100))
            onWidthChanged:x=Math.round((preview.width-width)/2)
            onHeightChanged:y=Math.round((preview.height-height)/2)
            Component.onCompleted:panel.feed.display(this,false)
        }
        DragHandler {
            target:picture
            enabled:preview.zoom>100
            xAxis.minimum:preview.width-picture.width
            xAxis.maximum:0
            yAxis.minimum:preview.height-picture.height
            yAxis.maximum:0
            cursorShape:Qt.ClosedHandCursor
        }
        HoverHandler {enabled:preview.zoom>100;cursorShape:Qt.OpenHandCursor}
        ColumnLayout {
            anchors.centerIn:parent
            width:parent.width*.86
            visible:!panel.feed.ready
            spacing:ui.px(11)
            Glyph {
                Layout.alignment:Qt.AlignHCenter
                name:panel.feed.error?"circle-alert":panel.film?"video":panel.area?"area":"monitor"
                edge:ui.px(36);tint:"#c2c7db"
            }
            Txt {
                Layout.fillWidth:true;wrapMode:Text.Wrap
                horizontalAlignment:Text.AlignHCenter
                color:"#e7e9f7";font.weight:Font.DemiBold
                text:panel.feed.error||(panel.film?(panel.desk.movie.loading?qsTr("Loading video…"):qsTr("Drop an MP4 here or choose a file.")):
                    panel.feed.selecting?qsTr("Waiting for a screen…"):panel.area?
                    qsTr("Choose a display, then draw a rectangle."):panel.desk.desktop?qsTr("Choose a screen to preview it here."):qsTr("Preparing preview…"))
            }
            Btn {
                visible:panel.film&&!panel.desk.movie.loading
                objectName:"broadcastAddVideo"
                Layout.alignment:Qt.AlignHCenter
                text:qsTr("Choose video")
                symbol:"plus";kind:"primary"
                onClicked:backend.pickStationVideo()
            }
            Btn {
                visible:panel.desk.desktop&&!panel.air.active
                objectName:"broadcastShare"
                Layout.alignment:Qt.AlignHCenter
                text:panel.feed.selecting?qsTr("Cancel"):panel.feed.hasScreen?qsTr("Draw area"):qsTr("Choose screen")
                kind:"primary"
                onClicked:if(panel.feed.selecting)panel.feed.release();else if(panel.feed.hasScreen)region.select();else panel.requestScreen(this)
            }
        }
        Rectangle {anchors.fill:parent;color:"transparent";border.color:ui.alpha("#ffffff",.14)}
    }

    GridLayout {
        id:tools
        Layout.fillWidth:true
        columns:panel.width>=ui.px(500)+zoomTools.implicitWidth?2:1
        rowSpacing:ui.px(6);columnSpacing:ui.px(12)
        Rectangle {
            Layout.fillWidth:true
            id:modes
            implicitHeight:ui.px(47)
            radius:ui.radius;color:ui.raised
            border.color:ui.line
            RowLayout {
                anchors.fill:parent;anchors.margins:ui.px(4)
                spacing:2
                Repeater {
                    model:panel.desk.sources
                    delegate:Btn {
                        required property var modelData
                        readonly property bool capture:modelData.key==="screen"||modelData.key==="area"
                        objectName:"broadcastSource"+modelData.key
                        Layout.fillWidth:true
                        Layout.preferredWidth:modelData.key==="party"?1.35:1
                        Layout.fillHeight:true
                        enabled:!panel.air.active||(!capture&&!panel.desk.desktop&&panel.air.video)
                        active:panel.feed.mode===modelData.key
                        pad:ui.px(5);textSize:ui.px(13)
                        symbol:modes.width>=ui.px(585)||modes.width<ui.px(466)?modelData.icon:""
                        text:modes.width<ui.px(466)?"":modelData.label
                        hint:modelData.label
                        onClicked:{
                            if(panel.air.active&&modelData.key==="video"&&!panel.desk.movie.loaded)
                                backend.pickStationVideo()
                            else panel.feed.choose(modelData.key)
                        }
                    }
                }
            }
        }
        RowLayout {
            id:zoomTools
            visible:preview.zoomable
            Layout.alignment:Qt.AlignHCenter
            spacing:ui.px(2)
            Btn {
                objectName:"broadcastZoomOut";symbol:"minus";hint:qsTr("Zoom out")
                enabled:preview.zoom>50
                onClicked:preview.zoom-=25
            }
            Txt {
                Layout.preferredWidth:ui.px(44)
                horizontalAlignment:Text.AlignHCenter
                text:preview.zoom+"%";font.pixelSize:ui.px(13)
            }
            Btn {
                objectName:"broadcastZoomIn";symbol:"plus";hint:qsTr("Zoom in")
                enabled:preview.zoom<200
                onClicked:preview.zoom+=25
            }
            Btn {
                objectName:"broadcastFit";text:qsTr("Fit")
                hint:qsTr("Fit preview to window");Accessible.name:hint
                kind:"outline";active:preview.zoom===100
                onClicked:preview.zoom=100
            }
        }
    }

    // Keep Stop sharing above the soundboard even when all pads are open.
    ColumnLayout {
        visible:panel.desk.desktop
        Layout.fillWidth:true;spacing:ui.px(9)
        RowLayout {
            id:sharingControls
            objectName:"broadcastSharingControls"
            Layout.fillWidth:true
            Txt {
                Layout.fillWidth:true
                text:panel.area?qsTr("Selected area"):qsTr("Screen sharing")
                font.weight:Font.Bold;font.pixelSize:ui.px(17)
            }
            Btn {
                visible:panel.area&&panel.feed.ready&&!panel.air.active
                symbol:"area";kind:"outline";text:qsTr("Redraw")
                onClicked:region.select()
            }
            Btn {
                objectName:"broadcastRelease"
                visible:panel.feed.sharing
                symbol:"square";text:qsTr("Stop sharing");kind:"danger"
                onClicked:panel.feed.release()
            }
        }
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap
            text:qsTr("Choose desktop sound in Inputs. Move this window outside the shared area to avoid a repeating image.")
            color:ui.soft
        }
    }
    BroadcastVideo {
        id:videoControls
        desk:panel.desk
        visible:panel.film&&panel.desk.movie.loaded
    }
    VoicePads {}
    RowLayout {
        Layout.fillWidth:true
        visible:!panel.desk.desktop&&!panel.film
        Layout.topMargin:ui.px(1)
        Txt {
            Layout.fillWidth:true
            text:panel.party?qsTr("Visual effects"):panel.radio?qsTr("Radio themes"):qsTr("Cover image")
            font.weight:Font.Bold;font.pixelSize:ui.px(17)
        }
        Flip {
            objectName:"broadcastTitles"
            visible:!panel.radio
            text:qsTr("Show titles")
            on:panel.desk.titles
            onToggledTo:value=>panel.desk.titles=value
        }
    }
    GridLayout {
        Layout.fillWidth:true
        visible:panel.party
        columns:width<ui.px(366)?2:width<ui.px(492)?3:width<ui.px(736)?4:6
        columnSpacing:ui.px(10);rowSpacing:ui.px(10)
        Repeater {
            model:panel.party&&panel.desk.viewing?listening.scenes:[]
            delegate:AbstractButton {
                id:tile
                required property var modelData
                readonly property bool current:panel.desk.effect===modelData.id
                objectName:"broadcastEffect"+modelData.id
                Layout.fillWidth:true;Layout.preferredWidth:1
                Layout.preferredHeight:Math.round(width*9/16)
                focusPolicy:Qt.StrongFocus
                hoverEnabled:true
                Accessible.role:Accessible.RadioButton
                Accessible.checked:current
                Accessible.name:modelData.name
                Accessible.description:modelData.show?listening.showHint:""
                padding:0
                Keys.onReturnPressed:click()
                Keys.onEnterPressed:click()
                onClicked:panel.desk.effect=modelData.id
                HoverHandler {cursorShape:Qt.PointingHandCursor}
                contentItem:Item {
                    clip:true
                    Image {
                        anchors.fill:parent
                        source:"image://scene/"+tile.modelData.id
                        sourceSize.width:400
                        fillMode:Image.PreserveAspectCrop
                        smooth:true;mipmap:true;asynchronous:true
                        scale:tile.hovered?1.045:1
                        Behavior on scale{NumberAnimation{duration:ui.ms(160)}}
                    }
                    Rectangle {
                        anchors.fill:parent
                        gradient:Gradient {
                            GradientStop{position:.38;color:"#0003050a"}
                            GradientStop{position:1;color:"#dd03050a"}
                        }
                        border.width:tile.current||tile.visualFocus?2:1
                        border.color:tile.current||tile.visualFocus?ui.accent:tile.hovered?"#bcffffff":"#38ffffff"
                    }
                    Txt {
                        anchors.left:parent.left;anchors.right:parent.right
                        anchors.bottom:parent.bottom;anchors.margins:ui.px(9)
                        text:tile.modelData.name;color:"#ffffff";font.weight:Font.DemiBold
                        font.pixelSize:ui.px(13)
                        fontSizeMode:Text.HorizontalFit;minimumPixelSize:ui.px(10)
                    }
                    Glyph {
                        visible:!!tile.modelData.show
                        anchors.top:parent.top;anchors.left:parent.left;anchors.margins:ui.px(8)
                        name:"sparkles";edge:ui.px(16);tint:"#ffffff"
                    }
                    Rectangle {
                        visible:tile.current
                        anchors.top:parent.top;anchors.right:parent.right;anchors.margins:ui.px(8)
                        width:ui.px(19);height:width;radius:width/2;color:ui.accent
                        Glyph { anchors.centerIn:parent;name:"check";edge:ui.px(14);tint:ui.accentText }
                    }
                }
            }
        }
    }
    Txt {
        Layout.fillWidth:true
        visible:panel.party&&!!panel.desk.scene.show
        text:listening.showHint
        font.pixelSize:ui.sm;wrapMode:Text.Wrap
    }
    Loader {
        Layout.fillWidth:true
        Layout.preferredHeight:Math.min(ui.px(562),width*.66+ui.px(87))
        visible:panel.radio
        active:visible
        sourceComponent:DeckGallery {
            compact:true;selected:panel.desk.skin
            tilePrefix:"broadcastSkin"
            desk:panel.desk
            onChosen:skin=>panel.desk.skin=skin
        }
    }
    ColumnLayout {
        visible:!panel.desk.desktop&&!panel.film
        Layout.fillWidth:true;spacing:ui.px(8)
        RowLayout {
            Layout.fillWidth:true
            Btn {
                objectName:"broadcastCover"
                symbol:"image";kind:"outline"
                text:panel.desk.hasCover?qsTr("Replace image"):qsTr("Add image")
                onClicked:backend.pickStationCover()
            }
            Btn {
                visible:panel.desk.hasCover
                symbol:"x";hint:qsTr("Remove image")
                onClicked:panel.feed.chooseCover("")
            }
            Item{Layout.fillWidth:true}
            Flip {
                visible:panel.feed.mode==="cover"
                text:qsTr("Fill frame")
                on:panel.desk.fillCover
                onToggledTo:value=>panel.desk.fillCover=value
            }
        }
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap
            font.pixelSize:ui.sm;color:ui.muted
            text:panel.feed.mode==="cover"?qsTr("Drop an image here or use the current track’s artwork."):
                qsTr("Add a station image to the overlay. Track artwork stays unchanged.")
        }
    }
}
