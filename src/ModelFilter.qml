pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id:filter
    required property var entries
    required property string prefix
    property string target:"compatible"
    property string installing:""
    // The menu filters capabilities. The separate device picker controls rendering.
    // NVIDIA's Vulkan driver and its CUDA probe can succeed independently.
    readonly property var choices:{
        const detected=(backend.status.gpuDevices||[]).map(gpu=>gpu.vendor||"vulkan")
        if(backend.status.cudaAvailable)detected.unshift("cuda")
        detected.push("cpu")
        const rows=[
            {key:"cuda",label:"NVIDIA · CUDA"},
            {key:"nvidia",label:"NVIDIA · Vulkan"},
            {key:"amd",label:"AMD · Vulkan"},
            {key:"intel",label:"Intel · Vulkan"},
            {key:"cpu",label:"CPU"}
        ]
        if(detected.includes("vulkan"))rows.push({key:"vulkan",label:"Vulkan"})
        for(const row of rows) {
            const present=detected.includes(row.key)
            row.disabled=!present||!entries.some(m=>supports(m,row.key))
            if(row.disabled)row.sub=present?qsTr("No models in this category"):qsTr("Not detected")
        }
        const order=detected.concat(rows.map(row=>row.key))
        rows.sort((a,b)=>Number(a.disabled)-Number(b.disabled)
            ||order.indexOf(a.key)-order.indexOf(b.key))
        return [{key:"compatible",label:qsTr("Works on this device")},
            {key:"all",label:qsTr("All models")},{line:true}].concat(rows)
    }
    function supports(entry,key) {
        const runtime=key==="cpu"||key==="cuda"?key:"vulkan"
        return entry.hardware?.includes(runtime)&&entry.hardware.includes(key)
    }
    onChoicesChanged:{
        if(!choices.some(row=>row.key===target&&!row.disabled))target="compatible"
    }
    readonly property var terms:query.text.trim().toLowerCase().split(/\s+/).filter(Boolean)
    readonly property var results:entries.filter(entry=>{
        if(entry.id===installing)return true
        if(target==="compatible"&&entry.compatible===false&&!entry.busy)return false
        if(target!=="all"&&target!=="compatible"&&!supports(entry,target))return false
        const haystack=entry.search||(entry.name+" "+entry.id).toLowerCase()
        return terms.every(word=>haystack.includes(word))
    })
    function reset(device="compatible",search="") {
        target=choices.some(row=>row.key===device&&!row.disabled)?device:"compatible"
        query.text=search
    }
    spacing:ui.px(6)
    RowLayout {
        Layout.fillWidth:true
        spacing:ui.px(8)
        Field {
            id:query
            objectName:filter.prefix+"Search"
            Layout.fillWidth:true
            Layout.preferredHeight:ui.px(36)
            placeholderText:qsTr("Search models")
            symbol:"search"
            font.pixelSize:ui.sm
            trailing:clearButton.visible?ui.px(36):12
            Btn {
                id:clearButton
                anchors.right:parent.right;anchors.verticalCenter:parent.verticalCenter
                visible:!!query.text;symbol:"x";kind:"plain";pad:7
                hint:qsTr("Clear search")
                onClicked:{query.clear();query.forceActiveFocus()}
            }
        }
        Pick {
            objectName:filter.prefix+"Hardware"
            Accessible.name:qsTr("Filter by hardware")
            // Each tab remembers its own selection. Keep the search field in
            // place even when the hardware labels have different lengths.
            Layout.preferredWidth:ui.px(184)
            items:filter.choices
            value:filter.target
            menuWidth:ui.px(260)
            onSelected:key=>{
                if(items.some(row=>row.key===key&&!row.disabled))filter.target=key
            }
            textSize:ui.sm
            pad:9
        }
    }
    RowLayout {
        visible:filter.results.length===0
        Layout.fillWidth:true
        Txt {
            Layout.fillWidth:true;wrapMode:Text.Wrap;elide:Text.ElideNone
            font.pixelSize:ui.sm;color:ui.muted
            text:filter.target==="compatible"&&!filter.terms.length?
                qsTr("No models passed the device checks."):qsTr("No matching models.")
        }
        Btn {
            objectName:filter.prefix+"ShowAll"
            kind:"outline";textSize:ui.sm
            text:qsTr("Show all models")
            onClicked:filter.reset("all")
        }
    }
}
