# Changelog

[Gen Tracks](README.md) · [Signed builds](https://github.com/marcho78/gen-tracks/releases) · [Installation and updates](docs/install.md) · [Contributors](README.md#contributors)

Each tested push to `main` gets a unique build number. Multiple builds can share a version. The entries before 0.12.0 describe local development milestones.

## Unreleased

- Choose [Night Lights](docs/player.md#night-lights) in **Broadcast → Party mode** or press **F10** then **9** for a live fireworks show. Music cues blend Harbor Gold, Aurora Lake and Laser Festival. Select any of the three to stay there. The eight existing scenes keep their shortcuts.
- The broadcast picture follows the on-air mix and keeps its own scene selection even when you open Party mode privately for the first time.
- Expanded voice pads resize cleanly when you stop the last video feed and keep Icecast live.
- In Studio, open **Batch** to choose **Variations**, [**Collection** or **Album**](docs/manual.md#plan-a-collection-or-album). Plan 2–100 distinct songs in one genre, adjust diversity and review each title, prompt, tempo and key before generating.
- Choose Instant, a local writer or OpenRouter. Save a plan as a draft and generate into a new or existing playlist. Albums also get a shared album tag. The CLI supports `--plan` and `--from-plan` for edited song plans.
- Reopening a library keeps waiting renders and covers paused until you choose **Resume queue**. Another window can still follow an active render.
- Auto DJ and library analysis now reuse the same FFT plan across tracks.
- Built-in models show their selected device and explain fallbacks. A failed hardware check pauses the queue without losing the take. Local workers also check system memory limits when using a dedicated GPU.
- Local model filters pair GPU vendors with CUDA or Vulkan, list detected options first and dim unavailable choices for music, speech and artwork.
- Switch between Music, Speech and Artwork in the same Settings panel. Each tab keeps its own search and filter. Partial downloads show both the remaining size and the total.
- Interface zoom responds faster across Studio, the library, Podcast and Broadcast. Closed dialogs pick up the new size when opened.
- The [Broadcast preview](docs/broadcast.md#choose-the-picture) fits above the player in short windows. Zoom and pan Party mode, Radio and Cover locally without changing the outgoing picture.
- Small windows and enlarged text keep Media manager filters, podcast voice fields, queue actions and dialog controls within reach.

## 0.16.0 · 2026-12-31

### Run a live show

- Open **Broadcast** with **Ctrl+9**. [Add an entire playlist](docs/broadcast.md#build-your-broadcast-queue), a song or a speech recording to the show. Drag to reorder, choose **Play next** or clear upcoming tracks without interrupting the current song. The queue has its own Auto DJ, loop and playback controls.
- Audition another track in **Private preview** while the show continues. To hear the preview alone, mute **Monitor**. [On air](docs/broadcast.md#set-your-levels) controls what listeners hear. The two levels are independent.
- Choose a monitor output or follow the system default. Changing or disconnecting headphones leaves the broadcast running. Check stereo peaks before going live, lock the mix and optionally turn on automatic leveling. A limiter and silence alerts help catch problems.
- [Mix a microphone or desktop audio](docs/broadcast.md#talk-over-music) into the show. Choose one app or all other apps. Use **Ctrl+Shift+B** to mute or unmute an enabled microphone.
- Lower the music automatically when you speak, hold **Talk over** for a quick announcement or tap to keep the music low. **Ctrl+Shift+H** toggles it. Set the music level from 0% to 100%, click the percentage for exact dB control, and adjust sensitivity and fade timing in **Inputs**.

### Voice-overs and video

- [Save a voice-over](docs/podcasts.md#save-a-voice-over) with Kokoro, Qwen3-TTS or Chatterbox. Preview recordings privately, trigger them from [soundboard pads](docs/broadcast.md#play-a-voice-drop) or queue a clip after the current song.
- [Place speech in a playlist](docs/auto-dj.md#place-voice-overs-in-a-playlist) over a song’s intro or outro, or between tracks. Placements follow the song during regular playback and Auto DJ.
- [Stream a local MP4](docs/broadcast.md#stream-an-mp4) to YouTube and X. Loop, seek, fit or crop the video and optionally include its soundtrack in the mix sent to every destination.

### Studio writing tools

- [Enhance a prompt](docs/manual.md#write-a-prompt-or-draft-lyrics) for the selected music model with an installed writer or an approved OpenRouter request. Compare the result with your original and edit it before applying.
- [Name each take](docs/manual.md#track-titles) using its prompt, lyrics or DJ set notes. Choose **Auto**, a local writer, OpenRouter or **Instant** in **Settings → General → Title writer**. Review names before generating or rename existing songs in bulk and undo the whole edit at once.

### Installation and updates

- Click the [update notice](docs/install.md#updates) in the sidebar to download a verified build or restart when it’s ready. Gen Tracks checks for live broadcasts, playback, unfinished tasks and unsaved settings before restarting.
- Choose **Settings → About → Update channel** to [join Beta](docs/install.md#update-channels). Stable remains the default. Switching back to Stable stops future beta downloads and keeps the current build until a newer Stable release arrives.
- [Run or install Gen Tracks with Nix](docs/install.md#nixos-and-nix) on x86_64 Linux. The flake and devenv share the same CPU and Vulkan package. Thanks to [Logger (@i-am-logger)](https://github.com/i-am-logger) for [PR #2](https://github.com/marcho78/gen-tracks/pull/2).

## 0.15.0 · 2026-12-30

Thanks to [Logger (@i-am-logger)](https://github.com/i-am-logger) for [PR #1](https://github.com/marcho78/gen-tracks/pull/1). Find contributor credits in **Settings → About**.

### Studio

- Classic stays the default. Press **Ctrl+.** to choose Compact for a slim sidebar or Adaptive for automatic scaling. Studio now scales to fit windows as small as 600 × 440. Set [Interface size](docs/manual.md#appearance) in Appearance or zoom with Ctrl + − and Ctrl + +. The model picker follows window resizing, and track notifications wait until you close the menu. Compact menus keep library and playback actions within reach.
- [Broadcast setup](docs/broadcast.md) shows when the desktop keyring is unavailable. Use credentials for this session or retry a partial lookup without losing configured destinations.
- The [DJ set planner](docs/dj-sets.md#how-timing-works) shows the planned length of individual tracks alongside the total mix length before you start rendering.
- [Extend a short track to five minutes](docs/manual.md#extend-or-regenerate-a-section) with Stable Audio 3. Insert new music before an existing fade and keep the original ending in a separate version.

### Local models

- [Separate stems](docs/manual.md#separate-vocals-and-instruments) can install a private CPU runtime and verify the Hybrid Demucs checkpoint. Existing compatible ACE-Step installations still work.
- Search [music, artwork and speech](docs/local-models.md) offline by model or voice name. **Works on this device** checks current hardware and tools. Browse CPU, AMD, NVIDIA, Vulkan or CUDA support in Settings or with `gen-tracks models list --device cpu,amd`.
- Added built-in CPU and Vulkan engines for Stable Audio 3 Small Music and Medium, ACE-Step Turbo, SFT and XL SFT GGUF, MiniMax Music 3 GGUF, FLUX.2 klein and Qwen-Image. Built-in music engines preserve floating-point audio until 24-bit FLAC encoding.
- ACE-Step GGUF supports local references, section edits, prompt enhancement, lyric drafts and audio tags. Both Stable Audio 3 models can continue an instrumental or replace a section. Studio flags conflicting genres before generation. Local prompt suggestions retain a single explicit BPM.
- Reference audio and section edits link directly to compatible ACE-Step models. Auto DJ explains when a second song is needed. Tempo analysis checks for beats between strong accents to reduce half-time readings.
- New GGUF, artwork and speech downloads use the user cache by default. Setup verifies SHA-256 hashes and preserves existing installations and custom locations. Speech engines use private Python environments with CPU packages on systems without CUDA.
- Automatic prefers a suitable dedicated GPU. Pin a physical Vulkan device in Local models. Queue shows the active device and distinguishes shared memory. Existing MiniMax CUDA runners appear in CUDA search results.
- Music workers check available memory before loading. Speech setup uses GPU capacity, with per-job CPU fallback and an **Enable CUDA** option for older CPU-only installations.
- A missing CPU instruction now identifies the [portable source build](docs/install.md#build-from-source). Built-in MiniMax reports individual diffusion steps. A render making progress can continue beyond two hours.

## 0.14.0 · 2026-12-27

### Installation

- Added [copyable install and uninstall commands](docs/install.md) and a [plain-text agent guide](docs/install-agent.txt). Setup supports `--json` and anonymous downloads for public releases. Invited testers can still use GitHub CLI.
- Fixed public installs and updates when GitHub sends a redirect page larger than the release signature. Gen Tracks still verifies the 64-byte signature before installing.

### Local podcast writers

- Choose [Neutrino-2, Gemma 4 E4B, Qwen3 4B, Qwen2.5 VL 7B or Llama 3.2 3B](docs/podcasts.md#local-script-writers) in **Podcast → Script → Local models**. Installed Omarchy text services appear in the same list.
- See the model size and terms before setup. Repair damaged weights from the writer dialog. Compatible Qwen files already installed for artwork can also write text.
- Save a context size with the episode or let Auto choose 16K or 32K. Neutrino also offers 64K on NVIDIA CUDA.
- Each managed writer exits on completion, cancellation or failure. Gen Tracks releases the render lock after the worker stops so music and speech can use the GPU.
- Added command-line discovery and installation, updated Help in three languages and documented setup and recovery.
- Added a [Podcast chapter to the setup tour](docs/install.md#your-first-session). Open the writer and voice settings or jump straight into the editor. Previously saved tours resume on their original chapter.

### GPU memory

- Model controls and memory errors show the driver's free VRAM reading. Small amounts appear in MiB and the reading refreshes even when the queue is paused. The command line exposes the same value in `gpu.free`.
- A script writer that runs out of GPU memory now names the writer and explains how to reduce its context.

## 0.13.0 · 2026-12-27

### Podcasts and radio shows

- Open [Podcast](docs/podcasts.md) with **Ctrl+0**. Start with an idea, a script or existing recordings. Set up one to three hosts and preview local Kokoro, Qwen3-TTS and Chatterbox Turbo voices.
- Choose an Omarchy model, Ollama, a local endpoint, OpenRouter, Claude Code, Codex, Gemini CLI or Antigravity for drafting. Review articles, feeds, NewsAPI or Tavily sources and citations before recording.
- Arrange dialogue, music and station IDs. Place speech after a song or over the intro or outro. Adjust the pause and music level under the voices.
- Save a continuous FLAC, individual speech clips, playlist, transcript and editable project. Filter [Media manager](docs/media-manager.md) by Music, Speech or Shows. Change the media type of one or several files.

### Studio and queue

- [Seed choices](docs/manual.md#seeds-and-saved-prompts) include Random, Fixed and Sequence for local music and DJ sets. Artwork, Qwen and Chatterbox also offer random or fixed seeds. Saved prompts remember the choice.
- Search saved prompts with **Ctrl+F**. Combine keywords with genre and model filters.
- Start, stop or restart a local music model from [Model controls](docs/local-models.md#model-controls). A memory failure pauses waiting tracks immediately. Failed jobs show a short explanation, recovery actions and expandable diagnostics.
- [Clear selected queues and logs](docs/manual.md#queue), including pending covers, playback, error details, listening dates and finished local API usage. Clearing error logs preserves retry links.
- Updated the setup tour, English, Arabic and Danish help, CLI and keyboard guide.

### Verification

Tested all three speech engines on CPU, a local Ollama writer and a public RSS feed. Account-based writers, paid research services and Flash startup failure scenarios used isolated test doubles. The automated mix checks measure voice placement, volume reduction and recovery.

## 0.12.0 · 2026-12-27

### Getting started

- A six-step setup tour offers local models, cloud accounts and music imports. It covers Studio, the library, players, mixing, broadcasting and preferences. New users can skip it, resume later or replay with **Ctrl+Shift+F1**.
- **Help** opens a searchable offline feature guide with **F1**. **?** opens the [keyboard reference](docs/help.md#keyboard-shortcuts), including shortcuts specific to each player, dialog and mode.
- The sidebar identifies Gen Tracks by DevsecAI. **Settings → About** credits Martin M and links to DevsecAI, X and GitHub.
- The new tour, guides and settings are available in English, Danish and Arabic.

### Installation and maintenance

- Added signed x86_64 releases for Omarchy. The release job receives the exact tested application, signs its manifest and publishes it on GitHub.
- **Settings → About** shows the installed build, automatic update switch, check status and controls for pending updates. Updates take effect at a later startup after Gen Tracks closes.
- Added a per-user installer and uninstaller, recovery instructions, a screenshot tour and separate [contribution](CONTRIBUTING.md) and [security](SECURITY.md) guidance.
- Added tests for onboarding state, help search, shortcut coverage, release verification, replacement and removal. The upgrade check now covers libraries through 0.11.0.

## 0.11.0 · 2026-12-27

- [Auto DJ](docs/auto-dj.md) mixes existing playlists live using eight profiles, optional smart ordering, tempo and loudness matching and saved stems.
- Fixed playback controls and waveforms shifting when the clock changes.

## 0.10.0 · 2026-12-27

- [Broadcast](docs/broadcast.md) sends one program to Icecast, YouTube and X, separately or together. Choose radio layouts, Party mode, cover art or a selected screen or area.

## 0.9.0 · 2026-12-26

- Rebuilt six mini-player skins and added four cinematic Party mode scenes. Follow-up fixes on December 27 scoped title bar and frame removal to the mini window.

## 0.8.0 · 2026-12-26

- Added [mini-player themes, a live equalizer and Party mode](docs/player.md).

## 0.7.0 · 2026-12-26

- Added [local cover generation](docs/artwork.md) with FLUX and Qwen-Image, custom artwork and cover selection.

## 0.6.0 · 2026-12-26

- Added playlist destinations for generation, offline mixing of playlists, [bulk media management](docs/media-manager.md) and model memory readings.

## 0.5.0 · 2026-12-26

- Added [DJ sets](docs/dj-sets.md) with a prompt, section planning, a target duration, individual recordings and a continuous mix.

## 0.4.0 · 2026-12-26

- Added MiniMax Music 3, GGUF support and [managed local model setup](docs/local-models.md).

## 0.3.0 · 2026-12-26

- Added [cloud providers](docs/cloud.md), OpenRouter writing tools, desktop keyring integration and API usage history.

## 0.2.0 · 2026-12-26

- Added take review, albums, smart playlists, A/B listening, shortcuts, exports, backups and recovery.
- Added audio analysis, editing, ACE region changes, stem separation, lyric timing, full-screen playback and the mini player.

## 0.1.0 · 2026-12-25

- Introduced the local ACE studio, sequential generation, library, player, playlists and command line for Omarchy.
