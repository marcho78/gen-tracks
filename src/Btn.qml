import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

AbstractButton {
    id: b
    property string symbol: ""
    property int iconSize: ui.px(17)
    property string kind: "plain"
    property bool active: false
    property bool solid: false
    property bool arrow: false
    property string hint: ""
    property int pad: text.length ? Math.min(13,ui.px(13)) : 0
    property int textSize: ui.body
    property color ink: kind === "primary" ? ui.accentText : kind === "danger" ? ui.danger : active ? ui.active : (hovered || kind === "subtle" || kind === "outline") ? ui.ink : ui.soft
    property color iconColor: ink
    property color fill: kind === "primary" ? ui.accent : kind === "danger" ? ui.alpha(ui.danger,0.10) : active ? ui.selected : kind === "subtle" ? ui.raised : kind === "outline" ? ui.alpha(ui.ink,0.025) : "transparent"
    property bool outlined: kind === "outline"
    property int corners: ui.radius
    leftPadding: pad
    rightPadding: pad
    topPadding: 0
    bottomPadding: 0
    implicitWidth: Math.max(implicitHeight, inner.implicitWidth + 2 * pad)
    implicitHeight: ui.px(36)
    opacity: enabled ? 1 : 0.42
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    Accessible.name: text || hint
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()
    ToolTip.visible: hovered && !!hint && !options.visible
    ToolTip.delay: 540
    ToolTip.text: hint
    HoverHandler { cursorShape: Qt.PointingHandCursor }
    background: Rectangle {
        radius: b.corners
        color: b.down ? Qt.tint(b.fill,ui.down) : b.hovered ? Qt.tint(b.fill, b.kind === "primary" ? "#1dffffff" : ui.hover) : b.fill
        border.width: b.visualFocus ? 2 : b.outlined ? 1 : 0
        border.color: b.visualFocus ? ui.active : ui.border
        Behavior on color { ColorAnimation { duration: ui.ms(100) } }
    }
    contentItem: Item {
        RowLayout {
            id: inner
            anchors.centerIn: parent
            width: Math.min(parent.width, implicitWidth)
            spacing: ui.px(8)
            Glyph {
                visible: !!b.symbol
                name: b.symbol
                edge: b.iconSize
                solid: b.solid
                tint: b.iconColor
            }
            Txt {
                visible: !!b.text
                text: b.text
                color: b.ink
                font.pixelSize: b.textSize
                font.weight: b.kind === "primary" ? Font.Bold : Font.DemiBold
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
            }
            Glyph { name: b.arrow ? "chevron-down" : ""; edge: ui.px(14); visible: b.arrow; tint: b.ink; opacity: 0.75 }
        }
    }
}
