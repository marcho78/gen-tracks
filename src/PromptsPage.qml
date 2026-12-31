pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id:page
    readonly property Design ui: Design { followZoom: page.visible }
    required property string query
    property string genre:""
    property string modelId:""
    readonly property var genres:[...new Set(win.presets.map(p=>(p.recipe.genre||"").trim()).filter(Boolean))].sort((a,b)=>a.localeCompare(b))
    readonly property var models:[...new Set(win.presets.map(p=>p.recipe.model).filter(Boolean))].sort()
    readonly property var results:{
        if(!visible)return []
        const terms=query.toLocaleLowerCase().trim().split(/\s+/).filter(Boolean)
        return win.presets.filter(p=>{
            const r=p.recipe
            if(genre&&(r.genre||"").trim()!==genre)return false
            if(modelId&&r.model!==modelId)return false
            const haystack=[p.name,r.title,r.prompt,r.genre,r.lyrics,r.model,ui.model(r.model)].join(" ").toLocaleLowerCase()
            return terms.every(word=>haystack.includes(word))
        })
    }
    onGenresChanged:if(genre&&!genres.includes(genre))genre=""
    onModelsChanged:if(modelId&&!models.includes(modelId))modelId=""
    onResultsChanged:promptView.positionViewAtBeginning()
    function clearFilters(){genre="";modelId="";search.clear()}
    RowLayout{
        id:filters
        width:parent.width;visible:win.presets.length>0
        Txt {
            objectName:"presetCount"
            Layout.fillWidth:true;font.weight:Font.DemiBold
            text:qsTr("%Ln saved prompts","",page.results.length)
        }
        Pick{
            objectName:"presetGenre";value:page.genre
            Layout.maximumWidth:page.width*.32
            items:[{key:"",label:qsTr("All genres"),icon:"guitar"}].concat(page.genres.map(g=>({key:g,label:g})))
            onSelected:k=>page.genre=k
        }
        Pick{
            objectName:"presetModel";value:page.modelId
            Layout.maximumWidth:page.width*.29
            items:[{key:"",label:qsTr("All models"),icon:"layers"}].concat(page.models.map(m=>({key:m,label:ui.model(m),icon:ui.modelIcon(m)})))
            onSelected:k=>page.modelId=k
        }
        Btn{visible:!!(page.query||page.genre||page.modelId);symbol:"x";hint:qsTr("Clear filters");onClicked:page.clearFilters()}
    }
    ListView {
    id: promptView
    objectName:"savedPromptList"
    anchors.fill:parent
    anchors.topMargin:filters.visible?filters.height+ui.px(14):0
    clip:true
    model:page.results
    spacing:12
    boundsBehavior:Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}
    delegate: Rectangle {
        id:presetCard
        required property var modelData
        readonly property var recipe:modelData.recipe
        width:promptView.width
        height:layout.implicitHeight+36
        color:ui.raised
        border.color:ui.line
        radius:ui.panel
        ColumnLayout {
            id:layout
            anchors.left:parent.left;anchors.right:parent.right;anchors.verticalCenter:parent.verticalCenter
            anchors.margins:20
            spacing:9
            RowLayout{
                Glyph {name:"bookmark-check"; tint:ui.active}
                Txt { Layout.fillWidth:true; text:presetCard.modelData.name; font.pixelSize:ui.px(17);font.weight:Font.DemiBold}
                Btn {objectName:"usePrompt"+presetCard.modelData.id;text:qsTr("Use prompt");kind:"outline";onClicked:win.reuse(presetCard.recipe)}
                Btn {symbol:"copy";hint:qsTr("Copy prompt");onClicked:{backend.copy(presetCard.recipe.prompt);win.notice(qsTr("Copied prompt"))}}
                Btn {
                    symbol:"trash-2";hint:qsTr("Remove prompt")
                    onClicked:{
                        let id=presetCard.modelData.id
                        win.ask(qsTr("Remove prompt?"),qsTr("This removes the saved prompt. Your tracks will stay in the library."),
                            qsTr("Remove"),()=>backend.request({op:"deletePreset",id:id}))
                    }
                }
            }
            Txt {
                Layout.fillWidth:true;text:presetCard.recipe.prompt
                color:ui.soft;wrapMode:Text.Wrap;maximumLineCount:4
            }
            Txt {
                Layout.fillWidth:true;font.pixelSize:ui.sm;color:ui.muted
                text:[ui.model(presetCard.recipe.model),presetCard.recipe.genre,ui.time(presetCard.recipe.seconds),presetCard.recipe.instrumental?qsTr("Instrumental"):qsTr("Lyrics"),presetCard.recipe.seed!=null?(presetCard.recipe.same_seed?qsTr("Fixed"):qsTr("Sequence"))+" "+presetCard.recipe.seed:""].filter(Boolean).join("  ·  ")
            }
        }
    }
    Empty {
        anchors.fill:parent;visible:!win.presets.length
        heading:qsTr("No saved prompts yet");symbol:"bookmark"
        explanation:qsTr("Use the bookmark in Studio to save a prompt with its lyrics and model settings.")
        action:qsTr("Go to Studio");onClicked:win.go("studio")
    }
    Empty {
        anchors.fill:parent;visible:!!win.presets.length&&!page.results.length
        heading:qsTr("No matching prompts");symbol:"search"
        explanation:qsTr("Try a different word, genre or model.")
        action:qsTr("Clear filters");onClicked:page.clearFilters()
    }
    }
}
