# Local models

Open **Settings → Local models** with **Ctrl + Alt + M**, or click the model count in the sidebar. You can use the library, local playback and cloud features with no local music models installed.

1. Pick **Music models**, **Speech engines** or **Artwork models**. Each tab remembers its search and filter while Settings is open. **Works on this device** shows models that pass the current hardware and tool checks, including options you can download. Choose **All models** to see why others are unavailable.
2. Search by name, ID, voice, vendor or backend. The filter lists detected GPU options before **CPU**. An NVIDIA card can offer both **NVIDIA · CUDA** and **NVIDIA · Vulkan**. AMD and Intel cards use Vulkan. Options are dimmed when a driver was not detected or no model in the current category supports that option. You can still search **All models** offline, including models for other hardware. Filtering never changes the selected device or starts a download.
3. Use **Save and rescan** after changing the models folder or device. Select a download to check missing weights, space, prerequisites and **Model terms**. After confirmation, Gen Tracks checks each file before enabling the model. You can follow progress in the sidebar. For an enabled music model, **Use** selects it in Studio.
4. In Studio, select the model, set the duration and choose the number of tracks. **Ctrl + M** opens model settings. **Ctrl + Enter** queues takes one at a time. **Ctrl + 3** shows progress and resource usage.

Turning a music model off hides it from new generations in this library. Installed files, recipes, completed music and queued songs stay in place. Switch it on again to use it immediately. Local models run on demand. The switches do not preload weights into GPU memory.

Choose **Artwork models** to set up **FLUX.2 klein 4B** (the default, 5.29 GB) or **Qwen-Image** (18.00 GB). Each has its own switch. Both use the built-in Vulkan and CPU engine. Disabling an artwork model cancels its pending covers. The [cover art guide](artwork.md) explains custom images, automatic generation, the hardware test and where to find full-resolution PNGs.

For [stem separation](manual.md#separate-vocals-and-instruments), select a recording and press **Ctrl+Shift+S**. **Hybrid Demucs** can set up its own CPU runtime and a verified 335 MB checkpoint. A compatible ACE-Step environment can also provide CUDA.

If **Lyria 4** is the only choice under **Reference audio**, select **Local models** to see compatible ACE-Step models. Enable one or download its weights, then choose **Use reference**. **Extend or replace** also offers Stable Audio 3 for instrumentals. It opens a list of models that support section editing when none is active. Your selected section stays in place during setup.

## Model controls

Open **Queue → Model controls** with **Ctrl+3**, or use a model’s controls in **Settings → Local models**. Choose an installed, enabled music model. The switch controls availability for future work. Use the buttons to manage the worker that uses memory.

![Model controls showing worker status and GPU memory](model-controls.png)

- **Start** prepares the model without generating a track. Python ACE workers can stay warm for up to two idle minutes. Starting another model releases the first one after confirmation. A normal batch releases its worker when the queue finishes.
- **Stop** releases the worker. During generation, confirm to cancel the current take and pause the queue. The recipe remains available for retry.
- **Restart** reloads an idle model. During a take it discards that take’s progress and starts it again with the same settings and seed. Other waiting tracks retain their order.

MiniMax Music 3 prepares its encoder. GGUF music models check the device and verify the weights. All load the remaining stages with the take. These controls only manage this library’s music workers. They leave other applications alone. [Podcast](podcasts.md) speech and artwork workers exit after each task.

Enabling several models makes them available for selection. Music, speech and artwork share one render lock per library. When the queue switches models, it releases the previous music worker before checking memory for the next take. Automatic artwork waits for music to finish. Separate libraries and other applications can still compete for the same GPU.

Choose [Title writer](manual.md#track-titles) or [Prompt writer](manual.md#write-a-prompt-or-draft-lyrics) in **Settings → General** to set up a local writer for Studio. Studio and Podcast can reuse the same installed files. Each has its own model selection.

Open **Podcast → Script → Local models** to [set up a script writer](podcasts.md#local-script-writers) or manage an Omarchy text service. Gen Tracks starts its own writer for a single draft. It holds the same render lock as local music and speech until the writer exits, including after **Stop** or a failed draft. If a music model is already warm, release it with **Stop** in Model controls before drafting.

## Checking model memory

On Linux with cgroup v2, Gen Tracks checks the app’s memory limits and those of its parent groups. The available RAM estimate takes the smaller of host memory and the remaining allowance, including the throttling threshold. Cold file cache counts as reclaimable.

**App memory limit** means the computer has enough free RAM for the loading estimate, but the app’s allowance is smaller. Open **Local models** for the limit, remaining render memory and estimated loading size. Check the launcher or service settings, including `MemoryHigh` and `MemoryMax`, before retrying. Selecting another GPU cannot increase this allowance.

Gen Tracks leaves the larger of one eighth of available RAM and the app’s current resident memory for playback and other work. For music and artwork it uses the largest file in the pinned weight list to estimate how much system RAM loading may need, even with a dedicated GPU. CPU generation and shared graphics also have to meet the model’s RAM requirement below. Longer renders and other programs can change what fits.

On a systemd desktop with a user manager and an unrestricted launch unit, Gen Tracks starts local music, cover and voice engines in a separate scope. The memory budget applies to the worker and its helpers together. When the launcher already limits CPU or memory, the worker stays inside that unit. On systems without a user manager, the app uses the existing process group and memory checks. These checks can stop a worker as available RAM runs low, but cannot prevent every sudden allocation.

Open **Queue** with **Ctrl + 3**. Each active model has a row showing the process ID (PID) and memory for its entire group, including helper processes. When Python ACE-Step runs with language model planning, the checkpoint and its 5Hz model share a process. The row shows both names and their combined memory. **Model memory** displays the language model architecture, such as Qwen3, when the installed checkpoint declares it. Turning off planning still leaves the text encoder in the ACE-Step worker until that session ends.

- **Local models idle** means Gen Tracks found no active model workers for this library. **Refresh resources** takes another reading. The GPU meter above the row also includes other applications.
- **Pause queue** lets the current take finish, then unloads its model. To stop sooner, cancel the current take after pausing. Canceling alone allows the next waiting job to start.
- Python ACE keeps the model in memory for consecutive takes with the same checkpoint and planning setting. An empty or paused queue, cancellation, failure, a model change or a local DJ mix ends that session. MiniMax, Stable Audio 3 and GGUF ACE-Step run once per take. Local prompt writing, tagging and stem separation run once per request.
- A window that you close with **Finish and quit** continues its work in the background. Open Gen Tracks again to follow the same queue.

Click the information button beside the model to see each process and its memory use. For a terminal check, run `gen-tracks resources --json`. An empty `workers` array means idle. Each entry includes `model`, optional `language_model`, the leader `pid`, a breakdown by `processes`, and `ram` and `vram` in bytes. Linux proportional set size (PSS) divides shared memory among the processes using it. VRAM comes from NVIDIA compute allocations on GPU 0 or the resident VRAM reported by a Linux DRM driver such as AMDGPU. A dash means that the driver did not provide a reading.

**Model controls** shows how much GPU memory the driver currently reports as free. The same device readings appear in `gpu.free`, `gpu.used` and `gpu.total` in MiB. Free and used memory can add up to less than the total because the driver reserves some space. A missing free-memory reading appears as **Unavailable** in the app and `null` in the command output. The top-level `free` field measures disk space in bytes.

After a render, Linux may keep model files in its disk cache. Use `available` in bytes or the **available** column of `free -h` to see usable RAM. The kernel reclaims file cache when programs need the space. Gen Tracks leaves independent services such as Ollama and shared ACE servers alone.

## Which model to choose

| CLI ID | Weights for a fresh install | Duration | Use |
|---|---:|---|---|
| `minimax` | 8.63 GB | 10–300 s | MiniMax Music 3 with a W4A8 text encoder and INT8 diffusion |
| `minimax-gguf` | 8.76 GB | 10–300 s | MiniMax Music 3 with a built-in Vulkan and CPU engine and quantized weights |
| `gguf-turbo` | 4.38 GB | 10–600 s | ACE-Step Turbo GGUF with eight steps by default |
| `gguf-sft` | 4.38 GB | 10–600 s | ACE-Step SFT GGUF with adjustable guidance and 50 steps by default |
| `gguf-xl-sft` | 10.88 GB | 10–600 s | ACE-Step XL SFT GGUF with a 4B planner and adjustable guidance |
| `sa3-small` | 2.28 GB | 10–300 s | Stable Audio 3 Small Music for instrumental sketches |
| `sa3-medium` | 5.75 GB | 10–300 s | Stable Audio 3 Medium for instrumentals |
| `flash` | 8.60 GB | 10–600 s | ACE Music Flash with optional preview during synthesis |
| `turbo` | 7.71 GB | 10–600 s | ACE-Step with a fast default of eight steps |
| `sft` | 7.71 GB | 10–600 s | ACE-Step with adjustable guidance |
| `xl-turbo` | 25.25 GB | 10–600 s | Larger ACE-Step checkpoint with eight steps by default |
| `xl-sft` | 25.25 GB | 10–600 s | Larger ACE-Step checkpoint with adjustable guidance |

The four Python ACE-Step choices share a runtime, audio decoder and text encoder. Turbo and SFT use the 0.6B planning model. Both XL variants use the 1.7B planner. All four and the three ACE-Step GGUF models support **reference audio**, **Extend** and **Replace section**. Both Stable Audio 3 models can extend or replace an instrumental section. They use the existing recording as context for the edit. Separate style references still require ACE-Step.

### Built-in engines

Gen Tracks includes the inference code for six GGUF music models and both artwork models. **Download and enable** retrieves only missing weights. Gen Tracks checks each file against its pinned size and SHA-256 before publishing it and verifies the weights again when a worker starts. Once cached, generation works offline.

Under **Built-in engines**, **Automatic** prefers a dedicated Vulkan GPU with enough free memory. Next it tries shared graphics with enough available system RAM, then CPU. If you already have the MiniMax GGUF CUDA runner on NVIDIA, Automatic uses it first when it fits. A new MiniMax GGUF install uses the built-in engine.

The selection is specific to each model. Among GPUs of the same type the app tries the one with the most free memory first. An external GPU and a dedicated laptop GPU can both appear as dedicated devices. The order estimates which device can fit the model. It does not measure rendering speed.

On a laptop with a 6 GB RTX 3060 and Intel graphics, Stable Audio 3 Small can use the RTX when 4 GiB is free. Stable Audio 3 Medium needs 8 GiB on the GPU. If Automatic offers another device, review the reason and select **Continue** or **Choose device**. Cancel leaves the request unsubmitted.

Choose **Vulkan** to require GPU acceleration or pick a specific card by name. A card with shared memory uses system RAM. Choosing **CPU** bypasses graphics acceleration for built-in engines. Select **Save and rescan**. Gen Tracks checks the device again when the worker starts. A pinned device that is missing or too full gives an explanation. Switch to Automatic or free memory and rescan. These settings leave Python CUDA engines, speech and cloud services independent.

If a device check fails before generation, **Local models** shows the reason. Check the available memory, choose another device or use **Rescan devices**. A pinned GPU stays pinned even when another device has enough memory. If `GEN_TRACKS_BACKEND` or `GEN_TRACKS_GPU` is set, the dialog identifies the environment settings that take priority.

Open **Queue** to see the worker’s device during a render. The **Model controls** panel follows the selected model. In terminal output, `hardware` lists supported targets, `compatible` reports current checks, `busy` marks memory pressure and `ready` reports installed files. For built-in models, `minimumVram`, `minimumRam` and the loading estimate `stagingBytes` are in bytes. An optional `device.fallback` explains a skipped GPU. A busy GPU does not require reinstalling the model.

| Model | Available Vulkan memory | Available RAM for CPU |
|---|---:|---:|
| MiniMax Music 3 GGUF | 7,500 MiB | 12 GiB |
| ACE-Step Turbo and SFT GGUF | 5 GiB | 8 GiB |
| ACE-Step XL SFT GGUF | 9 GiB | 12 GiB |
| Stable Audio 3 Small Music | 4 GiB | 6 GiB |
| Stable Audio 3 Medium | 8 GiB | 12 GiB |
| FLUX.2 klein 4B | 3 GiB | 10 GiB |
| Qwen-Image | 3 GiB | 24 GiB |

These thresholds estimate whether a short job fits. GPU workers can also use system RAM. Prompt length, track length and other programs affect memory use. Try a 10-second take first. CPU rendering can take hours on long tracks. Watch progress and elapsed time in Queue. A built-in render can continue beyond two hours while it advances. Stop or cancel it from the app at any time.

### ACE-Step GGUF

Choose **Turbo GGUF** for a quick take or **SFT GGUF** to adjust guidance. Both generate from text and share a Qwen3 text encoder, a 0.6B planner and an audio decoder. After one is installed, the other needs only its 2.55 GB diffusion model. **XL SFT GGUF** shares the encoder and decoder and adds a larger diffusion model and a 4B planner. It needs another 9.76 GB after either smaller model. Planning is optional.

These models produce 24-bit stereo FLAC at 48 kHz. For a new arrangement you can supply a local reference. To change part of a recording, open **Extend or replace**. The same cached models also support [prompt and lyric writing and audio tag suggestions](manual.md#write-a-prompt-or-draft-lyrics).

### Stable Audio 3

Select **Instrumental** and choose **Small Music** or **Medium**. Both use eight sampling steps by default and produce 24-bit stereo FLAC at 44.1 kHz. The text encoder and vocabulary are shared. Setting up both takes 6.89 GB in total. The denoiser and audio decoder use F16 weights. The text encoder and conditioner use F32.

Describe the groove and how it changes. Tempo and key guide the model through the prompt. The actual recording can vary. Keep model, duration and seed fixed to compare two prompts. Changing the duration can change the whole arrangement. To preserve a take and add more music, use **Extend ending** with an ACE-Step model.

### MiniMax GGUF on Vulkan or CPU

**MiniMax Music 3 GGUF** uses five model files totaling 8.76 GB. It shares the same controls as the Python version.

### MiniMax Music 3

Choose **Instrumental** or supply lyrics and a vocal language. The model uses your prompt, genre, tempo and key as guidance. An instrumental gets section markers based on the target length. The two MiniMax implementations use the same controls and separate saved defaults.

- **Fill requested duration** keeps the model generating an instrumental through the target, trims the codec output and fades the last half-second. It is on by default. Turn it off to allow the model to finish early. Vocal takes always permit a natural ending.
- **Inference steps** controls diffusion work. Start with 30. **Prompt guidance** and **Language model guidance** start at 1.7. **Top K** starts at 50.
- Use a fixed seed for related comparisons. Different implementations can produce different results with the same seed. Each take starts a separate process and releases GPU memory when it finishes.

Both engines output 44.1 kHz stereo FLAC. Try a 10-second test before queuing a long batch. Start with `minimax` on an 8 GB NVIDIA card. The GGUF build can use nearly the entire card on a long track and may spill into system memory. Close other GPU workloads if a render runs out of memory. Duration, prompt length, settings and other applications all affect performance.

### Five-minute test on an RTX 3070 Laptop GPU

Both variants completed a 300-second instrumental on an 8 GB RTX 3070 Laptop GPU with 64 GB of system RAM. Each used the same prompt, 90 BPM, D minor, 30 steps, guidance of 1.7, Top K of 50 and **Fill requested duration**. The seeds differed. These were separate runs with the desktop active.

| Engine | Time from queue start through saving | Peak device memory sampled | Decoded frames per channel |
|---|---:|---:|---:|
| MiniMax Music 3 | 14 min 56 s | 7,271 MiB | 13,230,000 |
| MiniMax Music 3 GGUF | 16 min 51 s | 7,819 MiB | 13,230,000 |

Each row represents one run. Both files decoded fully at 44,100 Hz with audio in the last 30 seconds. The timings include loading the model and exclude first-time setup. Memory readings came from `nvidia-smi` every two seconds and include other applications. Leave extra room for longer prompts and other GPU work.

## Setup and storage

On x86-64 Linux, built-in engines use `python3`, `curl`, FFmpeg and `timeout`. The Python music models also require Git and a CUDA-capable NVIDIA GPU with a working driver and `nvidia-smi`. [Speech engines](podcasts.md#choose-the-voices) use private Python environments and can run on CPU. Setup needs internet access for missing files and packages.

New GGUF music, artwork, stem separation and speech installations default to `$XDG_CACHE_HOME/gen-tracks/models/` or `~/.cache/gen-tracks/models/`. The subfolders are `minimax-gguf/weights/`, `ace-gguf/weights/`, `stable-audio/weights/`, `artwork/sd.cpp/`, `htdemucs/` and `speech/<engine>/`. Clearing this cache requires restoring or downloading the files again. A custom models folder, explicit `GEN_TRACKS_MODELS` or existing installation keeps the family under `Gen-Tracks/` in the models folder. Other music runtimes default to `~/Models/Gen-Tracks/`.

Artwork setup checks for matching files in `sd.cpp/` under the models folder, in the ACE Flash `models/sd.cpp/` folder and in the Hugging Face cache. Reuse requires a matching checksum.

- **Python runtimes** use `uv`. Gen Tracks uses an installed copy when possible. Otherwise it verifies a pinned Linux x86-64 wheel and unpacks a temporary executable. Each family has a private virtual environment.
- **Flash** also needs Cargo and a C compiler to build its CLI. The installer checks the Rust toolchain under `$CARGO_HOME/bin` or `~/.cargo/bin` if the desktop launcher cannot find it.
- **Disk space** is shown in decimal GB. Setup reserves an estimated 12 GB per new Python music runtime in addition to the weights. Built-in engines need only the missing weights. Package caches, temporary build files, output audio and repairs can need more space. Check both the model drive and the drive containing your home directory.

Choose a trusted local directory. Models with separate runtimes run downloaded inference code with your user permissions. Setup never installs a system driver. Each managed directory has an ownership marker. Setup refuses an unrelated nonempty directory.

### Existing files and recovery

- Gen Tracks uses compatible existing `ACE-Step-1.5/` and `ACE-Music-V1-Flash/` installations directly. See the [folder layout](manual.md#local-models-and-storage). It leaves these installations alone when creating a managed runtime.
- Setup looks for candidate files in the Hugging Face hub cache, existing ACE checkpoint folders, `MiniMax-Music3/`, `MiniMax-Music3-GGUF/` and `ComfyUI/models/` under the model folder. It also recognizes the catalog's GGUF files and ComfyUI's `text_encoders/`, `diffusion_models/` and `vae/` directories directly under the model folder. File names and sizes must match the catalog. A verified cache hit saves bandwidth and gets an independent copy. A different quantization needs its own compatible weights.
- Stop a transfer with the square button. Reopen the same model to continue. Partial downloads use `.part` files. Setup checks size and SHA-256 before moving a download into place. A failed hash check discards that partial download.
- **Repair** appears when a managed installation loses a required file or a model file changes after setup. It rechecks the selected weights and replaces damaged files. Ordinary scans check the expected layout, file sizes, timestamps and executables. They skip the expensive full hash pass. A successful scan alone cannot guarantee sufficient VRAM or a working driver.
- If a build or download fails, review the message in **Local models**, resolve the listed issue, rescan and select the model again. Keep other installers out of the same folder while setup runs. Gen Tracks does not fall back to a paid service.

## Command line

```sh
gen-tracks models list --json
gen-tracks models list --compatible
gen-tracks models list --device cpu,amd --kind music
gen-tracks models list --device nvidia --kind artwork
gen-tracks models list --kind speech --query Serena
gen-tracks models list --kind stems
gen-tracks models install htdemucs
gen-tracks models install sa3-small
GEN_TRACKS_BACKEND=vulkan gen-tracks generate "Progressive house with a rolling bass and a bright arpeggio" --model sa3-small --bpm 124 --seconds 60 --seed 310
gen-tracks models install minimax-gguf
GEN_TRACKS_BACKEND=cpu gen-tracks generate "Quiet instrumental with soft piano" --model minimax-gguf --seconds 10
gen-tracks models install minimax
gen-tracks models disable minimax
gen-tracks models enable minimax
gen-tracks generate "Warm keys, brushed drums and a rising instrumental refrain" \
  --model minimax --seconds 300 --count 2 --seed 422 \
  --settings '{"steps":30,"lm_guidance":1.7,"guidance":1.7,"top_k":50,"fill_duration":true}'
```

`models list` covers music, artwork, speech and stem separation. `--device` (alias `--hardware`) matches any of the selected targets. `--query` (alias `-q`) requires every search word. `--compatible` limits results to models that pass checks on this machine. Use `GEN_TRACKS_BACKEND=auto`, `vulkan` or `cpu` to override the saved built-in engine choice for one process. To pin one GPU, find its `pci` value in `gen-tracks check --json` under `status.gpuDevices`. Supply that value as `GEN_TRACKS_GPU`, or use the device ID such as `Vulkan0` if PCI information is unavailable. Ordinals may change after a driver update. An explicit CPU override takes precedence.

```sh
gen-tracks check --json
GEN_TRACKS_GPU=Vulkan0 gen-tracks models list --kind music --compatible --json
GEN_TRACKS_BACKEND=cpu gen-tracks models list --kind artwork --compatible --json
```

- `kind` and `hardware` describe the catalog entry. `compatible`, `device`, `deviceError` and `requires` report local checks. Device memory is in bytes.
- `ready` describes the installation. `enabled` indicates availability for new jobs. `weightBytes`, `downloadBytes`, `cachedBytes`, `spaceNeeded` and `spaceFree` describe setup.
- `models install ID` sets up a voice engine, downloads Hybrid Demucs weights or installs and enables a music or artwork model. `models enable ID` never initiates a download.

## Sources and terms

The [Gen Tracks license](../LICENSE) covers the app. Each separately downloaded runtime and model has its own terms. Check the upstream model card and license before using or redistributing a model. The repository contains setup code and file manifests. The weights stay outside Git.

- [MiniMax-Music3](https://huggingface.co/MiniMaxAI/MiniMax-Music3) uses the [MiniMax Music 3 Community License](https://huggingface.co/MiniMaxAI/MiniMax-Music3/blob/main/LICENSE). The Python option uses the [neuregex W4A8 encoder](https://huggingface.co/neuregex/MiniMax-Music-3-w4a8-comfy) with [Comfy-Org diffusion and decoder files](https://huggingface.co/Comfy-Org/MiniMax-Music-3) and a headless [ComfyUI](https://github.com/Comfy-Org/ComfyUI) runtime.
- The native option uses [Serveurperso GGUF weights](https://huggingface.co/Serveurperso/MiniMax-Music3-GGUF), [minimaxmusic.cpp](https://github.com/ServeurpersoCom/minimaxmusic.cpp) and [ggml](https://github.com/ggml-org/ggml). The language model uses Q5_K_M, the depth decoder Q8_0 and the diffusion transformer Q4_K_M.
- Stable Audio 3 uses [Small Music](https://huggingface.co/thepatch/stable-audio-3-small-music-GGUF) or [Medium](https://huggingface.co/thepatch/stable-audio-3-medium-GGUF) with the [T5Gemma encoder](https://huggingface.co/thepatch/t5gemma-b-b-ul2-GGUF) and [sa3.cpp](https://github.com/betweentwomidnights/sa3.cpp/tree/f47c62c4720c8916ddd34be03b17453c40fc0147). Review the Stability AI Community License for [Small Music](https://huggingface.co/stabilityai/stable-audio-3-small-music/blob/main/LICENSE.md) or [Medium](https://huggingface.co/stabilityai/stable-audio-3-medium/blob/main/LICENSE.md) and [Gemma Terms of Use](https://ai.google.dev/gemma/terms).
- [ACE-Step GGUF weights](https://huggingface.co/Serveurperso/ACE-Step-1.5-GGUF/tree/666ac70204440867d8c01ba4b119cc79c95b370a) use [acestep.cpp](https://github.com/ServeurpersoCom/acestep.cpp/tree/dea01b490beb0a58dfd6d4b8d37bfb8392236176).
- [ACE-Step 1.5 weights](https://huggingface.co/ACE-Music/Ace-Step1.5) work with the [ACE-Step runtime](https://github.com/ACE-Music/ACE-Step-1.5). [ACE Music V1 Flash weights](https://huggingface.co/ACE-Music/ACE-Music-V1-Flash) use the [ACE Music runtime](https://github.com/ACE-Music/ACE-Music-V1-Flash).

## Maintaining the catalog

1. Add the model ID, display name and validation to [the domain](../src/domain.rs). Define its settings in [tuning](../src/tuning.rs), its runtime family, file groups and prerequisites in [models](../src/models/mod.rs), and its [hardware targets](../src/models/hardware.rs) and its capabilities in Studio.
2. Pin each model repository, full revision, relative path, size and SHA-256 in [catalog.json](../src/models/catalog.json). Keep shared assets in a common group. The desktop and CLI accept catalog IDs. Download URLs and commands come from the embedded app.
3. Pin downloaded runtime source revisions in [setup.py](../src/models/setup.py) and embedded GGUF engine revisions and archive hashes in [native/CMakeLists.txt](../native/CMakeLists.txt) and [ace.cmake](../native/ace.cmake). Review the source selection, build commands and local patches. The MiniMax Python patch frees prompt embeddings and moves completed conditioning frames to system memory. The native patch allows quantized attention caches and control over instrumental endings.
4. Rebuild the [Python dependency lock](../src/models/minimax-requirements.txt) with `uv pip compile --generate-hashes --no-annotate --no-header --python-platform x86_64-unknown-linux-gnu --python-version 3.13 --only-binary :all:` on a reviewed list of pinned dependencies. Test the result in a clean environment. ACE uses its upstream frozen lockfiles. Change the runtime or readiness marker version if existing installations need a migration.
5. Update the translations, tests and this table. Run `bin/test` for the offline suites. The [development guide](manual.md#development) includes opt-in tests for music, speech and covers. Use `python3 tests/render_minimax.py ./build/gen-tracks --model minimax-gguf --seconds 10 --count 2` with `GEN_TRACKS_BACKEND=vulkan` or `GEN_TRACKS_BACKEND=cpu` for a real render against an installed model. Add `--output /path/to/a/new/folder` to keep the isolated test library. Test 300 seconds before releasing changes to the duration or memory handling.
