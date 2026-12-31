# Gen Tracks studio manual

[Overview](../README.md) · [Setup](install.md) · [Help and shortcuts](help.md) · [Troubleshooting](troubleshooting.md) · [Release notes](../CHANGELOG.md)

| What would you like to do? | Start here |
| --- | --- |
| Make music | [First track](#make-a-track) · [Batch modes](#plan-a-collection-or-album) · [Track titles](#track-titles) · [Prompt tools](#write-a-prompt-or-draft-lyrics) · [Reference](#guide-a-new-track-with-a-recording) · [Queue](#queue) |
| Create a podcast or radio show | [Script, hosts and voices](podcasts.md) · [Save a voice-over](podcasts.md#save-a-voice-over) · [Episode files](podcasts.md#find-the-finished-show) |
| Host a live show | [Talk over music](broadcast.md#talk-over-music) · [Play a voice drop](broadcast.md#play-a-voice-drop) · [Playlist voice-overs](auto-dj.md#place-voice-overs-in-a-playlist) · [Stream an MP4](broadcast.md#stream-an-mp4) |
| Set up a model | [Local](local-models.md) · [Cloud and API usage](cloud.md) · [Artwork](artwork.md) |
| Organize recordings | [Playlists](#generate-into-a-playlist) · [Media manager](media-manager.md) · [Review and compare](#review-takes) |
| Edit | [Audio](#edit-audio) · [Extension and replacement](#extend-or-regenerate-a-section) · [Stems](#separate-vocals-and-instruments) · [Time lyrics](#time-lyrics) |
| Listen or perform | [Players and EQ](player.md) · [Auto DJ](auto-dj.md) · [Plan a DJ set](dj-sets.md) · [Broadcast](broadcast.md) |
| Manage your setup | [Storage](#local-models-and-storage) · [Backups](#library-backups) · [Command line](#command-line) · [Development](#development) |

![Gen Tracks Studio with the Copper Harbor playlist selected](studio.png)

## Make a track

Start with the [seven-step setup tour](install.md#your-first-session). It opens automatically for new libraries. Skip it, come back with **Ctrl+Shift+F1**, or import your own music with **Ctrl+O**. The **Podcast** chapter opens the script writer and speech settings for spoken shows.

In a short window, open **Library** (•••) in the sidebar for shortcuts such as **Saved prompts** and **Trash**. In a narrow window, **More options** (•••) on the player bar holds **Shuffle**, **Repeat**, **Mini player** and other playback controls. Hover over a model in the compact picker to see its details.

To generate music on your computer, press **Ctrl + Alt + M** to open **Local models**. Choose a model, review its download size and terms, then select **Download and enable**. Gen Tracks checks your existing files first. You can also [connect a cloud provider](#connect-a-cloud-provider).

1. Launch **Gen Tracks** from **Super + Space**. Press **Ctrl + N** and describe the music. For example, try *Soft electric piano, a loose halftime beat and brushed cymbals. Let the bass enter after a sparse intro.* Choose a title and genre, or leave them open.
2. Select a model and duration. **Ctrl + M** opens its settings. For local models, uncheck **Remember for this model** to tune only this draft. The sliders icon beside the duration opens the same controls.
3. Use **Ctrl + D** for tempo, key, target duration, a destination playlist and a starting seed for local models. For vocals, use **Ctrl + L** to enter lyrics and select a language. To [refine the idea for your model](#write-a-prompt-or-draft-lyrics), press **Ctrl + J**.
4. To make variations, set the count to 1–100 and press **Ctrl + Enter**. For distinct songs choose [Collection or Album](#plan-a-collection-or-album). A batch renders **one take at a time**. Each finished track is ready to play immediately. For local batches choose [random, fixed or consecutive seeds](#seeds-and-saved-prompts). Cloud batches ask for confirmation before the first take.
5. Click a cover to play, click a waveform to seek, or choose **Track info** from the track menu. **F2** opens its editor. Choose **Reuse prompt** to load a previous take's settings or click the bookmark to keep a named prompt.

## Plan a collection or album

Open **Batch** next to the track count in Studio. The button shows your current mode when you choose multiple tracks. In the smallest windows, look for the layers, playlist or disc icon beside the count.

| Mode | Best for | What goes into the queue |
| --- | --- | --- |
| **Variations** | Comparing different takes of one idea | 1–100 takes of the same prompt with your usual title and seed settings |
| **Collection** | Filling a playlist with different songs in a genre | 2–100 individual songs, each with its own prompt and title |
| **Album** | A record with a shared sound | 2–100 songs with an opening, a common palette and a finale. Finished songs carry the album title in their metadata. |

For example, choose **Deep House**, type *Sunlight through the windows of a moving train*, select **Collection** and set the count to **10**. If you only have a genre in mind, choose it and leave the prompt empty.

1. Choose your music model and duration per song. Leave **Tempo** and **Musical key** on **Auto** to vary them. An explicit tempo or key in Track details stays fixed across the plan. The planner also recognizes a single tempo such as *124 BPM* and a key such as *C minor* in your brief.
2. Click **Plan tracks** or press **Ctrl + Enter**. Name the collection or album. **New playlist** creates a playlist with that name when you queue the music. To append songs, select an existing regular playlist.
3. Move **Diversity** right for greater contrast in instrumentation, pulse, tempo and key. Move it left for closer arrangements. Each song gets a different musical direction even at the lowest setting.
4. Select **Instant** to plan locally without loading a model, an installed local text writer, or **OpenRouter** and a text model. For an external plan, review the request count and choose **Send to OpenRouter**. The name, prompt and musical direction go to the text model. The app excludes the lyrics and reference file. The service can charge for each group of up to ten songs, even if you stop before generation.
5. Choose **Create plan** for local planning. If a writer repeats a prompt or leaves it blank, the planner keeps that song’s original musical direction and marks the prompt **Instant**. This uses no extra requests. Select any song in the scrollable list or use the arrows to edit its title, prompt, BPM and key. **Save draft** lets you reopen the same plan with **Review tracks**. **Replan** offers to replace the songs. Changing the Studio brief, mode, model or count starts a new plan.
6. Choose **Generate** after review. Cloud music providers have a separate confirmation. The songs render one at a time and each finished track keeps its own prompt. There is no continuous mix. Use [Auto DJ](auto-dj.md) or [DJ sets](dj-sets.md) for continuous playback.

![Studio review with five individual Deep House songs and an editable prompt, tempo and key](batch-review.png)

For the most contrast, use **Random** seeds and avoid a very restrictive brief. The same lyrics, reference audio, model settings and duration apply to the whole batch. Each music model interprets the suggestions differently. Distinct prompts cannot guarantee distinct recordings.

### Review a plan from the terminal

The first command produces editable JSON locally, even before installing the audio model. The second uses the reviewed songs with the same music settings. It queues audio and creates the playlist.

```sh
gen-tracks generate "Sunlight through the windows of a moving train" \
  --model gguf-sft --genre "Deep House" --seconds 180 --title "Window Seat" \
  --mode collection --count 10 --diversity 80 --plan --json > songs.json

gen-tracks generate "Sunlight through the windows of a moving train" \
  --model gguf-sft --genre "Deep House" --seconds 180 \
  --from-plan songs.json --enqueue --json
```

Choose `--mode album` to also set the album tag, or omit `--mode` for ordinary variations. Add `--writer qwen3-4b` to the planning command for an installed local writer. Use `--openrouter MODEL_ID --allow-cloud` only for an authorized external text request. When a writer repeats an idea, `instant_prompts` lists the track numbers filled in locally, starting at 1. Loading `--from-plan` skips the writer. Pass `--playlist ID` when queuing to append to an existing playlist.

## Track titles

Leave the title blank in **Studio** to name each take when you choose **Generate**. Gen Tracks uses the musical idea, genre and any lyrics. A subject like *a riverboat crossing at midnight* or a short chorus gives the writer something specific to draw on. Your typed title takes priority. In a batch, a single typed name gets a take number.

In [Settings → General](writer-settings.png), select **Title writer** for song names. Pick a model, then choose **Use writer** to save it for this library. The **Prompt writer** directly underneath controls [Enhance](#write-a-prompt-or-draft-lyrics).

| Choice | What happens |
| --- | --- |
| **Auto** | Uses an installed local writer, preferring Qwen3 4B. Falls back to instant titles if no writer is ready, the device is busy or writing fails. Auto stays offline. |
| **Local model** | Choose a particular Qwen, Llama, Gemma or Neutrino writer. If it needs setup, review the download size and model terms, choose **Set up**, then **Use writer**. Local writers run once per batch and unload before music generation. |
| **OpenRouter** | Pick a text model or enter a model ID. Add your key in **Settings → Cloud**. Confirm each [text submission](cloud.md#use-openrouter-for-text) separately. Enhance follows this choice unless you set a separate prompt writer. Your podcast and music models stay the same. |
| **Instant** | Builds titles from lyric hooks, images in the prompt and musical details without loading a model. Very short prompts can result in numbered variations. |

![Title writer choices showing an installed Qwen writer, OpenRouter, Instant and available downloads](title-writer.png)

**Review before generating.** Enter a prompt, set **Tracks**, then choose **Suggest titles** beside the title field. You get editable instant suggestions first. Choose a writer for this batch and click **Suggest titles** or **Send to OpenRouter** for another pass. Edit any row, then choose **Use titles**. The approved names stay in your draft. Changing the track count clears a multi-title list. **Auto titles** clears it manually.

![Editing three titles for a single prompt in Studio](track-titles.png)

While automatic naming runs, **Use instant titles** skips the wait and continues. **Stop** cancels the operation and leaves the draft in place. In a [DJ set](dj-sets.md#review-and-generate), naming happens when you choose **Review set**. You can still change any title before creating the playlist.

**Rename existing songs.** Choose **••• → Suggest titles** on a generated song or playlist, or select songs in [Media manager](media-manager.md#edit-one-or-many). Compare up to 100 songs at a time, uncheck anything you want to keep and choose **Save titles**. This updates the library everywhere those tracks appear. It preserves the original prompts, files, embedded tags and playlist order. **Ctrl + Z** undoes the entire edit.

The command line uses instant titles by default. Specify `--title` when you need an exact name.

## Seeds and saved prompts

In Studio, choose **Track details** (**Ctrl+D**). The local music models and the DJ set planner offer three choices.

| Seed | When to use it | Three takes |
| --- | --- | --- |
| **Random** | Explore different versions. Each take gets a fresh seed. | Three different numbers |
| **Fixed** | Reuse the same seed while you change one setting or refine your prompt. | 42, 42, 42 |
| **Sequence** | Start at a known number and advance one step per take. | 42, 43, 44 |

![Track details showing a fixed seed of zero](fixed-seed.png)

Type a whole number from `0` to `2147483647`, or roll the dice to choose one. Zero works as a fixed seed. A fixed seed can produce very similar takes. Hardware, model and runtime changes can affect reproducibility. The comparison tool matches take numbers across models. Cloud music models have their own sampling controls and do not show this field.

For three local takes starting from the same seed, run `gen-tracks generate "Dreamy analog pads" --model turbo --count 3 --seed 0 --same-seed`. Omit `--same-seed` for a sequence. Omit both seed options for random takes. Existing saved prompts with a numeric starting seed keep their sequence behavior.

Choose the bookmark in Studio to save your prompt and settings. In **Saved prompts** (**Ctrl+5**) press **Ctrl+F** or **Ctrl+K**. Search words match the saved name, title, prompt, lyrics, genre and model. Combine them with the **genre** and **model** filters. **Use prompt** loads the saved recipe, including the seed choice. The clear button resets all three filters.

![Saved prompts narrowed by search and genre](filtered-prompts.png)

Use **Random** or **Fixed** separately for [cover artwork](artwork.md) and for [Qwen or Chatterbox voices](podcasts.md). Kokoro does not use a sampling seed.

## Choose or generate cover art

For your own image, select one or more tracks, press **F2** and click **Choose image**. You can also drop a local PNG, JPEG or WebP onto the collection to preview a square crop. Use **Ctrl + Shift + A** to give an album a shared cover.

Press **Ctrl + Alt + G** to [preview and generate covers](artwork.md). **FLUX.2 klein 4B** is the default. **Qwen-Image** is available for a longer render. Try your own prompt, compare takes and click **Use cover**. Each render saves a 1024 × 1024 PNG in your music output folder under **Artwork**. Go to **Settings → Local models → Artwork models** to manage downloads, change the default or enable automatic covers after music generation.

## Generate into a playlist

Select a playlist in the sidebar or create one with **Ctrl + Shift + N**. Empty playlists open Studio automatically. On a playlist with tracks, use **Create** or **Ctrl + N** to write a prompt above the recordings. **Hide Studio** gives the full page back to your playlist.

The checkmark in the sidebar and the menu beside the track title show where new tracks will go. Pick a different playlist, **New playlist** or **Library only** there. The destination stays with your draft across navigation, prompt changes and restarts. Each batch keeps the destination you chose when you submitted it. Smart playlists update from their rules and are excluded from the destination menu.

## Manage media

Open **Media manager** with **Ctrl + 8**, or choose **Manage tracks** from a playlist menu. Filter by playlist, source, genre and format. Select **No playlist** to organize loose tracks. Check individual rows, Shift-click a range, or press **Ctrl + A** to select the filtered results.

**F2** opens the single-track editor or the bulk editor. Preview numbered titles, add tags, change credits and undo a group edit in one step. You can also manage playlists, export, archive, restore, check for missing files or reconnect moved recordings. See the [Media manager guide](media-manager.md).

## Mix a playlist live

Open a playlist with two or more songs, press **Ctrl + Shift + D** and choose **Start Auto DJ**. Select Balanced, EDM, Festival, Lounge, House, Pop, Hip-hop or Ambient. Festival starts with Smart order enabled to favor energetic tracks with compatible keys and tempos. Each profile remembers your adjustments.

![Auto DJ with the Festival profile and live mixing controls](auto-dj.png)

The second deck cues the next track while you listen. Use **Mix now** to bring it in early. Auto DJ can use saved vocals and bass from **Separate stems**. It also works with full recordings and uses no generation credits. Party mode follows your private player. To mix for an audience, add the playlist to **Broadcast queue** and start **Auto DJ** there. The [Auto DJ guide](auto-dj.md) explains the controls, preparation and tempo limits.

## Create a DJ set

To mix existing recordings, open a playlist with at least two active tracks and choose **DJ set**. Check the order, adjust the crossfade, then choose **Create mix**. It runs locally with no generation or API charges. For new music choose **Generate DJ set** there or open **DJ set** in Studio.

Try *90 minutes of rolling deep house at 122 BPM. Start with sparse piano and a quiet pulse. Build to a peak with hand drums and warm bass. Bring back the piano and let the drums fade.* You can also enter the three sections separately.

![DJ set planner showing a one-hour set, three section notes and a 13-track energy curve](dj-set.png)

1. Choose a model, set a name and check **Length**. The duration you select takes priority over the prompt. **Mix settings** adjusts the tempo, key, track length and transition length.
2. Choose **Review set**. Expand a row to read the prompt or click its pencil to change the title and arrangement. **Create set** generates instrumental tracks one by one. Each goes into the playlist as soon as it finishes.
3. Open the playlist. **Play mix** plays the continuous FLAC. **Cue points** jumps to each transition and lets you audition the individual recordings. Use **Export DJ set** for a portable copy of everything.

With five-minute tracks and 16-second crossfades, the planner requests 13 tracks for an hour or 19 for 90 minutes. The mixer checks the final duration to the sample. Read the [DJ set guide](dj-sets.md) for timing, optional OpenRouter ideas, recovery and command-line examples.

## Connect a cloud provider

1. Open **Settings → Cloud** with **Ctrl + Alt + K**. Save a key for ACE Cloud, Google Lyria, ElevenLabs or OpenRouter. **Test** checks the connection without creating a track or text. The optional ACE subscription connection uses Agent DJ on Hermes over SSH.
2. In **Studio**, open the model selector and choose **Cloud models**. Set the number of tracks, review the provider and any batch estimate, then confirm. Lyria 4 can use up to 30 seconds of instrumental reference audio if you approve the upload.
3. Open **API usage** with **Ctrl + Alt + U** to see requests, generated audio, tokens, credits and costs by model. Provider-reported amounts and list-price estimates are shown separately.

The [cloud guide](cloud.md) covers setup, model limits, what gets sent, retrying a download and checking costs. Local generation remains the default.

## Write a prompt or draft lyrics

1. Pick a music model in **Studio**, then type an idea such as *Late-night house on a ferry, electric piano and a soft 909 kick*.
2. Press **Enhance** or **Ctrl + J**. A ready local writer starts immediately. OpenRouter waits for **Send to OpenRouter**. A blank prompt opens the editor so you can type first.
3. Compare the suggestion with your original. Edit the text, try another pass or use **Fit prompt** if it exceeds the generator’s limit. **Apply** copies the suggestion into Studio. Use **Undo** in the confirmation to restore your previous prompt and any tempo or key you changed. **Cancel** keeps your original. Neither action starts a music job.

![Comparing a house music prompt with an editable Qwen3 4B suggestion for ACE Music Flash](prompt-review.png)

**Choose a writer.** Click the arrow beside **Enhance** or open [Settings → General → Prompt writer](writer-settings.png). Pick a text model and choose **Use writer**. To try another model just once, change it while reviewing the suggestion and choose **Try again**.

By default, **Same as titles** follows the [title writer](#track-titles). When titles use **Auto** or **Instant**, Enhance looks for a local text model, preferring Qwen3 4B. It can also use an installed ACE-Step 5Hz model. If you need a download, review the size and terms before confirming. Choose **Auto** in Prompt writer to keep enhancements local even when you use OpenRouter for titles.

**How the result changes.** Qwen, Llama, Gemma, Neutrino and OpenRouter use your music model, genre, duration, tempo, key and vocal settings. Compare the same idea above with [Qwen3’s suggestion for ACE-Step Turbo](prompt-turbo.png). With Flash, the writer describes how the piano line develops. With Turbo, it gives short musical descriptors that fit the 511-character limit. Stable Audio gets instrumental production details. The built-in ACE-Step 5Hz writers work directly on music captions and can also use your enabled lyrics.

Local writers unload after each pass. **Stop** cancels a request and leaves the Studio draft intact. Track settings stay in place unless you opt into a suggested tempo or key.

Check any warning about a missing style, meter or number. Gen Tracks preserves the tempo in Track details or a single explicit tempo in the prompt. Studio also flags a genre selection that conflicts with a style in the prompt before generation. A fixed seed helps compare prompts at the same duration.

For vocals, choose **Ctrl + L → With vocals → Draft lyrics**. Describe the story and mood. Apply a draft, then use **Section** to insert headings and the arrows to move the current section. Existing words are kept by default when adding another draft. The lyric editor only updates Studio when you press **Apply**.

**Ctrl + Shift + J** opens **Suggest tags** for the selected recording. An installed ACE-Step GGUF model or the Python Turbo model encodes the central minute of audio or the whole file if shorter. The 5Hz model describes the recording. Gen Tracks looks for genre, mood and instrument names in that description. Suggestions can vary. Choose a genre, edit the suggested tags, then save in **Edit track**. Existing tags are merged and an existing genre stays selected by default. The local tools share the queue’s render lock. Audio tag suggestions always run locally.

For text help from **OpenRouter**, open **Prompt writer** or **Draft lyrics**, select **OpenRouter** and choose a text model. Search the catalog, filter for free models or type a model ID. **Send to OpenRouter** shares your idea, writing instructions and the [details for this task](cloud.md#use-openrouter-for-text). Review and edit its response before pressing **Apply**. Generating the music is a separate step.

## Guide a new track with a recording

Press **Ctrl + R** or drop one local file on the upper part of Studio. Choose a file or a track from your library, preview it, then select **Use reference**. You can also open a track's ••• menu and choose **Use as reference**.

Leave the excerpt switch off to let ACE-Step sample the recording. Turn it on to pick a specific 30 seconds by clicking the waveform or setting the start time. Use the prompt to describe the new arrangement, sound and mood. A reference guides the sound of a new composition. It does not guarantee the same notes, timing or voice.

Use recordings you own or have permission to use. Keep the source file available until the batch finishes. A reference selected from disk stays separate from the library unless you also import it.

![Selecting and auditioning a 30-second excerpt in the reference dialog](reference.png)

### Local models

Press **Ctrl + Alt + M** to open **Settings → Local models**. **Works on this device** checks local hardware and tools. Pick a GPU and backend pair or **CPU** to filter the list. Unavailable options are dimmed. **All models** lets you search the full catalog offline. Choose **Use** to switch the Studio draft. Each switch controls whether a music model is available for new jobs. Turning it off keeps the model files, your music and queued songs. Local setup runs in the background. You can stop it and resume incomplete downloads.

![Local models showing the MiniMax Music 3 selection, GGUF download and five ACE switches](local-models.png)

| Selection | CLI ID | Default steps | Style reference | Best starting point |
|---|---|---:|---|---|
| MiniMax Music 3 | `minimax` | 30 | No | W4A8 text encoder and INT8 diffusion, up to 5 minutes |
| MiniMax Music 3 GGUF | `minimax-gguf` | 30 | No | Built-in Vulkan and CPU engine with adaptive cache precision, up to 5 minutes |
| Stable Audio 3 Small Music | `sa3-small` | 8 | No | Instrumental sketches and section edits on Vulkan or CPU |
| Stable Audio 3 Medium | `sa3-medium` | 8 | No | Instrumental tracks and section edits on Vulkan or CPU |
| ACE-Step Turbo GGUF | `gguf-turbo` | 8 | Yes | Quick takes and section edits on Vulkan or CPU |
| ACE-Step SFT GGUF | `gguf-sft` | 50 | Yes | Adjustable guidance with Vulkan or CPU |
| ACE-Step XL SFT GGUF | `gguf-xl-sft` | 50 | Yes | Larger diffusion model and 4B planner on Vulkan or CPU |
| ACE Music Flash | `flash` | 16 | No | Sketching from text and previewing during a render |
| ACE-Step Turbo | `turbo` | 8 | Yes | Quick iterations with or without a recording |
| ACE-Step XL SFT | `xl-sft` | 50 | Yes | Higher-quality passes with adjustable guidance |
| ACE-Step XL Turbo | `xl-turbo` | 8 | Yes | Larger checkpoint at a low step count |
| ACE-Step SFT | `sft` | 50 | Yes | Fine control with the smaller SFT model |

MiniMax accepts prompts, instrumentals and lyrics for tracks from 10 to 300 seconds. **Fill requested duration** is on by default for instrumentals. Turn it off to let the model end a take early. A vocal take can finish before its target. See the [local setup guide](local-models.md) for requirements, file sizes and model sources.

For a local audio reference, select an enabled ACE-Step model with style reference support. Remove the reference to return to Flash, MiniMax or Stable Audio 3. With streaming enabled and a requested length of at least 30 seconds, Flash offers a short preview if it produces enough audio before completion.

The available controls depend on the model. They include steps, sampler, guidance, timestep shift, temperature, top P, top K, meter, language model planning, normalization and Flash streaming. Turbo's guidance is fixed. ACE accepts requested durations of 10 to 600 seconds. Rendered durations can vary slightly. Long tracks need more GPU memory and time.

### Variations and model comparisons

Press **V** on a take to create a linked variation. This brings the original settings into the studio, clears the seed and keeps the source available under **Versions**. When an imported track has no prompt, Gen Tracks sets it as the reference for an installed ACE-Step model and waits for your description. Click the source label in the draft to unlink it. **Reuse prompt** keeps the original seed and starts an independent draft.

To compare local checkpoints, enter a prompt and open the model menu, then choose **Compare models** (**Ctrl + Shift + G**). The count is per model. A batch can have up to 100 tracks in total. The queue groups takes by model to limit checkpoint changes. Each model receives the same seed for a given take number. Models interpret seeds differently, so listen for changes in the arrangement as well as the sound.

Press **Ctrl + H** to browse a track’s source, variations, batch mates and references. Use **Compare** beside another version to audition the pair. These links survive clearing queue history.

### Queue

Opening Gen Tracks leaves saved jobs and covers paused unless a renderer is still working on them. Refreshing the library also leaves them alone. Open **Queue** with **Ctrl + 3**, review any interrupted take and choose **Resume queue** when ready. Retry an interrupted take separately to reuse its settings.

If a hardware check fails before inference, the affected take keeps its place, seed and settings. Open **Local models** to check the selected device, change it or rescan. If the queue pauses for system memory, check the available RAM in **Queue**. A desktop or service memory limit can leave the app much less RAM than the computer has free.

Press **Ctrl + 3** for progress, take numbers, seeds and error details. Move a waiting take to the front, pause after the current take, cancel individual takes, or retry with the same recipe. Queued takes keep the model settings they had when submitted. A memory failure pauses waiting work immediately. Other repeated failures pause the queue after two consecutive errors. Open a failed row for recovery steps and expandable technical details. [Model controls](local-models.md#model-controls) let you release an idle worker or restart an active take with the same settings.

Open **Clear queues and logs** to review errors and choose exactly what to remove. Clearing **Error logs** keeps failed jobs available for retry. Clearing **Queue history** also removes retry links. Active DJ sets retain the job records they need. Canceling waiting tracks or covers leaves work already rendering alone.

![Selective cleanup of queues and local history](queue-cleanup.png)

Clearing **Playback queue** keeps the current track and stops at its end. End local Auto DJ or Party mode first. Clear upcoming broadcast items separately in **Broadcast queue**. **Recently played** clears dates and keeps play counts. Clearing **API usage logs** resets finished local totals, with no effect on provider billing. Recordings, playlists, prompts and stored credentials remain in place. From the terminal, `gen-tracks clear errors listening` clears just those two histories. Run `gen-tracks clear --help` for other choices.

The queue shows elapsed times and approximate time remaining. A speed of 2× means two seconds of audio for each second spent rendering. Estimates use the ten most recent successful jobs for each model, including model loading. They appear once each pending model has history. Changes in tuning, clip length and other GPU workloads affect these estimates. Clearing queue history also clears speed estimates.

Look for **Local models idle** in **Queue** to confirm this library has released its model processes. During a render the same row shows the model, its process ID and the RAM and VRAM used by the model and all its helpers. Select the information button for a breakdown by process. **Pause queue** lets the current take finish and releases the worker. You can also run `gen-tracks resources --json` in a terminal. See [Checking model memory](local-models.md#checking-model-memory).

During a render, the panel follows the worker’s GPU. Integrated graphics share system memory. The panel also shows available RAM when idle and free space on the output drive. GPU memory, load and temperature depend on the driver. Gen Tracks reads NVIDIA metrics from `nvidia-smi` and can query Vulkan memory and AMDGPU load. It refreshes while the queue is in focus and a job is active. Turn on **Notify me when a batch finishes** in Settings for on-device desktop notifications via `notify-send`. Notices include only counts.

When you close the window during a render, **Finish and quit** lets the background process finish active work and any unpaused queue. Keep the computer signed in. Opening Gen Tracks again follows the current render. A killed render is marked interrupted on recovery and can be retried. Waiting jobs persist in SQLite.

## Review takes

Open **Review** with **Ctrl + 6**. Click the star next to any track or press **R** to rate it and choose a decision. The same controls work with a multi-selection. A rating and a review decision are independent. You can shortlist an unrated track. Use **Highest rated** in the sort menu to bring your best takes to the top.

Archived tracks are hidden from the main library, normal playlists and their exports. Choose **Review → Archive** to play them, then press **U** to return one to the unreviewed list. Their files and playlist positions stay intact. Keyboard actions apply to the selected tracks or the current visible track. Without a selection they use the first visible track.

### Compare takes

![Matched model takes in the synchronized A/B player](compare.png)

Select two tracks and press **Ctrl + B**, or choose **Compare** from the review page. The two menus let you change takes without leaving the comparison. Press **A** or **B** to hear the same point in either take, **Space** to pause and the arrow keys to move five seconds. Click a waveform to jump directly to that take. The stars and trophy save ratings and winners to your library.

Choose **Compare with reference** from a generated track’s menu to audition its source. A selected 30-second excerpt starts at the offset saved with the prompt. Playback and loudness measurements cover the common length of the two recordings. **Match loudness** uses FFmpeg’s integrated EBU R128 levels and attenuates the louder side during the audition. Neither the files nor play counts change.

### Audio analysis and duplicate review

Press **Ctrl + Shift + I** to measure integrated loudness and estimate tempo and musical key. These results are suggestions. **Fill missing tags** leaves existing tempo and key values in place. Opt in to replace them, then undo with **Ctrl + Z** if needed. Tempo estimates can follow a half-time or double-time pulse. A track with weak tonal or rhythmic cues may have no estimate.

**Find similar tracks** scans the active library locally. It compares the whole decoded stream for matching audio, then suggests possible duplicates and other tracks with similar timbre, rhythm or pitch content. Click **Compare** to check by ear. Nothing is removed automatically. The similarity features and estimates use up to three minutes of audio per track. Measurements are cached until the source file changes.

The analyzer uses [RustFFT](https://docs.rs/rustfft/latest/rustfft/) for spectral analysis, [tonal profile correlation](https://www.humdrum.org/tool/key/) for key estimates and the [FFmpeg hash muxer](https://ffmpeg.org/ffmpeg-formats.html#hash-1) on decoded audio for matching.

### Edit audio

Select a track and press **Ctrl + T**. Click the waveform to move the closest edge, or enter times in tenths of a second. Trim to the selection, split at one point, repeat a selection up to 16 times, or join it to another track. Selecting two tracks and choosing **Join** starts with both tracks in selection order.

Use fades independently, or turn on **Mastering & EQ** to adjust three frequency bands and loudness from −24 to −9 LUFS. The presets set starting values you can change. Normalization uses two passes. **Preview edit** plays the actual rendered audio. With a split you can audition each part. Changes discard that preview and saving an unchanged preview uses the same render.

The editor creates 48 kHz stereo FLAC files under **Edits** in the output folder. Each result has its own library entry and a link to its source in **Versions**. Original recordings stay in place. Credits and cover art carry over, ratings and review decisions start fresh.

### Extend or regenerate a section

Select an original recording you can use and press **Ctrl + Shift + T**. Choose **Extend ending** or **Replace section**. Enter a prompt for the new part, audition the source, choose a model and set the number of takes. Stable Audio 3 and ACE-Step GGUF can edit sections on CPU or Vulkan. Choose ACE-Step for lyrics. If no suitable model is enabled, **Local models** opens setup. The settings button overrides the model for this batch. Studio drafts and saved defaults stay intact.

Choose 3–90 seconds for ACE-Step or 3–260 seconds for Stable Audio 3. To bring a short recording to five minutes, choose **Extend ending → 5:00** when available. With Stable Audio 3 this also selects **Keep original ending**. Click the waveform or adjust **Insert at (s)** to place new music before an existing fade. Preview the cut and leave at least one second on each side. Turn off **Keep original ending** to continue from the end instead.

For a 1:59 recording, inserting 181 seconds at 1:37 preserves the first 97 seconds and the last 22 seconds. The result is a separate 5:00 version. You can do the same from the terminal with `gen-tracks generate "Continue the groove" --model sa3-medium --parent 1 --extend 181 --insert-at 97`. Substitute your track ID.

Leave a second or more of musical context when replacing a section. The app passes up to 20 seconds of audio on either side to the model, with language planning disabled. Keep the completed track within ten minutes. The 40 ms crossfades stay inside a replacement or insertion, or overlap the last 40 ms for an extension. Stable Audio 3 keeps 44.1 kHz sources at their native rate. Other edits use 48 kHz. The source file stays untouched. **Versions** links the new results.

### Separate vocals and instruments

Press **Ctrl + Shift + S** to preview either vocals with a backing track or vocals, drums, bass and other instruments. Switch between stems at the same playback position. **Save stems** writes the selected set to the **Stems** directory as linked 44.1 kHz stereo FLACs. The process can use the CPU while the generation queue owns the GPU. Results are estimates and can contain sound from other instruments.

[Hybrid Demucs](https://docs.pytorch.org/audio/stable/tutorials/hybrid_demucs_tutorial.html) can run without ACE-Step. Click **Set up** to install a private CPU runtime if needed. Allow about 2 GB for dependencies. Setup also downloads and verifies the [official TorchAudio weights](https://download.pytorch.org/torchaudio/models/hdemucs_high_trained.pt). You can stop and resume a download. Gen Tracks checks the SHA-256 digest before publishing the file and again before separation. Choose **Separate** to preview the results. The CLI equivalent for setup is `gen-tracks models install htdemucs`.

By default the checkpoint lives in `~/.cache/gen-tracks/models/htdemucs/`. The app respects `XDG_CACHE_HOME` and custom model folders. It also accepts an existing `hdemucs_high_trained.pt` under `$TORCH_HOME/hub/torchaudio/models/` (normally `~/.cache/torch/hub/torchaudio/models/`) or a file set with `GEN_TRACKS_DEMUCS`. Those files stay read-only. To use a custom interpreter, set `GEN_TRACKS_DEMUCS_PYTHON` to a Python executable with NumPy, PyTorch and TorchAudio. An existing ACE-Step environment can still provide CUDA on NVIDIA.

## Broadcast a set

Open **Broadcast** in the sidebar or press **Ctrl + 9**. Choose **Broadcast queue → Add** to append songs, speech, a playlist or a finished DJ mix. Set up Icecast, YouTube, X or any combination, check the preview and confirm **Go live**. Icecast receives audio. YouTube and X share the same video feed. Choose from eight party effects, nine radio themes, an image, a [local MP4](broadcast.md#stream-an-mp4), a screen or a rectangle you draw on the shared display.

The [broadcast guide](broadcast.md) covers server addresses, stream keys, visibility, screen sharing and upload bandwidth. In [Program audio](broadcast.md#set-your-levels), use **Monitor** for your speakers and **On air** for the audience. The [broadcast queue](broadcast.md#build-your-broadcast-queue) plays the show. Use the bottom player and EQ for private listening. On air locks when you go live. Open [Inputs](broadcast.md#talk-over-music) for microphone and desktop audio. Set the reduction slider, then hold **Talk over** while speaking or tap to keep the music low. For recorded announcements, use [Voice drops](broadcast.md#play-a-voice-drop) or [place a clip on a song](auto-dj.md#place-voice-overs-in-a-playlist).

## Listen and organize

![All tracks in grid view with favorites, cover art and playback controls](library.png)

- Open a track’s **•••** menu or right-click its row. **Versions & prompts** includes variations and saved generation details. **Audio tools** includes editing, extension, separation, analysis, tags and lyric timing. Arrow keys navigate the groups and Escape goes back.
- Import audio files or a folder, or drag them into the lower part of Studio. Imports are indexed in place. Keep the source paths available.
- Search across titles, artists, albums, tags, notes, tempo, keys, prompts, lyrics and timed lines. Use words from different fields together. Filter by genre or model, including **Imported** for audio without a generation model. Switch between a waveform list and an album grid with **Ctrl + G**.
- Edit title, artist, album, genre, tempo, key, tags, notes and cover art. Embedded pictures are read on import. Pick a built-in cover or a local PNG, JPEG or WebP. The library keeps a square JPEG copy of custom art.
- Choose **Save as smart playlist** inside the search field or press **Ctrl + Shift + M**. It starts from the current search and filters. Combine genre, generation model, album, rating, review status, favorites, keywords and tempo limits. All criteria must match. Changes to a track update the list immediately. New tracks qualify automatically. Edit rules from the playlist menu.
- To create an album, select tracks and press **Ctrl + Shift + A**. Enter a name and optionally apply an artist or cover. Leave those blank to preserve individual credits and artwork. The **Albums** view (**Ctrl + 7**) groups tracks by the exact album name. Changes affect library metadata and future exports.
- Create playlists with **Ctrl + Shift + N**. Use **Ctrl + P** on a selection to add tracks. Drag the handle in an unfiltered playlist in **Playlist order**, or use **Playlist actions → Move up** and **Move down**. The playlist menu can rename, export or delete it. Deleting a playlist keeps the tracks.
- Click the heart to save favorites. Shuffle, repeat, skip and seek in the bottom player while browsing or generating. Desktop media keys work through [MPRIS](https://specifications.freedesktop.org/mpris/latest/Player_Interface.html) after library playback starts. Temporary previews stay out of play history.
- Metadata changes and Trash are library operations. Renaming a track leaves the source filename and its embedded tags intact. Restore a track from Trash or remove its entry permanently while keeping its audio on disk.
- Press **Ctrl + Shift + E** to export selected tracks, or all visible tracks when nothing is selected. Choose a new folder name and use fields such as `{number} - {artist} - {title}` for filenames. The playlist menu also exports copies in playlist order. Duplicate names get a number. A folder appears only after all tracks export successfully.
- **Ctrl + E** writes a new FLAC, 320 kbps MP3, 24-bit WAV or JSON recipe. MP3 and FLAC include cover art. WAV supports fewer tags. Files are published atomically to a fresh name. M3U8 playlists refer to local audio paths. JSON recipes may contain your lyrics, prompt, settings and reference path.

### Mini player and equalizer

![Six mini players showing the same track](mini-players.png)

Press **Ctrl + Shift + Space** to open the mini player. Click the palette to preview all six designs or use **1–6** to choose Studio, Amp 98, Cassette, Orbit, Horizon or Vinyl. Press **T** to cycle. Drag Orbit’s illuminated ring to seek, watch the reels turn on Cassette or read the low and high frequencies on Vinyl’s twin meters. Right-click the player or press **M** for more controls. Both windows share playback and the same queue.

Open **EQ** or press **Ctrl + Alt + E** to adjust the preamp and ten frequency bands as you listen. Try a preset or make a custom curve. The EQ starts off and only affects library playback. Your recordings and exports stay unchanged.

### Party mode

![Party mode showing twelve visual choices](visuals.png)

Choose **Party mode** from a playlist menu, or press **F10** to loop the current queue. Click the scene name or press **G** to open the gallery. Keys **1–4** select Eclipse, Opal, Warp and Aurora. Keys **5–8** select Halo, Silk, Prism and Terrain. A saved choice carries over from previous versions.

Press **9** for [Night Lights](player.md#night-lights), a fireworks show that blends scenes with the music. To stay in one scene, use **0** for Harbor Gold, **-** for Aurora Lake or **=** for Laser Festival. For a live audience, choose the effect separately in **Broadcast → Party mode**.

Press **V** for the next effect, **A** to rotate effects every 30 seconds or **H** to hide the controls. **Esc** closes the gallery first, then leaves party mode while playback continues. See the [player guide](player.md) for controls, audio requirements and graphics support.

### Full-screen playback

![Full-screen player showing cover art, live spectrum and transport controls](now-playing.png)

Press **F11** to enter the full-screen player and **Esc** to return. Click the waveform to seek. Toggle the live frequency display with **Visualizer**. The mini player, EQ and full-screen views share a single spectrum analyzer that reads the playback stream. The lyrics view follows the current line when timings are available. Click a timed line to jump to it. You can also read untimed lyrics from a generation recipe.

### Time lyrics

Select a track and press **Ctrl + Shift + L**. Open a UTF-8 LRC or text file or paste your own words. With plain text, place the cursor on the first lyric and press **Ctrl + Space** to play. Tap **Ctrl + Enter** at the beginning of each line. You can edit timestamps directly. Save to the library or remove timings by clearing the text. **Ctrl + Z** undoes the change.

Gen Tracks accepts timestamps like `[00:14.2]`, `[00:14.25]` or `[00:14.250]`. It treats positive LRC offsets as earlier playback of the text. Select **LRC** in **Export a copy** to save a file. Timing changes keep both the recording and the original generation lyrics intact.

### Appearance

Press **Ctrl + .** or choose **Settings → General → Appearance**. Preview a **Studio layout** and press **Save** to remember it in this library. **Cancel** restores your previous layout.

| Layout | When to use it |
| --- | --- |
| **Classic** (default) | Keep the original scale and spacing when you have room. |
| **Compact** | Keep an icon sidebar, shorter composer and smaller rows, even in a large window. |
| **Adaptive** | Scale the controls automatically as you resize or tile the window. |

![Choose a Studio layout and adjust zoom independently](appearance-layouts.png)

**Interface size** defaults to **Automatic**. Choose 70% to 120% for a preferred zoom. **Ctrl + −** shrinks the interface, **Ctrl + +** or **Ctrl + =** enlarges it, and **Ctrl + Alt + 0** restores automatic sizing. Small windows limit enlargement to keep the player and track list usable. Library spacing is a separate setting.

Try a custom accent color or keep Omarchy’s live accent. **Compact**, **Balanced** and **Spacious** adjust list height, covers and grid spacing. The preview follows the selected track. You can also round the corners or reduce interface motion. **Save** applies these choices to this library. **Cancel** restores the previous look. **Reset** previews the desktop defaults.

## Shortcuts

Open **Help** with **F1**, then choose **Keyboard shortcuts**. Press **?** to open the [full keyboard reference](help.md#keyboard-shortcuts) directly. Use **Ctrl+Shift+P** to search for actions by name.

## Installation and updates

Click [**Update available** or **Update ready** in the sidebar](update-notice.png) to go straight to **Settings → About**. In a narrow window, click the highlighted arrow with a dot. Choose **Download update** if needed. Once Gen Tracks verifies the release, select **Restart to update** or wait for your next launch. Automatic updates leave playback and broadcasts running.

![Settings showing the installed build and the verified update with the Restart to update button](update-ready.png)

Choose **Settings → About → Update channel** to stay on Stable or opt in to [Beta builds](install.md#update-channels). The banner always shows the installed version. Use the copy icon beside it to include the full version and short commit hash in a beta bug report.

Use **Settings → About → Check now** to check manually. The [Omarchy setup guide](install.md#updates) covers signed builds, update preferences, other installation methods and removal.

## Local models and storage

Choose a folder in **Settings → Local models**. The default is `~/Models`. Gen Tracks can set up one model at a time or use a compatible existing ACE installation. It only creates the chosen model families. Use trusted folders because Gen Tracks runs local programs from them.

New GGUF music, artwork and speech downloads use the [user cache](local-models.md#setup-and-storage). Existing installations and custom models folders keep their paths under `Gen-Tracks/`.

```text
~/.cache/gen-tracks/models/        or $XDG_CACHE_HOME/gen-tracks/models/
  minimax-gguf/weights/
  ace-gguf/weights/                Turbo, SFT and XL SFT share the encoder and decoder
  stable-audio/weights/            Small Music and Medium share the text encoder and vocabulary
  htdemucs/
  artwork/sd.cpp/
  speech/{kokoro,qwen,chatterbox}/
~/Models/
  Gen-Tracks/                      managed installations
    minimax/
    minimax-gguf/                  existing installs or a custom models folder
    ace-step/                      shared by the four ACE-Step variants
    ace-flash/
    ace-gguf/, stable-audio/, artwork/, speech/, htdemucs/
  ACE-Music-V1-Flash/              optional existing installation
    bin/acemusic
    .venv/bin/python
    models/{lm-int4,dit,decoder}/
  ACE-Step-1.5/                    optional existing installation
    .venv/bin/python
    acestep/inference.py
    checkpoints/
      Qwen3-Embedding-0.6B/
      vae/
      acestep-5Hz-lm-{0.6B,1.7B}/
      acestep-v15-{turbo,xl-sft,xl-turbo,sft}/
  test_outputs/                    optional existing renders

~/Music/Gen Tracks/                new FLAC files
  Artwork/                         original generated PNGs
~/.local/share/gen-tracks/         SQLite library, artwork and private working files
```

The [local model guide](local-models.md) covers drivers, build tools, space estimates, reuse and repair. `models list --compatible` checks devices and tools without loading checkpoints. Memory checks are estimates. The Python music models need a CUDA-capable NVIDIA GPU. Cloud models work without local checkpoints. The [ACE-Step 1.5](https://github.com/ACE-Music/ACE-Step-1.5) adapter uses int8 weights and CPU offload. The Flash adapter starts a temporary local service on loopback. Rendering sets the Hugging Face and Transformers offline flags. Model installations and weights are separate from this project.

The first launch indexes audio in `test_outputs` when present, using the adjacent ACE reports for available prompts, genres, settings and seeds. Use **Settings → General → Rescan audio** after adding more files. Duplicate paths are skipped. The default data directory respects `XDG_DATA_HOME`. Override it with `GEN_TRACKS_HOME` for an independent library. `GEN_TRACKS_MODELS` and `GEN_TRACKS_AUDIO` set defaults until folders are saved in Settings.

For a backup, close Gen Tracks, allow background rendering to finish and copy the whole library directory along with your music and reference recordings. The database stores file paths. The player and file picker use desktop services. MPRIS shares normal playing-track tags, and the app keeps prompts, reference paths and preview audio out of the media session.

## Library backups

On the first desktop launch each UTC day with a populated library, Gen Tracks makes a private SQLite snapshot in the library’s `backups` folder. **Settings → Backups** lets you disable this and create **Back up now** snapshots. The seven most recent automatic copies are retained. Manual copies are never pruned. Backups include metadata, ratings, playlists, queue history, API usage, settings, prompts, lyrics, references by path and custom cover art. API keys stay in the desktop keyring. Keep a separate copy of generated and imported audio. Protect the snapshots like the original library.

To recover, choose a trusted snapshot and a **new** directory. The original library stays in place. The recovered queue starts paused. Cloud jobs waiting at backup time need fresh confirmation. A restored library has its own keyring entries. Open the recovered copy and verify the tracks and paths before using it as your library.

```sh
gen-tracks restore-backup "/path/to/manual-123456789.sqlite3" "$HOME/recovered-gen-tracks"
GEN_TRACKS_HOME="$HOME/recovered-gen-tracks" gen-tracks
```

## Command line

These commands run without a display. Adjust IDs and paths to match the library. The [cloud CLI guide](cloud.md#command-line) includes provider IDs and consent flags.

```sh
gen-tracks check --json
gen-tracks update status
gen-tracks import "$HOME/Music/Recordings" --json
gen-tracks list "ambient" --json
gen-tracks generate "Warm piano and brushed drums" --seconds 30 --model flash --compare turbo,xl-sft --count 2
gen-tracks generate "Soft brass finale" --model turbo --parent 1 --extend 15
gen-tracks generate "Muted percussive interlude" --model turbo --parent 1 --replace 7 13
gen-tracks playlist create "Auditions" --json
gen-tracks assist "Warm plucked strings and rain" --large --json
gen-tracks assist "Two friends building a canoe" --lyrics --language en --json
gen-tracks suggest-tags 1 --json
gen-tracks analyze 1 --similar --json
gen-tracks stems 1 --count 2 --json
gen-tracks edit 1 --lrc ./timings.lrc
gen-tracks export 1 ./saved-lyrics.lrc
gen-tracks edit-audio 1 --plan '{"mode":"trim","start":1.2,"end":15,"fade_out":0.5,"target":-16}'
gen-tracks backup --json
gen-tracks playlist smart "Finalists" --rules '{"min_rating":4,"review":"shortlist"}'

gen-tracks generate "Pulsing synth pads and soft live drums" \
    --title "Night Signals" --model xl-sft --count 3 --seconds 90 \
    --reference "$HOME/Music/my-recording.flac" --reference-start 12 \
    --settings '{"steps":50,"temperature":0.8}' --playlist 1 --json

gen-tracks queue --json
gen-tracks show 1 --json
gen-tracks edit 1 --title "Night Signals" --genre Synthwave --artwork ./cover.jpg
gen-tracks export 1 ./night-signals.flac
gen-tracks export-playlist 1 ./auditions.m3u8
gen-tracks mix-playlist 1 --crossfade 8 --plan --json
gen-tracks export-many ./finalists 1 2 --format mp3 --pattern "{number} - {title}"
```

Use `generate --enqueue` to submit without waiting. Use `pause` before staging a batch, then `resume` to run it. A single render lock covers every window and CLI process sharing a library. `retry ID` requeues a failed or canceled job. `generate` and `resume` write progress to stderr. Use `--help` on any command. `gen-tracks skill install` optionally installs the [agent command reference](agent.md) under `~/.agents/skills/gen-tracks`.

## Development

Rust owns the library, queue, model workers, media processing and CLI. A C++ bridge connects Qt Quick, Qt Multimedia, D-Bus and the desktop file chooser. The broadcast mixer captures microphone and app audio through PipeWire and sends the mix to FFmpeg. Embedded workers call the selected ACE, MiniMax or stable-diffusion.cpp runtime. The [contributor notes](local-models.md#maintaining-the-catalog) explain the catalog and runtime pins. The English, Danish and Arabic interface catalogs live in `src/i18n`. Model errors may include English diagnostics from the local runtime.

```sh
bin/test
cargo fmt --all -- --check
cargo clippy --locked --all-targets -- -D warnings
/usr/lib/qt6/bin/qmllint --unqualified disable src/*.qml
```

The normal tests use temporary libraries, an offscreen window and real local audio decoders. They test local setup and switches, simulate cloud generation and interrupted downloads, and exercise usage receipts, reference uploads and the Hermes adapter. The [Auto DJ test](../tests/test_autodj.py) checks audio levels, pitch, transitions, saved parts and recovery with synthetic signals. The [broadcast test](../tests/test_broadcast.py) connects real encoders to three local receivers, decodes each signal and checks reconnection after a disconnect. These tests require no account or provider credits. To verify migration and recovery with a v0.1 through v0.15 binary, use `python3 tests/upgrade.py /path/to/gen-tracks-v0.15 ./build/gen-tracks`. The optional render checks use installed local models in isolated libraries. The speech check uses Kokoro on CPU. The artwork check defaults to FLUX. Add `--both` if Qwen-Image is installed too. The Studio check needs a recording at least 31 seconds long and checks two sequential XL SFT reference takes, their destination playlist and the local mix. The DJ check needs ACE-Step Turbo. Omit `--render` to verify queueing without running the model.

```sh
cargo test --locked engine::tests::local_render -- --ignored --nocapture
python tests/render_studio.py ./build/gen-tracks /path/to/my-own-recording.flac
python tests/render_speech.py ./build/gen-tracks
python tests/render_artwork.py ./build/gen-tracks
python tests/worker_memory.py ./build/gen-tracks
python tests/render_dj_set.py ./build/gen-tracks --minutes 2 --render
python tests/render_compare.py ./build/gen-tracks
GEN_TRACKS_BACKEND=vulkan python tests/render_minimax.py ./build/gen-tracks --model sa3-medium
GEN_TRACKS_BACKEND=cpu python tests/render_minimax.py ./build/gen-tracks --model sa3-small
GEN_TRACKS_BACKEND=vulkan python tests/render_minimax.py ./build/gen-tracks --model gguf-turbo
GEN_TRACKS_BACKEND=cpu python tests/render_minimax.py ./build/gen-tracks --model gguf-sft --no-planning
GEN_TRACKS_BACKEND=vulkan python tests/render_minimax.py ./build/gen-tracks --model minimax-gguf --seconds 10
GEN_TRACKS_BACKEND=cpu python tests/render_minimax.py ./build/gen-tracks --model minimax-gguf --seconds 10
python tests/render_changes.py ./build/gen-tracks /path/to/my-own-48khz-stereo.flac
```

[MIT license](../LICENSE). The desktop shell uses the Omarchy app scaffold and an adapted [Omacut](https://github.com/omacom/omacut) file picker. Icons come from [Lucide](https://lucide.dev/license) under the [included terms](../share/icons/LICENSE). See the notes on [preset cover art](artwork.md) and [player materials, fonts and shaders](player-art.md).
