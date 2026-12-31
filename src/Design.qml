import QtQuick

QtObject {
    id: design
    property bool followZoom: true
    readonly property bool light: theme.light
    readonly property string family: "Adwaita Sans"
    // Qt already accounts for display scaling. Fit the interface to the
    // logical window, preserving the desktop's font preference at every size.
    readonly property real fontScale: Math.max(0.88, Math.min(1.35, theme.textSize / 12))
    // Keep the original scale in Classic. Below the old minimum window
    // size even Classic needs to fit the available space.
    readonly property int fitPercent: win.layoutMode==="classic" && win.width>=740 && win.height>=580 ?
        (win.width>=1840?112:100) : win.width>=1840 && win.height>=900 && !win.compactLayout ? 112 :
        Math.round(Math.max(80,Math.min(100,50+50*Math.min(win.width/1050,win.height/760))))
    // Leave room for the transport and at least one row when both the
    // desktop font and the in-app zoom are enlarged in a small tile.
    property real scale: 1
    Binding on scale {
        when: design.followZoom
        value: Math.max(0.7,Math.min(1.52,win.width/500,win.height/365,fontScale*win.interfaceZoom/100))
        // Keep the last layout while hidden. Reverting to the default would
        // force a second layout pass every time the user switches pages.
        restoreMode: Binding.RestoreNone
    }
    readonly property int sm: Math.max(10,px(12))
    readonly property int body: Math.max(11,px(14))
    readonly property int radius: win.rounded ? px(9) : Math.min(theme.radius,px(16))
    readonly property int panel: win.rounded ? px(15) : Math.min(theme.radius,px(22))
    readonly property color base: mix(light ? "#f7f8fb" : "#101115", theme.background, 0.32)
    readonly property color side: mix(light ? "#eceef3" : "#16171c", theme.background, 0.35)
    readonly property color ink: mix(light ? "#161724" : "#f9f9fc", theme.foreground, 0.10)
    readonly property color soft: mix(base, ink, light ? 0.77 : 0.78)
    readonly property color muted: mix(base, ink, light ? 0.65 : 0.60)
    readonly property color faint: mix(base, ink, light ? 0.58 : 0.50)
    readonly property color line: mix(base, ink, light ? 0.135 : 0.102)
    readonly property color border: mix(base, ink, light ? 0.165 : 0.155)
    readonly property color raised: light ? "#ffffff" : mix(base, ink, 0.060)
    readonly property color modal: light ? "#ffffff" : mix(base, ink, 0.084)
    readonly property color input: light ? mix(base, ink, 0.020) : mix(base, ink, 0.030)
    readonly property color hover: alpha(ink, light ? 0.065 : 0.058)
    readonly property color down: alpha(ink, 0.125)
    readonly property var accents: [
        {key:"system",label:"Omarchy",tone:mix(theme.accent, light ? "#4524ad" : "#ddc4ff", light ? 0.22 : 0.59)},
        {key:"iris",label:qsTr("Iris"),tone:light?"#6640bc":"#cab1ff"},
        {key:"sky",label:qsTr("Sky"),tone:light?"#185db9":"#8ecaff"},
        {key:"mint",label:qsTr("Mint"),tone:light?"#00735d":"#72e0ba"},
        {key:"apricot",label:qsTr("Apricot"),tone:light?"#a84309":"#ffb580"},
        {key:"rose",label:qsTr("Rose"),tone:light?"#b12960":"#ff98bb"}
    ]
    property color accent: (accents.find(c=>c.key===win.accentStyle)||accents[0]).tone
    Behavior on accent { enabled:design.followZoom && win.ready && win.motion; ColorAnimation {duration:180} }
    function ms(duration) {return win.motion?duration:0}
    // Match whole words, in the same order as the DJ planner.
    function genreWords(s) {
        return " "+(s||"").toLowerCase().replace(/[\s.,:;!?_+&\/()\x27\x22\[\]{}-]+/g," ").trim()+" "
    }
    // QML iterates some strings as UTF-16 code units. Keep surrogate pairs
    // together so lengths and edits agree with Rust's chars() iterator.
    function characters(text) {
        return text.match(/[\uD800-\uDBFF][\uDC00-\uDFFF]|[\s\S]/g)||[]
    }
    function musicCaption(prompt,genre) {
        const style=(genre||"").trim()
        const text=(prompt||"").trim()
        return !style||genreWords(text).includes(genreWords(style))?text:style+", "+text
    }
    function otherGenre(prompt,genre) {
        if(!genre?.trim()||!prompt.trim())return ""
        const text=genreWords(prompt)
        const chosen=genreWords(genre)
        if(text.includes(chosen))return ""
        return (backend.status.genres||[]).find(g=>g!=="Instrumental"&&text.includes(genreWords(g))&&!chosen.includes(genreWords(g)))||""
    }
    readonly property int rowHeight: px((win.compactHeight?50:win.shortWindow?60:win.tallWindow?82:72)+win.density*(win.shortWindow?7:12))
    readonly property int rowArt: Math.min(rowHeight-6,px((win.compactHeight?38:win.shortWindow?42:win.tallWindow?56:48)+win.density*(win.shortWindow?5:8)))
    readonly property color accentText: lum(accent) > 0.53 ? "#191426" : "#ffffff"
    readonly property color active: light ? mix(accent, "#17142d", 0.13) : mix(accent, "#ffffff", 0.12)
    readonly property color selected: alpha(accent, light ? 0.105 : 0.145)
    readonly property color green: light ? "#167850" : "#77d7b1"
    readonly property color danger: light ? "#b4394e" : "#ff879b"
    readonly property color orange: light ? "#a7510d" : "#ffc68f"
    readonly property color pink: light ? "#b62769" : "#ff8bb3"
    readonly property color blue: light ? "#175fae" : "#83baff"
    readonly property var musicalKeys: {
        let entries=[{key:"",label:qsTr("Auto")}]
        for (let note of ["C","C#","D","E♭","E","F","F#","G","A♭","A","B♭","B"])
            for (let mode of ["major","minor"])entries.push({key:note+" "+mode,label:note+" "+(mode==="major"?qsTr("major"):qsTr("minor"))})
        return entries
    }
    readonly property var decisions: [
        {key:"shortlist",label:qsTr("Shortlist"),icon:"bookmark-check",color:active},
        {key:"winner",label:qsTr("Winner"),icon:"trophy",color:orange},
        {key:"archive",label:qsTr("Archive"),icon:"archive",color:muted},
        {key:"",label:qsTr("Unreviewed"),icon:"headphones",color:soft}
    ]
    function decision(value) {return decisions.find(d=>d.key===value)||decisions[3]}
    function px(n) { return Math.round(n * scale) }
    // In a short tile, scale the text first. Only expand vertical padding
    // with the theme when there is space left for the track list.
    function barHeight(n) { return Math.round(n * Math.min(scale, Math.max(1,win.height/440))) }
    function alpha(c, opacity) { return Qt.rgba(c.r, c.g, c.b, opacity) }
    function mix(a, b, ratio) {
        const x = Qt.tint(a,"transparent"), y = Qt.tint(b,"transparent")
        return Qt.rgba(x.r + (y.r-x.r)*ratio, x.g + (y.g-x.g)*ratio, x.b + (y.b-x.b)*ratio, 1)
    }
    function lum(c) { return c.r*0.299 + c.g*0.587 + c.b*0.114 }
    function time(sec) {
        const n = Math.max(0,Math.floor(sec || 0))
        if(n>=3600)return Math.floor(n/3600)+":"+String(Math.floor(n/60)%60).padStart(2,"0")+":"+String(n%60).padStart(2,"0")
        return Math.floor(n/60) + ":" + String(n%60).padStart(2, "0")
    }
    function stem(role){
        return ({"vocals":qsTr("Vocals"),"drums":qsTr("Drums"),"bass":qsTr("Bass"),"other":qsTr("Other"),"accompaniment":qsTr("Backing")})[role]||""
    }
    function stableAudio(id) { return id==="sa3-small"||id==="sa3-medium" }
    function miniMax(id) { return id==="minimax" || id==="minimax-gguf" }
    function gpuFreeText(gpu) {
        if (gpu?.free==null) return qsTr("Unavailable")
        return gpu.free<1024 ? qsTr("%1 MiB free now").arg(gpu.free)
            : qsTr("%1 GiB free now").arg((gpu.free/1024).toLocaleString(Qt.locale(),"f",2))
    }
    function gpuPressure(gpu) {
        if (!gpu?.total || gpu.free==null) return 0
        return Math.max(0, Math.min(1, 1-gpu.free/gpu.total))
    }
    function failure(message,id=""){
        const raw=String(message||"").trim()
        const name=id?model(id):qsTr("The model")
        if(/app memory limit/i.test(raw))
            return {code:"SYSTEM_MEMORY",heading:qsTr("App memory limit"),help:raw}
        if(/not enough system memory/i.test(raw))
            return {code:"SYSTEM_MEMORY",heading:qsTr("Not enough system memory"),
                help:qsTr("Check available RAM and the app’s memory limit. Close other workloads or choose a smaller model before resuming.")}
        if(/selected GPU is unavailable|Vulkan could not|MiB total\. This model needs|embedded CPU backend|needs at least .* of GPU memory/i.test(raw))
            return {code:"DEVICE_BLOCKED",heading:qsTr("%1 cannot start on this device").arg(name),help:raw}
        if(/outofmemoryerror|cuda.*out of memory|cuda_error_out_of_memory|cudamalloc failed|not enough free (vram|vulkan memory)|vk_error_out_of_device_memory|insufficient vram|free at least .*gpu memory|cublas_status_alloc_failed|cuda allocation failed|needs more gpu memory|only .* of gpu memory is free/i.test(raw)){
            const writer=backend.status.podcast?.localWriters?.some(w=>w.id===id)
            return {code:"GPU_MEMORY",heading:qsTr("%1 ran out of GPU memory").arg(name),
                help:writer?qsTr("Choose a smaller context in Script writer or stop an idle model in Model controls. Then choose Draft script again."):
                qsTr("Close other GPU-heavy apps or stop an idle model in Model controls. Once memory is free, retry the track. Gen Tracks will start a fresh worker automatically.")}
        }
        if(/no space left|not enough disk|insufficient disk|more space in the models/i.test(raw))
            return {code:"STORAGE_FULL",heading:qsTr("There is not enough disk space"),help:qsTr("Free up space or choose another music or models folder in Settings, then try again.")}
        if(/cuda driver|no nvidia|nvidia driver|cuda is not available|requires an nvidia|requires a cuda/i.test(raw))
            return {code:"GPU_UNAVAILABLE",heading:qsTr("The GPU is unavailable"),help:qsTr("Check that the NVIDIA driver is running and that the GPU is available to Gen Tracks. Restart the model after fixing the driver.")}
        if(/no module named|missing checkpoint|missing or empty file|model index|invalid gguf|could not find.*safetensors/i.test(raw))
            return {code:"MODEL_FILES",heading:qsTr("Some model files are missing"),help:qsTr("Check the models folder in Settings. Open Local models and run Set up or Repair for the affected model.")}
        if(/warmup failed|model worker exited|model stopped|failed to load|model startup timed out|did not become ready/i.test(raw))
            return {code:"MODEL_START",heading:qsTr("%1 could not start").arg(name),help:qsTr("Check free GPU memory, then restart the model. If it fails again, check the installation under Local models.")}
        if(/model is rendering|render is using the gpu|local render is running|using the local renderer/i.test(raw))
            return {code:"MODEL_BUSY",heading:qsTr("The renderer is busy"),help:qsTr("Wait for the current render, or use Model controls to stop a prepared model before trying again.")}
        if(/permission denied|read-only file system/i.test(raw))
            return {code:"FOLDER_ACCESS",heading:qsTr("Gen Tracks cannot access this folder"),help:qsTr("Check the folder permissions or choose a writable location in Settings.")}
        if(/traceback \(|runtimeerror:|exception:|panic at|enginecore pid/i.test(raw)||raw.length>440)
            return {code:"PROCESS_ERROR",heading:qsTr("Processing stopped"),help:qsTr("Check the technical details for the underlying error. You can copy them to a bug report after removing private information.")}
        return {code:"",heading:qsTr("Something went wrong"),help:raw||qsTr("Error details were cleared. You can still retry this job.")}
    }
    function supportsReference(m) { return !!m && (m.reference??(!m.provider&&m.id!=="flash"&&!miniMax(m.id)&&!stableAudio(m.id))) }
    function supportsSection(m) { return !!m && (m.section??(!m.provider&&(supportsReference(m)||stableAudio(m.id)))) }
    function modelSize(n) {
        if(n>0&&n<1e7)return qsTr("%1 MB").arg(Number(Math.ceil(n/1e6)).toLocaleString(Qt.locale(),"f",0))
        return qsTr("%1 GB").arg(Number(n/1e9).toLocaleString(Qt.locale(),"f",2))
    }
    function usableLocal(model) {
        return !!model?.ready&&model.enabled!==false&&(model.compatible!==false||model.busy===true)
    }
    function deviceName(device) {
        if(!device)return ""
        if(!device.name||device.name===device.backend||device.backend==="CPU")return device.backend
        return device.backend+" · "+device.name
    }
    function hardwareLabel(model,capabilities=false) {
        if(!capabilities&&model.device?.backend)return deviceName(model.device)
        const h=model.hardware||[]
        if(h.includes("vulkan"))return h.includes("cuda")?"CPU / Vulkan / CUDA":"CPU / Vulkan"
        if(h.includes("cuda"))return h.includes("cpu")?"CPU / NVIDIA CUDA":"NVIDIA CUDA"
        return model.device?.backend||"CPU"
    }
    function modelDescription(model,capabilities=false) {
        if(model.busy)return model.deviceError||qsTr("GPU busy · Free GPU memory and rescan")
        if(model.requires?.includes("nvidia-smi")||(!model.device&&model.deviceError&&model.hardware?.includes("cuda")&&!model.hardware?.includes("cpu")))return qsTr("NVIDIA CUDA required")
        if(model.deviceError)return model.deviceError
        if(model.requires?.length)return qsTr("Install these tools first, then rescan. %1").arg(model.requires.join(", "))
        const labels={
            "flux":qsTr("Fast artwork · 4 steps · Q4"),
            "qwen-image":qsTr("Detailed artwork · 20 steps · Q4"),
            "minimax":qsTr("Balanced · W4A8 + INT8 · Up to 5 min"),
            "minimax-gguf":qsTr("%1 · GGUF · Up to 5 min").arg(hardwareLabel(model,capabilities)),
            "sa3-small":qsTr("Instrumental · 0.5B · Up to 5 min"),
            "sa3-medium":qsTr("Instrumental · 1.5B · Up to 5 min"),
            "flash":qsTr("Fast drafts · ACE Music V1"),
            "turbo":qsTr("Quick renders · 8 steps by default"),
            "xl-sft":qsTr("High quality · 50 steps by default"),
            "xl-turbo":qsTr("Larger model · 8 steps by default"),
            "sft":qsTr("Fine control · 50 steps by default")
        }
        const key=model.id.startsWith("gguf-")?model.id.slice(5):model.id
        const description=labels[key]||model.name
        return model.device&&model.id!=="minimax-gguf"?hardwareLabel(model,capabilities)+" · "+description:description
    }
    function model(id) {
        const writer=backend.status.podcast?.localWriters?.find(w=>w.id===id)
        if(writer)return writer.name
        if(id==="kokoro")return "Kokoro"
        if(id==="qwen")return "Qwen3-TTS"
        if(id==="chatterbox")return "Chatterbox Turbo"
        if(id==="htdemucs")return "Hybrid Demucs"
        if(id==="podcast")return qsTr("Podcast")
        if(id==="flux")return "FLUX.2 klein 4B"
        if(id==="qwen-image")return "Qwen-Image Q4"
        if(id==="Qwen3-4B"||id==="Qwen2.5-VL-7B")return id
        if(id==="gguf-turbo")return "Turbo GGUF"
        if(id==="gguf-sft")return "SFT GGUF"
        if(id==="gguf-xl-sft")return "XL SFT GGUF"
        if(id==="sa3-small")return "SA3 Small"
        if(id==="sa3-medium")return "SA3 Medium"
        if(id==="playlist")return qsTr("Playlist")
        if(id==="dj-mix")return qsTr("DJ set")
        return ({"minimax":"MiniMax 3","minimax-gguf":"M3 GGUF","flash":"Flash", "turbo":"Turbo", "xl-sft":"XL SFT", "sft":"SFT", "xl-turbo":"XL Turbo",
            "ace-cloud":"ACE 1.0","ace-cloud-1.1":"ACE 1.1","ace-hermes":"ACE DJ",
            "lyria-4":"Lyria 4","lyria-3.5":"Lyria 3.5","lyria-clip":"Lyria Clip",
            "elevenlabs":"Eleven 2.5","elevenlabs-v2":"Eleven 2"})[id] || qsTr("Imported")
    }
    function modelIcon(id) {
        if(backend.status.podcast?.localWriters?.some(w=>w.id===id))return "text"
        if(id==="podcast")return "radio"
        if(id==="htdemucs")return "blend"
        if(id==="kokoro"||id==="chatterbox"||id==="qwen")return "mic"
        if(id==="flux"||id==="qwen-image")return "image"
        if(id==="dj-mix")return "disc-3"
        if(id==="minimax")return "audio-waveform"
        if(id==="minimax-gguf")return "disc-3"
        if(id==="gguf-turbo")return "gauge"
        if(id==="gguf-sft")return "layers"
        if(id==="gguf-xl-sft")return "gem"
        if(stableAudio(id))return "audio-waveform"
        if(id==="ace-hermes")return "server"
        if(id?.startsWith("ace-cloud")||id?.startsWith("lyria-")||id?.startsWith("elevenlabs"))return "cloud"
        return ({"flash":"zap", "turbo":"gauge", "xl-sft":"gem", "sft":"layers", "xl-turbo":"rabbit"})[id] || "file-audio"
    }
    function modelColor(id) {
        if(id==="podcast"||id==="kokoro")return active
        if(id==="chatterbox")return blue
        if(id==="qwen")return orange
        if(id==="flux")return pink
        if(id==="qwen-image")return blue
        if(id==="dj-mix")return active
        if(id==="minimax")return active
        if(id==="minimax-gguf")return green
        if(id==="gguf-turbo")return blue
        if(id==="gguf-sft")return pink
        if(id==="gguf-xl-sft")return active
        if(stableAudio(id))return id==="sa3-small"?orange:blue
        if(id === "flash") return orange
        if(id === "xl-sft") return active
        if(id === "turbo") return green
        if(id === "xl-turbo") return blue
        if(id === "sft") return pink
        if(id==="ace-hermes")return green
        if(id?.startsWith("ace-cloud"))return orange
        if(id?.startsWith("lyria-"))return blue
        if(id?.startsWith("elevenlabs"))return active
        return muted
    }
    function stage(id) {
        if(id==="artLoading")return qsTr("Loading artwork model")
        if(id==="artDrawing")return qsTr("Drawing cover")
        if(id==="artDecoding")return qsTr("Finishing artwork")
        return ({"connecting":qsTr("Connecting"),"cloudRender":qsTr("Cloud render"),"download":qsTr("Downloading"),
            "levels":qsTr("Measuring tracks"),"mixing":qsTr("Mixing DJ set"),"needsTracks":qsTr("Needs tracks"),"shortSet":qsTr("Needs tracks"),
            "loading":qsTr("Loading model"),"checkpoint":qsTr("Loading checkpoint"),
            "language":qsTr("Loading language model"),"reference":qsTr("Preparing reference"),"planning":qsTr("Planning"),
            "composing":qsTr("Composing"),"decode":qsTr("Decoding audio"),
            "diffusion":qsTr("Rendering"),"encoding":qsTr("Encoding audio"),
            "saving":qsTr("Saving"),"complete":qsTr("Complete"),"failed":qsTr("Failed"),
            "queued":qsTr("Waiting"),"canceling":qsTr("Canceling"),"canceled":qsTr("Canceled")})[id] || qsTr("Preparing")
    }
    function clone(object) { return JSON.parse(JSON.stringify(object)) }
}
