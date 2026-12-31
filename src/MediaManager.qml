pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: manager
    readonly property Design ui: Design { followZoom: manager.visible }
    readonly property alias trackView:table.trackView
    objectName:"mediaManager"
    spacing:0
    property string scope:"active"
    property string source:""
    property string mediaKind:""
    readonly property var kinds:[
        {key:"music",label:qsTr("Music"),icon:"music"},
        {key:"speech",label:qsTr("Speech"),icon:"mic"},
        {key:"show",label:qsTr("Shows"),icon:"radio"}
    ]
    property int listId:0
    property bool issuesOnly:false
    property bool checkedFiles:false
    property bool checking:false
    property var issues:({})
    property var locating:[]
    property string sortBy:"added"
    property bool descending:true
    readonly property bool compact:width<ui.px(877)
    readonly property bool small:width<ui.px(715)
    readonly property var selected:collection.chosen
    readonly property bool hasSelection:selected.length>0
    readonly property bool trashed:scope==="trash"
    readonly property var selectedTrack:selected.length===1?win.findTrack(selected[0]):null
    readonly property var missing:selected.filter(id=>issues[id]==="missing")
    readonly property var names:{
        const map={}
        if(win.page==="media")for(const p of win.manualPlaylists){
            for(const id of p.members)map[id]=map[id]?map[id]+", "+p.name:p.name
        }
        return map
    }
    readonly property var formats:win.page==="media"?[...new Set(win.tracks.map(t=>t.format).filter(Boolean))].sort():[]
    readonly property var genres:win.page==="media"?[...new Set(win.tracks.map(t=>t.meta.genre).filter(Boolean))].sort():[]
    property string format:""
    // Evaluate the filters in the collection's binding. Switching pages
    // must not publish an intermediate empty model before the filters run.
    function filtered(){
        const list=win.manualPlaylists.find(p=>p.id===listId)
        const members=list?new Set(list.members):null
        return win.tracks.filter(t=>{
            if(scope==="trash"?!t.meta.trashed:t.meta.trashed||((scope==="archive")!==(t.meta.review==="archive")))return false
            if(listId===-1&&names[t.id])return false
            if(listId>0&&!members?.has(t.id))return false
            if(issuesOnly&&!issues[t.id])return false
            if(format&&format!==t.format)return false
            if(mediaKind&&mediaKind!==(t.meta.kind||"music"))return false
            if(source==="import")return t.source==="import"||t.source==="discovered"
            if(source==="edit")return t.source==="edit"||t.source==="stem"
            return !source||t.source===source
        })
    }
    readonly property var summary:{
        let bytes=0, length=0
        if(win.page==="media"){
            const rows=hasSelection?selected.map(id=>win.trackMap[id]):collection.rows
            for(const t of rows)if(t){bytes+=t.bytes||0;length+=t.duration||0}
        }
        return ui.time(length)+"    ·    "+size(bytes)
    }
    function size(n){
        const power=n<1e6?0:n<1e9?1:2
        const value=Number(n/[1000,1e6,1e9][power]).toLocaleString(Qt.locale(),"f",power===0?0:power===1?1:2)
        return [qsTr("%1 KB"),qsTr("%1 MB"),qsTr("%1 GB")][power].arg(value)
    }
    function reset(){
        scope="active"
        source=""
        mediaKind=""
        listId=0
        format=""
        issuesOnly=false
        descending=true
        sortBy="added"
        table.reset()
    }
    function sort(key){
        descending=sortBy===key?!descending:["added","duration","bytes"].includes(key)
        sortBy=key
        table.reset()
    }
    function sorted(items){
        const key=sortBy, direction=descending?-1:1
        if(key==="added"&&descending)return items
        const value=t=>key==="playlist"?(names[t.id]||""):key==="model"?ui.model(t.recipe.model):
            ["title","artist","genre","album"].includes(key)?t.meta[key]||"":t[key]??""
        return items.slice().sort((a,b)=>{
            const x=value(a),y=value(b)
            return direction*(typeof x==="number"?x-y:x.localeCompare(y))||a.id-b.id
        })
    }
    function choose(id,modifiers,checkbox=false){
        if(!win.findTrack(id))return
        if(checkbox||modifiers&(Qt.ShiftModifier|Qt.ControlModifier))
            collection.toggle(id,!!(modifiers&Qt.ShiftModifier))
        else {
            collection.choosing=true
            collection.marked=[id]
            collection.rangeAnchor=id
        }
        if(!collection.marked.length)collection.endSelection()
        win.selectedId=collection.marked.includes(id)?id:collection.marked[0]||0
    }
    function exportSelected(){
        if(trashed||!hasSelection)return
        if(selectedTrack)exportDialog.show(selectedTrack)
        else exportSet.show(selected)
    }
    function remove(){
        const ids=selected.slice()
        if(!ids.length)return
        if(trashed){
            win.ask(qsTr("Remove from library?"),
                qsTr("Remove %Ln tracks and their library edits? This cannot be undone. Audio files stay on disk.","",ids.length),
                qsTr("Remove"),()=>backend.request({op:"forget",ids:ids}))
        }else{
            win.ask(qsTr("Move to Trash?"),qsTr("Move %Ln tracks to Trash? Their audio files will stay on disk.","",ids.length),
                qsTr("Move to Trash"),()=>backend.request({op:"edit",ids:ids,fields:{trashed:true}}))
        }
    }
    function checkFiles(){
        if(checking)return
        checking=true
        backend.request({op:"checkMedia"})
    }
    function locate(){
        locating=missing.slice()
        backend.pickFolder("relink","")
    }
    function statusLabel(key){
        return ({"missing":qsTr("Missing file"),"changed":qsTr("File size changed"),"unavailable":qsTr("File unavailable")})[key]||""
    }
    function extras(anchor){
        const ids=selected.slice()
        const allLiked=ids.every(id=>win.findTrack(id)?.meta.favorite)
        const items=[
            {key:"broadcast",label:qsTr("Add to broadcast queue"),icon:"list-end",disabled:scope==="archive"},
            {key:"mark",label:qsTr("Set media type"),icon:"audio-lines",items:kinds},
            {key:"review",label:qsTr("Rate & review"),icon:"star"},
            {key:"favorite",label:allLiked?qsTr("Remove from favorites"):qsTr("Add to favorites"),icon:"heart"},
            {key:"album",label:qsTr("Create album"),icon:"disc-album"}]
        if(ids.some(id=>trackTitles.eligible(win.findTrack(id))))
            items.push({key:"titles",label:qsTr("Suggest titles"),icon:"wand-sparkles"})
        if(listId>0)items.push({key:"remove",label:qsTr("Remove from playlist"),icon:"minus"})
        if(ids.length===1)items.push({key:"file",label:qsTr("Show in folder"),icon:"folder-open"})
        if(ids.length>1)items.push({key:"compare",label:qsTr("Compare takes"),icon:"columns-2"})
        if(missing.length)items.unshift({key:"relink",label:qsTr("Relink missing files"),icon:"folder-input"})
        options.show(anchor,items,k=>{
            if(k==="broadcast")showQueue.append(ids.map(id=>({id:id})))
            if(kinds.some(s=>s.key===k))collection.editGroup({kind:k})
            if(k==="review")reviewDialog.show(ids)
            if(k==="titles")trackTitles.saved(ids)
            if(k==="favorite")collection.editGroup({favorite:!allLiked})
            if(k==="album")albumDialog.show(ids)
            if(k==="compare")compareDialog.show(ids)
            if(k==="file")backend.showFile(win.findTrack(ids[0]).path)
            if(k==="remove"){backend.request({op:"membership",list:listId,ids:ids,present:false});collection.endSelection()}
            if(k==="relink")locate()
        },ui.px(252),true)
    }
    Connections {
        target:backend
        function onLibraryChanged(){
            if(manager.listId>0&&!win.manualPlaylists.some(p=>p.id===manager.listId))manager.listId=0
            if(Object.keys(manager.issues).some(id=>!win.trackMap[id])){
                const kept={}
                for(const id of Object.keys(manager.issues))if(win.trackMap[id])kept[id]=manager.issues[id]
                manager.issues=kept
                if(!Object.keys(kept).length)manager.issuesOnly=false
            }
        }
        function onFailed(message){manager.checking=false}
        function onFolderSelected(kind,path){
            if(kind!=="relink"||!manager.locating.length)return
            const ids=manager.locating.slice()
            manager.locating=[]
            win.ask(qsTr("Relink missing files"),
                qsTr("Match %Ln missing files by name and audio details in this folder? No files will be moved.","",ids.length)+"\n\n"+path,
                qsTr("Relink"),()=>backend.request({op:"relinkMedia",ids:ids,folder:path}),false)
        }
        function onEventReceived(e){
            if(e.event==="mediaReport"){
                manager.checking=false
                manager.checkedFiles=true
                manager.issues=e.issues||{}
                if(!Object.keys(manager.issues).length){
                    manager.issuesOnly=false
                    win.notice(qsTr("All files found. Sizes match the library."))
                }
            }
            if(e.event==="relinked"){
                collection.endSelection()
                win.notice(qsTr("Relinked %Ln tracks","",e.count))
                manager.checkFiles()
            }
        }
    }
    Shortcut {sequence:"Delete";enabled:manager.visible&&manager.hasSelection&&win.freeKeys;onActivated:manager.remove()}
    RowLayout {
        Layout.fillWidth:true;spacing:ui.px(manager.compact?6:9)
        Layout.bottomMargin:ui.px(win.compactHeight?5:12)
        GridLayout {
            id:filters
            readonly property bool wrapped:manager.width<ui.px(810)
            Layout.fillWidth:true
            columns:wrapped?3:6
            uniformCellWidths:wrapped
            columnSpacing:ui.px(manager.compact?6:9)
            rowSpacing:ui.px(6)
            component Filter:Pick {
                Layout.fillWidth:true
                Layout.maximumWidth:filters.wrapped?Infinity:ui.px(manager.compact?142:197)
                Layout.minimumWidth:ui.px(60)
                implicitHeight:ui.barHeight(35);textSize:ui.px(13);menuWidth:ui.px(241)
                pad:ui.px(filters.wrapped?6:11)
                hint:text
            }
            Filter {
                objectName:"mediaScope"
                value:manager.scope
                items:[{key:"active",label:qsTr("Active"),icon:"library"},{key:"archive",label:qsTr("Archived"),icon:"archive"},{key:"trash",label:qsTr("Trash"),icon:"trash-2"}]
                onSelected:k=>{collection.endSelection();manager.scope=k}
            }
            Filter {
                objectName:"mediaKind"
                value:manager.mediaKind;active:!!value
                items:[{key:"",label:qsTr("All types")}].concat(manager.kinds)
                onSelected:k=>{collection.endSelection();manager.mediaKind=k}
            }
            Filter {
                objectName:"mediaPlaylist"
                value:manager.listId;active:!!manager.listId
                items:[{key:0,label:qsTr("All playlists")},{key:-1,label:qsTr("No playlist")}].concat(win.destinations.slice(1))
                onSelected:k=>manager.listId=k
            }
            Filter {
                objectName:"mediaSource"
                value:manager.source;active:!!value
                items:[{key:"",label:qsTr("All sources")},{key:"generated",label:qsTr("Generated")},
                    {key:"import",label:qsTr("Imported")},{key:"edit",label:qsTr("Edits & stems")},{key:"mix",label:qsTr("DJ sets")},
                    {key:"voice",label:qsTr("Synthesized voices")},{key:"podcast",label:qsTr("Podcast studio")}]
                onSelected:k=>manager.source=k
            }
            Filter {
                objectName:"mediaGenre"
                value:collection.genreFilter;active:!!value
                items:[{key:"",label:qsTr("All genres")}].concat(manager.genres.map(g=>({key:g,label:g})))
                onSelected:k=>collection.genreFilter=k
            }
            Filter {
                objectName:"mediaFormat"
                value:manager.format;active:!!value
                items:[{key:"",label:qsTr("All formats")}].concat(manager.formats.map(f=>({key:f,label:f})))
                onSelected:k=>manager.format=k
            }
        }
        Btn {
            objectName:"clearMediaFilters";symbol:"x";hint:qsTr("Clear filters")
            visible:!!manager.mediaKind||!!manager.listId||!!manager.source||!!collection.genreFilter||!!manager.format||manager.issuesOnly||!!search.text
            onClicked:{collection.reset();search.clear()}
        }
        Item{Layout.fillWidth:true;visible:!filters.wrapped}
        Btn {
            objectName:"checkFiles";symbol:manager.checkedFiles?"refresh-cw":"search-check"
            enabled:!manager.checking
            hint:qsTr("Check files")
            text:manager.compact?"":manager.checking?qsTr("Checking…"):hint
            iconColor:ui.active
            onClicked:manager.checkFiles()
        }
    }
    Rectangle {
        visible:Object.keys(manager.issues).length>0
        Layout.fillWidth:true;implicitHeight:ui.px(42)
        color:ui.alpha(ui.orange,0.08);radius:ui.radius
        RowLayout {
            anchors.fill:parent;anchors.leftMargin:ui.px(12);spacing:ui.px(9)
            Glyph{name:"circle-alert";edge:ui.px(16);tint:ui.orange}
            Txt{
                Layout.fillWidth:true;color:ui.orange
                text:qsTr("File issues in library · %1").arg(Object.keys(manager.issues).length)
            }
            Btn{
                objectName:"mediaRelink";visible:!!manager.missing.length
                symbol:"folder-input";hint:qsTr("Relink missing files");text:manager.small?"":hint
                onClicked:manager.locate()
            }
            Btn {
                objectName:"mediaProblems";symbol:"list-filter";active:manager.issuesOnly
                text:qsTr("Issues only");onClicked:manager.issuesOnly=!manager.issuesOnly
            }
        }
    }
    Rectangle {
        Layout.fillWidth:true;implicitHeight:ui.px(win.compactHeight?42:53)
        color:manager.hasSelection?ui.selected:"transparent";radius:ui.radius
        RowLayout {
            anchors.fill:parent;anchors.leftMargin:manager.hasSelection?ui.px(4):0;spacing:ui.px(manager.compact?3:8)
            Btn {
                objectName:"mediaClear";visible:manager.hasSelection
                symbol:"x";hint:qsTr("Clear selection");onClicked:collection.endSelection()
            }
            Txt {
                objectName:"mediaCount"
                text:manager.hasSelection?qsTr("%Ln tracks selected","",manager.selected.length):qsTr("%Ln tracks","",collection.rows.length)
                font.weight:Font.DemiBold;color:manager.hasSelection?ui.active:ui.ink
                Layout.fillWidth:true
                Layout.maximumWidth:totalSize.visible?Math.ceil(implicitWidth):Infinity
            }
            Txt {
                id:totalSize
                visible:!manager.hasSelection||manager.width>=ui.px(1070)
                Layout.fillWidth:true;Layout.maximumWidth:Math.ceil(implicitWidth)
                text:"   "+manager.summary;color:ui.muted;font.pixelSize:ui.sm
            }
            Item{Layout.fillWidth:true;visible:totalSize.visible}
            Btn {
                objectName:"mediaOpenPlaylist";visible:!manager.hasSelection&&manager.listId>0
                symbol:"external-link";text:manager.compact?"":hint;hint:qsTr("Open playlist")
                onClicked:win.go("playlist",manager.listId)
            }
            Btn {
                objectName:"mediaUndo";visible:!manager.hasSelection
                symbol:"undo-2";hint:qsTr("Undo")+"   Ctrl+Z";enabled:!!backend.library.undo
                onClicked:backend.request({op:"undo"})
            }
            Btn {
                objectName:"mediaRedo";visible:!manager.hasSelection
                symbol:"rotate-cw";hint:qsTr("Redo")+"   Ctrl+Shift+Z";enabled:!!backend.library.redo
                onClicked:backend.request({op:"redo"})
            }
            RowLayout {
                visible:manager.hasSelection&&!manager.trashed
                spacing:ui.px(manager.compact?2:6)
                Btn {
                    objectName:"mediaEdit";symbol:"pencil";kind:"primary"
                    hint:qsTr("Edit details")+"   F2"
                    text:manager.width<ui.px(460)?"":manager.compact?qsTr("Edit"):qsTr("Edit details")
                    onClicked:collection.editSelected()
                }
                Btn {
                    objectName:"mediaLists";symbol:"list-plus";hint:qsTr("Manage playlists")
                    text:manager.small?"":qsTr("Playlists")
                    onClicked:addDialog.showMany(manager.selected)
                }
                Btn {
                    objectName:"mediaExport";symbol:"download";hint:qsTr("Export");text:manager.compact?"":hint
                    onClicked:manager.exportSelected()
                }
                Btn {
                    objectName:"mediaArchive";symbol:manager.scope==="archive"?"undo-2":"archive"
                    hint:manager.scope==="archive"?qsTr("Unarchive"):qsTr("Archive")
                    text:manager.compact?"":hint
                    onClicked:collection.editGroup({review:manager.scope==="archive"?"":"archive"})
                }
                Btn {
                    objectName:"mediaExtras";symbol:"ellipsis";hint:qsTr("More options")
                    onClicked:manager.extras(this)
                }
            }
            Btn {
                objectName:"mediaRestore";visible:manager.trashed&&manager.hasSelection
                text:qsTr("Restore");symbol:"undo-2";kind:"primary"
                onClicked:collection.editGroup({trashed:false})
            }
            Btn {
                objectName:"mediaTrash";visible:manager.hasSelection
                hint:manager.trashed?qsTr("Remove from library"):qsTr("Move to Trash")
                text:manager.trashed&&!manager.compact?hint:""
                symbol:"trash-2";ink:ui.danger
                onClicked:manager.remove()
            }
        }
    }
    VoicePads {
        media:true
        Layout.topMargin:ui.px(7)
        Layout.bottomMargin:ui.px(13)
        visible:manager.mediaKind==="speech"&&manager.scope==="active"
    }
    MediaTable {
        id:table
        Layout.fillWidth:true;Layout.fillHeight:true
        desk:manager
    }
}
