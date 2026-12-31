# Gen Tracks user guide

Press **F1** or choose **Help** in the sidebar to search these guides offline. Press **?** for the keyboard reference. Use **Ctrl+Shift+F1** to reopen first-run setup.

[Install and uninstall](install.md) · [Studio manual](manual.md) · [Keyboard shortcuts](#keyboard-shortcuts) · [Troubleshooting](troubleshooting.md)

## Setup and tour

**Ctrl+Shift+F1** · Reopen the first-run tour and pick any chapter. In Podcast, choose a script writer such as Neutrino-2, Gemma, Qwen or Llama. Set up voices separately with Kokoro, Qwen3-TTS or Chatterbox Turbo. Opening a chapter starts no downloads.

## Get started with local models

**Ctrl+Alt+M** · In Settings → Local models, use Works on this device to find compatible models offline. The built-in engines use Vulkan or CPU. Try Stable Audio 3 for instrumentals or ACE-Step GGUF for references and lyrics. Both support section edits. Review the size and terms before downloading.

## Connect a cloud service

**Ctrl+Alt+K** · Open Settings → Cloud. Save your ACE Cloud, Google Lyria, ElevenLabs or OpenRouter key to the desktop keyring and test the connection. OpenRouter helps write text. Choose a music provider in Studio for audio. Check API usage for recorded requests and estimates.

## Make a track

**Ctrl+Enter** · In Studio, describe the sound and how it changes. Pick a model, genre and length. Set Tracks to generate up to 100 takes, one at a time. Use Track details for the tempo, key and destination. Review any cloud charges before confirming.

## Plan a collection or album

**Ctrl+Enter** · Open Batch beside the track count. Variations reuses one prompt. Choose Collection for distinct songs in a genre or Album for a shared sound. Set 2–100 tracks, choose Plan tracks, adjust Diversity and choose Instant, a local model or OpenRouter. Review the titles, prompts, tempos and keys before generating into a new or existing playlist.

## Repeat or vary a seed

**Ctrl+1** · Open Track details in Studio or Mix settings in a DJ set. Random picks a fresh number for each take. Fixed reuses one number, including zero. Sequence counts up from the first seed. Only local music models offer these controls.

## Name your tracks

**Ctrl+,** · In Settings → General → Title writer, choose Auto, a local writer, OpenRouter or Instant. Auto stays local. Leave a title blank or use Suggest titles to review each take. The same action in a playlist or Media manager lets you rename generated songs together. Ctrl+Z undoes the edit.

## Find a saved prompt

**Ctrl+5** · Open Saved prompts. Press Ctrl+F to search names, titles, prompts and lyrics, then narrow the results by genre or model. Use prompt restores its settings and seed choice.

## Produce a podcast

**Ctrl+0** · Describe your show or paste one speaker per line. Choose one to three hosts in Voices, preview their voices and edit the dialogue in Show order. Sources accepts public articles, feeds or a news API. Review the script and citations before you build the episode.

## Write a podcast locally

**Ctrl+0** · Under the brief, open Local models and choose a text model. Review the size before setup. Auto chooses 16K or 32K for the brief, sources and script together. Gen Tracks unloads its writer after each draft, even if you press Stop. Pick voices separately in Voices.

## Mix a radio show

**Ctrl+0** · Add a playlist to the script or insert songs, recordings and station IDs in Show order. Place a voice directly after a song and select After track, Over intro or Over outro. Mix settings controls the music level under speech. Episodes opens the finished audio and playlist.

## Write prompts and lyrics

**Ctrl+J** · Enter an idea and choose Enhance for the selected music model. Use the arrow beside Enhance to choose a local writer or OpenRouter. Review the suggestion and choose Apply. Switch to vocals to draft lyrics. Bookmark a prompt to reuse it.

## Reference audio and variations

**Ctrl+R** · Choose a recording you have permission to use. Pick a compatible model, select a passage and add a prompt. To explore a saved track, select it and press V. Versions links related takes. Review the provider and upload details when using cloud references.

## Manage the queue

**Ctrl+3** · See which take is rendering, pause the queue, retry a failed job or cancel a request. Flash can preview part of a render when streaming is enabled. The resource panel shows memory use and active model workers. When you reopen the app, review saved jobs and choose Resume queue when ready. A render running in another window continues.

## Recover from a failed render

**Ctrl+3** · Open the failed take for recovery steps and technical details. Use Model controls in Queue to start, stop or restart a local music model. After a GPU memory failure, free memory before retrying. Clear lets you review errors and remove selected queues or history.

## Playlists and albums

**Ctrl+Shift+N** · Create or select a playlist to send new tracks there. The menu beside the title changes the destination. Smart playlists update by rule. Select tracks and create an album to share credits and artwork.

## Manage files and metadata

**Ctrl+8** · Import files or a folder. Media manager lets you edit titles, genres and tags in bulk, find missing audio and relink it. Trash keeps files on disk. Export a selection to make separate copies.

## Review and compare

**Ctrl+B** · Rate a take, shortlist it, mark a winner or archive it. Select two takes and compare them with A and B. Use audio analysis to check loudness, tempo, key and similar recordings.

## Cover art

**Ctrl+Alt+G** · Press F2 to choose a custom cover or drop an image on the library and review the crop. For generated artwork, enable FLUX or Qwen-Image under Local models, describe the cover and choose Use cover.

## Edit audio and stems

**Ctrl+T** · Trim, split, loop or master a track. Select two tracks to join them. Preview before saving a linked edit. In Separate stems, download the Hybrid Demucs weights once. Use Stable Audio 3 for instrumental edits or ACE-Step for sections with lyrics.

## Time lyrics

**Ctrl+Shift+L** · Load an LRC file or enter one line at a time. Play the track, then press Ctrl+Enter at each line. Save and open the full-screen player to follow the words.

## Playback and the mini player

**Ctrl+Shift+Space** · Click a cover to play, click the waveform to seek, or open the equalizer for listening presets. Float the mini player and use T to cycle skins or 1–6 to select one. Ctrl+Enter returns to Studio.

## Party mode

**F10** · Press G for the gallery or 9 for Night Lights. A rotates the gallery every 30 seconds. Use H to hide the controls and Esc to return.

## Night Lights

**F10 → 9** · In Broadcast, choose Party mode and select Night Lights to blend three scenes with the on-air mix. Bass triggers fireworks and high notes brighten the sparks. Pick Harbor Gold, Aurora Lake or Laser Festival to stay in one scene. Turn off Show titles for a clear picture.

## Auto DJ

**Ctrl+Shift+D** · Choose a playlist or queue with at least two playable songs. Select a profile such as Festival, House or Lounge. Preview the transition and start Auto DJ for live mixing. Existing stems can help with transitions. Original files stay intact.

## Create DJ set

**Ctrl+Alt+D** · Describe the opening, middle and ending, choose a target duration and review the plan. You get individual tracks and a continuous mix. To mix existing music, select a playlist with at least two tracks first.

## Broadcast

**Ctrl+9** · Connect Icecast, YouTube or X. Choose one or several destinations. For video, pick a Party mode effect, radio theme, image, screen or region. Zoom and pan Party mode, Radio or Cover locally. Fit shows the full frame. Review the preview and streaming rights before going live. Stop all connections when finished.

## Broadcast queue

**Ctrl+9** · Choose Add to find tracks, playlists or speech. Open a playlist for individual tracks or choose Add all. Adding keeps the current audio playing. Press Play to start. Drag to reorder or use the row menu. Clear removes upcoming items. The queue and Auto DJ work independently of the player.

## Private preview

**Ctrl+9** · The bottom player and headphone buttons are private. Listen to a track, then use Add to queue to put it at the end of the show. Adjust the player volume for previews and Monitor for the show. Use headphones when a microphone is open.

## Stream an MP4

**Ctrl+9** · In Broadcast, choose Video or drop an MP4 onto the desk. Check the preview, Loop and Fill frame. The video starts from the beginning when you go live. Video audio starts muted. Turn it on to mix in the soundtrack, then choose Mute music if you want it to replace the song. Icecast receives the same audio during a simulcast.

## Monitor and stream volume

**Ctrl+9** · Monitor sets your listening level for the show. On air sets the level for listeners and locks when you go live. Unlock it to adjust or mute the stream. Open Audio settings to choose headphones or enable automatic leveling. The stereo meters show the signal after peak limiting. Pause the broadcast queue to stop the music for listeners.

## Talk over music

**Ctrl+Shift+H** · In Broadcast, set Music level next to Talk over. At 0% the music goes silent under speech. At 100% it stays at its original level. Click the percentage to see or edit the exact dB value. Hold Talk over while speaking or tap it to keep music low. This leaves the mic as set. In Inputs, enable a mic or app, check the meters and set automatic lowering, sensitivity and fade timing. Use headphones.

## Create a voice-over

**Ctrl+9** · Choose New voice in Broadcast or Media manager → Speech. Type the words, choose a voice and generate. Preview in headphones, then save the take to your library, a playlist or a pad. In Podcast, Save voice-over keeps the take you just heard.

## Voice drops

**Alt+1–6** · Open Voice drops in Broadcast. Assign a recording to a pad or drag speech onto one in Media manager. Turn on Preview for headphones only. Otherwise a pad plays over music and goes on air when live. After current track inserts a separate slot in Up next. Stop ends the live drop.

## Playlist voice-overs

**Ctrl+P** · Open a manual playlist and choose Voice-overs. Place a recording before a song, over its intro or outro, or after it. Set the voice level and music reduction. Press Play all to hear it. Auto DJ keeps each placement with its song.

## Backups and recovery

**Ctrl+,** · Settings → Backups creates library and artwork snapshots. Keep a separate backup of your audio. To restore, close Gen Tracks and run gen-tracks restore-backup with a snapshot and a new destination folder.

## Appearance and updates

**Ctrl+,** · Press Ctrl+. to choose Classic, Compact or Adaptive and adjust zoom, spacing, accent and motion. Click Update available or Update ready in the sidebar to open Settings → About. Download the update, then restart when ready or install it on your next launch.

## Update channel

**Ctrl+,** · Open Settings → About and choose Stable for everyday use or Beta to try early builds. Back up before testing. Switching channels clears pending downloads. Stable waits for a newer release if your beta is ahead. Copy the installed version from the banner when reporting a bug.

## Keyboard shortcuts

Start in the main window unless a row names a player or dialog. Select a track to activate its tools. Single-letter shortcuts stay out of the way while you type. The order of the keys in a row matches the actions in that row.

### Navigation

| Action | Shortcut |
| --- | --- |
| Quick actions | `Ctrl+Shift+P` |
| Search tracks | `Ctrl+K` / `Ctrl+F` |
| Studio | `Ctrl+1` |
| All tracks | `Ctrl+2` |
| Queue | `Ctrl+3` |
| Favorites | `Ctrl+4` |
| Saved prompts | `Ctrl+5` |
| Review | `Ctrl+6` |
| Albums | `Ctrl+7` |
| Media manager | `Ctrl+8` |
| Broadcast | `Ctrl+9` |
| Podcast | `Ctrl+0` |
| List or grid view | `Ctrl+G` |
| Reload library | `F5` |

### Studio

| Action | Shortcut |
| --- | --- |
| Focus music prompt | `Ctrl+N` |
| Enhance prompt | `Ctrl+J` |
| Model settings | `Ctrl+M` |
| Track details | `Ctrl+D` |
| Reference audio | `Ctrl+R` |
| Vocals & lyrics | `Ctrl+L` |
| Generate | `Ctrl+Enter` |
| Compare models | `Ctrl+Shift+G` |
| Create DJ set | `Ctrl+Alt+D` |
| Advance a DJ plan or generate a cover in its dialog | `Ctrl+Enter` |

### Library

| Action | Shortcut |
| --- | --- |
| Import audio files | `Ctrl+O` |
| Import folder | `Ctrl+Shift+O` |
| New playlist | `Ctrl+Shift+N` |
| New smart playlist | `Ctrl+Shift+M` |
| Add to playlist | `Ctrl+P` |
| Create album | `Ctrl+Shift+A` |
| Select all tracks | `Ctrl+A` |
| Exit selection | `Esc` |
| Track info | `Ctrl+I` |
| Edit track | `F2` |
| Generate cover | `Ctrl+Alt+G` |
| Suggest tags | `Ctrl+Shift+J` |
| Export | `Ctrl+E` |
| Export tracks | `Ctrl+Shift+E` |
| Undo or redo | `Ctrl+Z` / `Ctrl+Shift+Z` |
| Trash or remove selected entries in Media manager | `Delete` |

### Review

| Action | Shortcut |
| --- | --- |
| Rate & review | `R` |
| Rate or clear | `1–5` / `0` |
| Shortlist, winner, archive, unreviewed | `S` / `W` / `A` / `U` |
| Create variation | `V` |
| Versions | `Ctrl+H` |
| Compare takes | `Ctrl+B` |
| Choose a take in Compare | `A` / `B` |
| Play or pause in Compare | `Space` |
| Seek 5 seconds in Compare | `←` / `→` |

### Edit audio

| Action | Shortcut |
| --- | --- |
| Edit audio | `Ctrl+T` |
| Separate stems | `Ctrl+Shift+S` |
| Extend or replace | `Ctrl+Shift+T` |
| Audio analysis | `Ctrl+Shift+I` |
| Time lyrics | `Ctrl+Shift+L` |
| Play or pause while timing lyrics | `Ctrl+Space` |
| Stamp the current line | `Ctrl+Enter` |

### Playback

| Action | Shortcut |
| --- | --- |
| Play or pause | `Space` |
| Seek 10 seconds | `←` / `→` |
| Previous or next | `Ctrl+←` / `Ctrl+→` |
| Auto DJ | `Ctrl+Shift+D` |
| Mute or unmute an enabled broadcast microphone | `Ctrl+Shift+B` |
| Toggle Talk over | `Ctrl+Shift+H` |
| Play or stop a soundboard pad | `Alt+1–6` |
| Stop the voice drop | `Ctrl+Shift+X` |
| Equalizer | `Ctrl+Alt+E` |
| Reset the focused EQ band | `0` / `Delete` |
| Full-screen player | `F11` |
| Mini player | `Ctrl+Shift+Space` |
| Party mode | `F10` |
| Leave full screen | `Esc` / `F11` |

### Full-screen player

| Action | Shortcut |
| --- | --- |
| Play or pause | `Space` |
| Seek 10 seconds | `←` / `→` |
| Previous or next | `Ctrl+←` / `Ctrl+→` |
| Time lyrics | `Ctrl+Shift+L` |
| Equalizer | `Ctrl+Alt+E` |
| Party mode | `F10` |
| Leave full screen | `Esc` / `F11` |

### Mini player

| Action | Shortcut |
| --- | --- |
| Cycle themes or choose one | `T` / `1–6` |
| Show controls | `M` |
| Play or pause | `Space` |
| Seek 10 seconds | `←` / `→` |
| Previous or next | `Ctrl+←` / `Ctrl+→` |
| Adjust volume | `↑` / `↓` |
| Equalizer | `Ctrl+Alt+E` |
| Party mode | `F10` |
| Return to Studio | `Ctrl+Enter` |
| Back to player or hide window | `Esc` |
| Hide mini player | `Ctrl+W` / `Ctrl+Shift+Space` |

### Party mode

| Action | Shortcut |
| --- | --- |
| Open gallery or choose a visual | `G` / `1–8` |
| Night Lights | `9` |
| Harbor Gold, Aurora Lake or Laser Festival | `0` / `-` / `=` |
| Move in the gallery | `←` / `→` / `↑` / `↓` |
| Choose the highlighted visual | `Enter` |
| Next visual effect | `V` |
| Change visual effect every 30 seconds | `A` |
| Show or hide controls | `H` |
| Play or pause | `Space` |
| Seek 10 seconds | `←` / `→` |
| Previous or next | `Ctrl+←` / `Ctrl+→` |
| Adjust volume | `↑` / `↓` |
| Equalizer | `Ctrl+Alt+E` |
| Close gallery or exit Party mode | `Esc` / `F10` |

### Settings and help

| Action | Shortcut |
| --- | --- |
| Settings | `Ctrl+,` |
| Appearance | `Ctrl+.` |
| Zoom out | `Ctrl+-` |
| Zoom in | `Ctrl++` / `Ctrl+=` |
| Automatic interface size | `Ctrl+Alt+0` |
| Local models | `Ctrl+Alt+M` |
| Cloud API keys | `Ctrl+Alt+K` |
| API usage | `Ctrl+Alt+U` |
| Setup and tour | `Ctrl+Shift+F1` |
| Move between tour steps | `←` / `→` |
| Help | `F1` |
| Keyboard shortcuts | `?` / `Ctrl+?` |
| Move focus | `Tab` / `Shift+Tab` |
| Move through a menu or search results | `↑` / `↓` |
| Open or leave a submenu | `←` / `→` |
| Choose a menu item | `Enter` / `Space` |
| Adjust a number field | `↑` / `↓` |
| Dismiss dialog or clear search | `Esc` |
| Quit | `Ctrl+Q` / `Ctrl+W` |
