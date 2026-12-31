import QtQuick

ListView {
    required property var entries
    clip:true
    boundsBehavior:Flickable.StopAtBounds
    reuseItems:true

    // Keep the viewport's delegates when switching between the same tracks.
    // If another view filters or replaces the rows, release the hidden model.
    onEntriesChanged: model=visible?entries:null
    onVisibleChanged: if(visible && !model)model=entries
}
