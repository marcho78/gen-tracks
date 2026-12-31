pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: shelf
    readonly property Design ui: Design { followZoom: shelf.visible && !shelf.managing }
    property string query: ""
    property bool choosing: false
    property var marked: []
    property int rangeAnchor: 0
    property alias media:manager
    readonly property bool managing:win.page==="media"
    property int dragFrom: -1
    property int dragTo: -1
    readonly property bool canArrange: inPlaylist && !win.playlist.rule && sortMode==="position" && !hasFilter && !choosing && rows.length>1
    readonly property int rowHeight: ui.rowHeight
    readonly property var ids: rows.map(t=>t.id)
    // Keep the same delegate model when only metadata changes. Replacing
    // the list would drop scroll position and keyboard focus on every heart.
    property var stableRows: []
    onRowsChanged:{
        if(!stableRows || rows.length!==stableRows.length || rows.some((t,i)=>t.id!==stableRows[i].id))
            stableRows=rows.slice()
        if(managing&&marked.length){
            const visibleIds=new Set(rows.map(t=>t.id))
            const keep=marked.filter(id=>visibleIds.has(id))
            if(keep.length!==marked.length)marked=keep
            if(!keep.length)endSelection()
        }
    }
    function counts(t){return win.recentPlays[t.id]||t}
    readonly property var chosen: {
        const set=new Set(marked)
        return ids.filter(id=>set.has(id))
    }
    function coverTargets(area,x,y) {
        if(!visible||bin||!rows.length)return []
        if(chosen.length>1)return chosen
        const view=managing?manager.trackView:win.gridMode?tiles:list
        const local=view.mapFromItem(area,x,y)
        if(local.x>=0&&local.y>=0&&local.x<view.width&&local.y<view.height){
            const point=view.contentItem.mapFromItem(area,x,y)
            const index=view.indexAt(point.x,point.y)
            if(index>=0&&index<ids.length)return [ids[index]]
        }
        return win.reviewTarget||[]
    }
    function endSelection(){
        choosing=false
        marked=[]
        rangeAnchor=0
    }
    function toggle(id,extend=false){
        choosing=true
        if(extend && rangeAnchor && ids.includes(rangeAnchor)){
            const a=ids.indexOf(rangeAnchor), b=ids.indexOf(id)
            marked=[...new Set(marked.concat(ids.slice(Math.min(a,b),Math.max(a,b)+1)))]
        }else{
            marked=marked.includes(id)?marked.filter(v=>v!==id):marked.concat([id])
            rangeAnchor=id
        }
    }
    function selectAll(){
        if(!ids.length)return
        choosing=true
        marked=ids.slice()
        rangeAnchor=ids[0]
    }
    function editGroup(fields) {
        backend.request({op:"edit",ids:chosen,fields:fields})
    }
    function editSelected(){
        if(bin||!chosen.length)return
        if(chosen.length===1)editor.show(win.findTrack(chosen[0]))
        else mediaEditor.show(chosen)
    }
    function groupOptions(anchor){
        const count=chosen.length
        const markFavorite=!chosen.every(id=>win.trackMap[id].meta.favorite)
        let entries=[{key:"genre",label:qsTr("Change genre"),icon:"tag"},
                     {key:"like",label:markFavorite?qsTr("Add to favorites"):qsTr("Remove from favorites"),icon:"heart"}]
        entries.push({key:"review",label:qsTr("Rate & review"),icon:"star"})
        entries.push({key:"edit",label:qsTr("Edit details"),icon:"pencil"})
        entries.push({key:"album",label:qsTr("Create album"),icon:"disc-album"})
        if(count===2)entries.push({key:"join",label:qsTr("Join"),icon:"merge"})
        entries.push({key:"copies",label:qsTr("Export tracks"),icon:"files"})
        if(inPlaylist&&!win.playlist.rule) entries.push({key:"remove",label:qsTr("Remove from playlist"),icon:"minus"})
        entries.push({line:true},{key:"trash",label:qsTr("Move to Trash"),icon:"trash-2",danger:true})
        options.show(anchor,entries,key=>{
            if(key==="genre")nameDialog.genre(true)
            if(key==="edit")editSelected()
            if(key==="like")editGroup({favorite:markFavorite})
            if(key==="album")albumDialog.show(chosen)
            if(key==="review")reviewDialog.show(chosen)
            if(key==="join")audioEditor.show(win.findTrack(chosen[0]),chosen[1])
            if(key==="copies")exportSet.show(chosen)
            if(key==="remove"){
                backend.request({op:"membership",list:win.playlistId,ids:chosen,present:false})
                endSelection()
            }
            if(key==="trash")win.ask(qsTr("Move to Trash?"),qsTr("Move %Ln tracks to Trash? Their audio files will stay on disk.","",count),qsTr("Move to Trash"),()=>editGroup({trashed:true}))
        },ui.px(244),true)
    }
    function dropAt(index,y) {
        if(dragFrom<0)dragFrom=index
        dragTo=Math.min(ids.length-1,Math.max(0,Math.floor(y/rowHeight)))
    }
    function finishDrag(commit){
        if(commit && dragFrom>=0 && dragFrom!==dragTo && dragTo>=0 && canArrange)
            backend.request({op:"moveTrack",list:win.playlistId,id:ids[dragFrom],target:ids[dragTo]})
        dragFrom=-1
        dragTo=-1
    }
    property string reviewTab: ""
    property string genreFilter: ""
    property string modelFilter: ""
    property string sortMode:"newest"
    readonly property bool studio: win.page==="studio"
    readonly property bool inPlaylist: win.page==="playlist" && !!win.playlist
    readonly property bool bin: win.page==="trash"||(managing&&manager.scope==="trash")
    readonly property bool compact: width<ui.px(832)
    readonly property bool tight: width<ui.px(510)
    readonly property bool hasFilter: !!query || !!genreFilter || !!modelFilter
    readonly property var sorts: [{key:"newest",label:qsTr("Newest first")},{key:"oldest",label:qsTr("Oldest first")},
         {key:"title",label:qsTr("Title A–Z")},{key:"artist",label:qsTr("Artist")},{key:"genre",label:qsTr("Genre")},
         {key:"longest",label:qsTr("Longest first")},{key:"plays",label:qsTr("Most played")},{key:"rating",label:qsTr("Highest rated")}]
    readonly property bool searching: query.length>0
    // Preparing text once when search starts avoids joining every track's
    // lyrics and metadata again for every keystroke.
    readonly property var searchIndex: {
        const index={}
        if(!searching)return index
        const models={"dj-mix":qsTr("DJ set")}
        for(const m of win.allModels)models[m.id]=m.name
        for(const t of win.tracks) {
            const m=t.meta,r=t.recipe
            index[t.id]=[m.title,m.artist,m.album,m.genre,m.tags,m.notes,m.key,m.review,
                r.prompt,r.lyrics,r.model,models[r.model]||"Imported",m.bpm||"",
                (m.cues||[]).map(c=>c.text).join(" "),managing?[t.path,t.format,manager.names[t.id]].join(" "):""].join(" ").toLowerCase()
        }
        return index
    }
    readonly property var rows: {
        let items=managing?manager.filtered():shelf.inPlaylist?win.playlist.members.map(i=>win.trackMap[i]).filter(t=>t&&!t.meta.trashed&&t.meta.review!=="archive")
            :win.page==="album"?(win.albums[win.albumName]||[]).slice()
            :win.page==="review"?win.availableTracks.filter(t=>(t.meta.review||"")===reviewTab)
            :shelf.bin?win.tracks.filter(t=>t.meta.trashed):win.activeTracks.slice()
        if(win.page==="favorites")items=items.filter(t=>t.meta.favorite)
        if(win.page==="history")items=items.filter(t=>shelf.counts(t).played>0)
        if(genreFilter)items=items.filter(t=>t.meta.genre===genreFilter)
        if(modelFilter)items=items.filter(t=>(t.recipe.model||"import")===modelFilter)
        if(query) {
            const words=query.split(/\s+/)
            items=items.filter(t=>{
                const all=searchIndex[t.id]||""
                return words.every(w=>all.includes(w))
            })
        }
        if(managing)return manager.sorted(items)
        if(win.page==="history" && sortMode==="newest")items.sort((a,b)=>shelf.counts(b).played-shelf.counts(a).played)
        else if(sortMode==="newest" && shelf.inPlaylist)items.sort((a,b)=>b.added-a.added)
        else if(sortMode==="oldest")items.sort((a,b)=>a.added-b.added)
        else if(sortMode==="rating")items.sort((a,b)=>(b.meta.rating||0)-(a.meta.rating||0))
        else if(sortMode==="longest")items.sort((a,b)=>b.duration-a.duration)
        else if(sortMode==="plays")items.sort((a,b)=>shelf.counts(b).plays-shelf.counts(a).plays)
        else if(["genre","artist","title"].includes(sortMode))items.sort((a,b)=>a.meta[sortMode].localeCompare(b.meta[sortMode]))
        return items
    }
    function reset(){
        endSelection()
        if(managing)manager.reset()
        finishDrag(false)
        genreFilter=""
        modelFilter=""
        sortMode="newest"
        list.positionViewAtBeginning()
        tiles.positionViewAtBeginning()
    }
    readonly property var first:player.firstIn(rows,inPlaylist?win.playlistId:0)
    function playFromStart() { if(first)player.play(first,0,rows) }
    spacing:0
    readonly property int barHeight: ui.barHeight(win.compactHeight?42:studio?(win.shortWindow?56:74):58)
    readonly property int mixBatch:mixBar.visible?mixBar.master?.batch||0:0
    MixBar {
        id:mixBar
        Layout.fillWidth:true
        listId:shelf.inPlaylist?win.playlist.id:0
        mix:shelf.inPlaylist&&win.playlist.mix?win.findTrack(win.playlist.mix):null
    }
    ReviewTabs {
        Layout.fillWidth:true
        Layout.bottomMargin:ui.px(9)
        visible:win.page==="review"
    }
    MediaManager {
        id:manager
        visible:shelf.managing
        Layout.fillWidth:true;Layout.fillHeight:true
    }
    RowLayout {
        visible:shelf.choosing&&!shelf.managing
        Layout.fillWidth:true
        Layout.preferredHeight:shelf.barHeight
        spacing:ui.px(shelf.tight?4:10)
        Btn {
            objectName:"selectionDone"
            symbol:"x";hint:qsTr("Exit selection")
            onClicked:shelf.endSelection()
        }
        Txt { text:qsTr("%Ln tracks selected","",shelf.chosen.length);font.weight:Font.DemiBold;Layout.fillWidth:true }
        Btn {
            objectName:"selectAll"
            readonly property bool all:shelf.chosen.length===shelf.rows.length
            hint:all?qsTr("Clear selection"):qsTr("Select all")
            symbol:shelf.tight?(all?"square":"square-check-big"):""
            text:shelf.tight?"":hint
            onClicked:if(shelf.chosen.length===shelf.rows.length)shelf.marked=[];else shelf.selectAll()
        }
        Btn {
            visible:!shelf.bin&&shelf.chosen.length>=2
            objectName:"selectionCompare";symbol:"columns-2";hint:qsTr("Compare takes")
            text:shelf.compact?"":qsTr("Compare")
            onClicked:compareDialog.show(shelf.chosen)
        }
        Btn {
            objectName:"selectionPlaylist"
            visible:!shelf.bin
            enabled:shelf.chosen.length>0
            hint:qsTr("Add to playlist");text:shelf.tight?"":hint;symbol:"list-plus";kind:"primary"
            onClicked:addDialog.showMany(shelf.chosen)
        }
        Btn {
            objectName:"selectionRestore"
            visible:shelf.bin
            enabled:shelf.chosen.length>0
            text:qsTr("Restore");symbol:"undo-2";kind:"primary"
            onClicked:shelf.editGroup({trashed:false})
        }
        Btn {
            objectName:"selectionOptions";symbol:"ellipsis";hint:qsTr("More options")
            visible:!shelf.bin;enabled:shelf.chosen.length>0
            onClicked:shelf.groupOptions(this)
        }
    }
    RowLayout {
        visible:!shelf.choosing&&!shelf.managing
        Layout.fillWidth:true
        Layout.preferredHeight:shelf.barHeight
        spacing:ui.px(shelf.tight?4:shelf.compact?6:10)
        Txt {
            visible:shelf.studio
            text:shelf.query?qsTr("Search results"):qsTr("Recent tracks")
            font.pixelSize:ui.px(win.compactHeight?17:20);font.weight:Font.DemiBold;font.letterSpacing:-0.4
            Layout.fillWidth:shelf.tight
            Layout.maximumWidth:Math.max(112,win.width*0.32)
        }
        Btn {
            visible:!shelf.studio&&!shelf.bin
            text:shelf.compact?"":qsTr("Play all")
            objectName:"playAll";hint:qsTr("Play all");kind:"outline"
            symbol:"play";solid:true;iconSize:13
            onClicked:shelf.playFromStart()
            enabled:shelf.rows.length>0
        }
        Txt {
            visible:!shelf.studio
            text:qsTr("%Ln tracks","",shelf.rows.length)
            Layout.fillWidth:shelf.tight
            Layout.maximumWidth:Math.ceil(implicitWidth)
            color:ui.muted;font.pixelSize:ui.px(13)
        }
        Btn {
            visible:win.page==="review"&&shelf.rows.length>0
            objectName:"reviewCompare"
            symbol:"columns-2";hint:qsTr("Compare takes")
            text:shelf.compact?"":qsTr("Compare")
            enabled:shelf.rows.length>1||win.activeTracks.length>1||!!shelf.rows[0]?.recipe.reference
            onClicked:compareDialog.show(win.reviewTarget)
        }
        Btn {
            visible:win.page==="album"
            objectName:"albumEdit"
            symbol:"pencil";hint:qsTr("Edit album")
            enabled:shelf.ids.length>0
            onClicked:albumDialog.show((win.albums[win.albumName]||[]).map(t=>t.id),win.albumName)
        }
        Btn {
            visible:win.page==="album"
            objectName:"albumExport"
            symbol:"download";hint:qsTr("Export tracks");enabled:shelf.ids.length>0
            onClicked:exportSet.show(shelf.ids,win.albumName)
        }
        Btn {
            objectName:"playlistVoiceButton"
            visible:win.manualPage
            symbol:"mic"
            text:shelf.compact?"":qsTr("Voice-overs")
            hint:qsTr("Voice-overs")
            active:!!win.playlist?.cues?.length
            kind:active?"plain":"outline"
            onClicked:playlistVoices.show(win.playlist,null)
        }
        Btn {
            visible:shelf.inPlaylist
            objectName:"playlistOptions";hint:qsTr("Playlist options");symbol:"ellipsis"
            onClicked:win.playlistMenu(this,win.playlist)
        }
        Item {Layout.fillWidth:true}
        Pick {
            id:genreFilterButton
            objectName:"genreFilter"
            value:shelf.genreFilter
            items:[{key:"",label:qsTr("All genres")}].concat(win.genres.map(g=>({key:g,label:g})))
            hint:chosen?.label||qsTr("All genres")
            text:shelf.tight?"":hint
            arrow:!shelf.tight
            symbol:shelf.tight?"guitar":""
            textSize:ui.px(13)
            Layout.maximumWidth:ui.px(shelf.compact?118:178)
            implicitHeight:ui.px(34)
            active:!!shelf.genreFilter
            onSelected: k=>shelf.genreFilter=k
        }
        Btn {
            objectName:"modelFilter"
            symbol:shelf.modelFilter&&shelf.compact?ui.modelIcon(shelf.modelFilter):"list-filter"
            hint:qsTr("Filter by model")+(shelf.modelFilter?" · "+ui.model(shelf.modelFilter):"")
            text:shelf.modelFilter&&!shelf.compact?ui.model(shelf.modelFilter):""
            active:!!shelf.modelFilter
            implicitHeight:ui.px(34)
            onClicked:{
                let entries=[{key:"",label:qsTr("All models"),selected:!shelf.modelFilter}]
                if(win.tracks.some(t=>!!t.dj))entries.push({key:"dj-mix",label:qsTr("DJ set"),selected:shelf.modelFilter==="dj-mix",icon:"disc-3"})
                for(const m of win.allModels)entries.push({key:m.id,label:m.name,selected:shelf.modelFilter===m.id,icon:ui.modelIcon(m.id),color:ui.modelColor(m.id)})
                entries.push({key:"import",label:qsTr("Imported"),selected:shelf.modelFilter==="import",icon:"file-audio"})
                options.show(this,entries,k=>shelf.modelFilter=k,ui.px(242),true)
            }
        }
        Btn {
            objectName:"sort"
            symbol:"arrow-down-wide-narrow";hint:qsTr("Sort tracks")
            implicitHeight:ui.px(34)
            onClicked:{
                let entries=shelf.sorts.map(s=>({key:s.key,label:s.label,selected:s.key===shelf.sortMode}))
                if(shelf.inPlaylist)entries.unshift({key:"position",label:qsTr("Playlist order"),selected:shelf.sortMode==="position"})
                options.show(this,entries,k=>shelf.sortMode=k,ui.px(211),true)
            }
        }
        Btn {
            objectName:"selectTracks"
            symbol:"square-check-big";hint:qsTr("Select tracks")
            implicitHeight:ui.px(34);enabled:shelf.rows.length>0
            onClicked:shelf.choosing=true
        }
        Divider {visible:!shelf.tight;implicitHeight:19; color:ui.border}
        RowLayout{
            spacing:2
            Btn {
                objectName:"listMode"
                visible:!shelf.tight||win.gridMode
                symbol:"list";active:!win.gridMode;iconSize:18
                hint:qsTr("List view");implicitHeight:ui.px(32)
                onClicked:win.gridMode=false
            }
            Btn {
                objectName:"gridMode"
                visible:!shelf.tight||!win.gridMode
                symbol:"layout-grid";active:win.gridMode;iconSize:16
                hint:qsTr("Grid view");implicitHeight:ui.px(32)
                onClicked:win.gridMode=true
            }
        }
    }
    Item {
        Layout.fillWidth:true
        Layout.fillHeight:true
        clip:true
        visible:!shelf.managing
        Empty {
            anchors.fill:parent
            visible:!shelf.rows.length
            symbol:shelf.hasFilter?"search":shelf.mixBatch?"disc-3":shelf.bin?"trash-2":shelf.inPlaylist?"list-music":win.page==="favorites"?"heart":"audio-lines"
            heading:win.loadMessage || (shelf.hasFilter?qsTr("No matches"):shelf.mixBatch?qsTr("Your tracks will appear here"):shelf.bin?qsTr("Trash is empty"):
                    win.page==="review"?qsTr("No tracks here yet"):shelf.inPlaylist?qsTr("Your playlist is empty"):win.page==="favorites"?qsTr("No favorites yet"):
                    win.page==="history"?qsTr("No recent plays"):qsTr("Your tracks will appear here"))
            explanation:shelf.hasFilter?qsTr("Try a different title, genre or tag."):shelf.mixBatch?qsTr("Listen as each track finishes. The continuous mix follows the last track."):shelf.inPlaylist?(win.playlist.rule?qsTr("No tracks match these rules yet."):qsTr("New tracks go to %1").arg(win.playlist.name)):
                    win.page==="review"?qsTr("Open a track and press R to review it."):win.page==="favorites"?qsTr("Click the heart next to a track to save it here."):shelf.bin?qsTr("Removed tracks can be restored here."):
                    win.page==="history"?qsTr("Play any track to start your listening history."):qsTr("Generate a track or drag audio files into this window.")
            action:shelf.hasFilter?qsTr("Clear filters"):shelf.mixBatch?"":win.manualPage?(win.composingHere?"":qsTr("Create")):shelf.studio?qsTr("Import audio"):win.page!=="all"?qsTr("All tracks"):qsTr("Go to Studio")
            onClicked: {
                if(shelf.hasFilter){shelf.reset();search.text=""}
                else if(win.manualPage)win.createTrack()
                else if(shelf.studio)backend.importFiles()
                else win.go(win.page==="all"?"studio":"all")
            }
        }
        TrackListView {
            id:list
            objectName:"trackList"
            anchors.fill:parent
            visible:!win.gridMode&&shelf.rows.length
            entries:shelf.stableRows
            ScrollBar.vertical: ScrollBar {width:6}
            cacheBuffer:200
            delegate: TrackLine {
                required property var modelData
                required property int index
                objectName:"track"+index
                track:win.trackMap[modelData.id] || modelData
                width:list.width
                height:shelf.rowHeight
                rowNumber:index
            }
        }
        GridView {
            id:tiles
            reuseItems:true
            objectName:"trackGrid"
            anchors.fill:parent
            anchors.rightMargin:-gap
            visible:win.gridMode&&shelf.rows.length
            model:visible?shelf.stableRows:[]
            clip:true
            property int gap:ui.px(18+4*win.density)
            property int cols:Math.max(2,Math.round(width/ui.px((win.wide?234:210)+30*win.density)))
            cellWidth:Math.floor(width/cols)
            cellHeight:cellWidth-gap+ui.px(82+win.density*6)
            boundsBehavior:Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {width:6; x:tiles.width-tiles.gap-width}
            delegate: Item {
                id:cell
                required property var modelData
                required property int index
                width:tiles.cellWidth
                height:tiles.cellHeight
                TrackCard {
                    anchors.left:parent.left
                    track:win.trackMap[cell.modelData.id] || cell.modelData
                    objectName:"tile"+cell.index
                    width:parent.width-tiles.gap
                    height:parent.height
                }
            }
        }
    }
}
