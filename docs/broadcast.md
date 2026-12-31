# Broadcast

Open **Broadcast** in the sidebar or press **Ctrl + 9**. Build a running order in **Broadcast queue** and audition music in **Private preview**. You can also mix in a microphone or desktop app, or host a voice-only show. Icecast takes audio. YouTube and X share one video composition. All three receive the same audio mix.

[Queue and private preview](#build-your-broadcast-queue) · [Levels](#set-your-levels) · [Talk over music](#talk-over-music) · [Voice drops](#play-a-voice-drop) · [Destinations](#connect-a-destination) · [MP4 video](#stream-an-mp4) · [Visuals and screen sharing](#choose-the-picture)

![Local simulcast test with Eclipse on two video feeds and the mix on three destinations](broadcast.png)

## Start a show

1. Under **Broadcast queue**, click **+ Add**. Choose a track, playlist, speech recording or [finished DJ mix](dj-sets.md). For a talk show you can leave the queue empty and [enable a microphone](#talk-over-music).
2. Expand **Destinations**. Choose **Set up** beside a service, save its connection and select one or more services. In a narrow window use **Audio & setup** in the header to jump to these controls.
3. Rehearse with **Play** in the queue. Check [Program audio](#set-your-levels), the picture, quality and station name. Rehearsal stays on your device.
4. Click **Go live**. Review the sources, first title and destinations, then confirm. The queue starts or resumes if included in the mix. Check each service’s preview and visibility controls. A live connection in Gen Tracks means the encoder is sending data. The service controls when your audience can watch.
5. **End broadcast** disconnects every service and pauses the queue. Your private listening continues. The square beside one destination stops just that connection. You may also need to end the public event on the receiving service.

## Build your broadcast queue

![Rehearsing High tide and checking In the woods privately](broadcast-queue.png)

**+ Add** opens **Tracks**, **Playlists** and **Speech**. Search by title, artist, genre or album in Tracks and Speech. Search by name in Playlists. Click a playlist name to inspect the order. Choose **Add** beside one track or **Add all** for the whole playlist, including its [voice placements](auto-dj.md#place-voice-overs-in-a-playlist).

![Opening a playlist to audition a track or add all its tracks](broadcast-add.png)

- **Append without interrupting.** Each addition goes to the end of **Up next**. Adding to an empty queue waits for **Play** or confirmation of **Go live**. You can add the same recording more than once. The saved playlist and the show keep separate orders.
- **Add from elsewhere.** Use **… → Add to broadcast queue** on a track, playlist or voice pad. For several tracks select them in [Media manager](media-manager.md) and choose **More options → Add to broadcast queue**.
- **Check a recording privately.** Click the headphones beside a track or play it from your library. The blue bottom player controls the preview. To hear only the preview, click the speaker beside **Monitor** in **Program audio**. The show continues for listeners. Click the same speaker again to hear the show at its previous level. Use **Add to queue** in the bottom player to append the track to your show. Its play, skip, volume and EQ controls leave the stream alone. Use headphones to keep preview sound out of an open microphone. Screen sharing can show whatever is visible in the selected area.
- **Change the order.** Drag a row by its grip or use **… → Play next**, **Move up**, **Move down** or **Remove from queue**. A transition already in progress protects the incoming track. Choosing the order manually turns off Smart order.
- **Control the show.** Play, pause, skip or click the waveform inside **Broadcast queue**. These controls affect listeners when live. The loop button returns each finished item to the end. A single pass stops at the end and leaves the connection open. Collapse **Program audio** or **Destinations** to see more of the queue.
- **Clear upcoming items.** **Clear** keeps the current track and turns off looping. **Undo** restores the previous order until the queue changes again. The current and upcoming items are saved locally. On the next launch the current item returns to the front, ready to play from the start.

For automatic transitions, add at least two songs and open **Auto DJ** in the queue. Pick a profile, start the mix and check the next song. **Mix now** brings the next transition forward. A speech row plays in its own time slot. [Auto DJ](auto-dj.md#play-to-an-audience) resumes with the following music.

## Set your levels

In **Broadcast → Program audio**, start with **On air** at **0 dB**. Adjust **Monitor** until you're comfortable. Play a few loud and quiet passages and watch the L and R bars. Previewing levels sends nothing to a server.

| Control | What you hear | What listeners hear |
| --- | --- | --- |
| **Monitor** | Changes how loudly you hear the show | No change |
| **Private preview** or mini player volume | Changes the music you are auditioning | No change |
| System volume or mute | Changes both local signals | No change |
| **On air** volume or mute | No change | Adjusted volume or silence on every destination |
| **Inputs** channel levels, mute and mic or manual music reduction | No change | The adjusted mix |
| **Voice drops** with Preview on | The private recording | No change |
| A live pad or a scheduled voice-over | The recording over or between tracks | The recording and any music dip |
| **Video audio** | The soundtrack at your monitor level | The soundtrack in the mix when enabled |
| Pause, seek, skip or Auto DJ in **Broadcast queue** | Your changes | The same changes to music |

**Monitor** and **On air** get louder to the right. **On air** adjusts gain from −36 to +6 dB. The L and R meters below it show the outgoing level in dBFS, where 0 is the digital ceiling. For example, adding 6 dB to a peak of −12 dBFS gives −6 dBFS with leveling off.

**Go live** locks **On air**. Use the padlock to unlock before adjusting the fader, muting the stream or changing automatic leveling. Click it again to protect the new settings. The speaker icon in each row mutes just that path. Muting the stream keeps the track, clock and connections running. If you start with it muted, the confirmation says **Go live muted**. Pausing a track leaves open microphone and desktop channels audible.

Open **Audio settings** with the sliders button beside **Program audio**.

- **Monitor output** follows your system default or routes the show monitor and private player to a particular stereo output. With a specific device selected, disconnecting it leaves monitoring silent until it reconnects or you choose another output. You can keep broadcasting even with no compatible local output. Monitor devices need 48 kHz stereo float support.
- **Automatic leveling** is optional and off by default. It follows short-term loudness, aiming for −16 LUFS with up to 12 dB of adjustment before the On air fader. Use it for tracks with different recording levels. Leave it off to keep a mastered mix's loudness changes.
- **Peak limiter** stays on. The meters show the outgoing stereo sample peaks after processing, before AAC or MP3 encoding. The limiter leaves 1 dB of headroom. **Peak caught** means the input to the limiter reached full scale. Lower **On air** if it appears often. **Reset to 0 dB** restores the fader without changing leveling.

Gen Tracks saves your monitor output, volumes and leveling choice. Each broadcast starts locked. The stream mute lasts for the current app session. A **No signal** alert appears after six seconds of silence unless you muted the stream on purpose. Check your input meters, playback and queue.

## Talk over music

Open **Broadcast → Program audio → Inputs**. Wear headphones so the microphone does not pick up your speakers. The monitor plays your show. The bottom player has a separate preview volume. Gen Tracks does not send your microphone back to your headphones.

![Music, microphone and desktop audio with individual meters and controls for speaking over music](broadcast-inputs.png)

1. Choose a **Microphone** and switch it on. Speak at your usual volume and adjust its level. The meter should respond to your voice without regularly hitting red.
2. For a remote guest or another player, start audio in that app. Under **Desktop audio**, select its playback stream and switch it on. **All other apps** includes notifications, calls and apps you open later. Gen Tracks excludes its own playback. Sharing a screen or area alone never adds desktop sound.
3. Set **Music level** beside **Talk over** or in **Inputs**. Start at **25%** and drag right for louder music under your voice. **0%** silences the music, **50%** halves its signal level (−6.02 dB) and **100%** leaves it unchanged (0 dB).
4. Leave **Lower music when I speak** on for automatic control. The default threshold is −36 dB. Move it toward −54 dB for a quiet voice or toward −18 dB if background noise triggers it. A 350 ms hold bridges pauses. **Fade timing** sets how fast music drops (10–500 ms, initially 40) and returns (100–3000 ms, initially 600). Enable **Lower desktop audio too** for a backing track. Leave it off for a guest.
5. For a voice-only intro, mute **Music** in Inputs before going live. Starting with Music muted pauses any queue rehearsal. Unmute Music and press Play in the queue when you want to bring it in. Click a channel's dB readout to return its level to zero.

**Hold Talk over** while speaking. Release after at least 350 ms to restore the prior level. A quick tap keeps the music low until you tap **Restore**. **Ctrl + Shift + H** toggles the same control. The microphone stays as you set it.

**Click the percentage** to see or edit the dB value. Press **Enter** to save or **Esc** to cancel. The percentage rounds for display. A saved −12 dB setting still applies exactly and reads **25%**. In **Inputs**, hover over any of the four dB presets to see the corresponding percentage.

Automatic lowering, voice drops and Talk over share one reduction. A deeper cut from a scheduled voice-over takes precedence. Video audio also dips.

**Done** keeps your inputs active. **Mic** and **Apps** stay on the mixer while enabled. **Ctrl + Shift + B** toggles the enabled mic in Gen Tracks, including from another page while live. You can also use the microphone button in the player. On air can stay locked. Adding a new input during a broadcast requires confirmation.

**Privacy.** The mic and desktop start off. Choosing a source alone does not capture audio. Muting one closes its capture stream. Switching it off lets you choose a different source. If a selected mic or app disappears, select it again to resume. Leaving Broadcast or minimizing while off air releases the sources. Going to another page during a live show keeps them running. **End broadcast** releases both. Gen Tracks remembers gain and ducking preferences without storing microphone audio or restoring active inputs on launch.

## Play a voice drop

![Six assigned voice pads and music playing on the broadcast desk](voice-drops.png)

1. Expand **Voice drops** and choose an empty pad. Search **Speech**, switch to **All types** for a jingle, or choose **Import audio**. **New voice** [creates a recording](podcasts.md#save-a-voice-over). In [Media manager → Speech](media-manager.md#separate-speech-from-music), drag a recording to a pad.
2. Choose a board name to make, rename or delete sets of six pads. Clearing or replacing a pad leaves its file in the library.
3. Turn on **Preview** to hear pads in headphones. Check the volume in **Private preview**. The switch stays on when you go live. Private previews leave music and the stream untouched. Wear headphones when a microphone is open.
4. Turn Preview off to perform. Click a pad or press **Alt + 1** through **Alt + 6** to play its clip over the current song. Click again to stop. Starting another pad replaces the first. The slider below the pads sets the voice level. Playing a drop lowers the music for both you and listeners.
5. For one announcement between songs, open a pad’s **… → After current track** before the crossfade starts. The recording becomes the first row in **Up next**. Use **Add to broadcast queue** to put it at the end instead. Remove queued speech from the row menu. **Stop** or **Ctrl + Shift + X** stops the pad playing over the music. For a repeating show, [place voice-overs in a playlist](auto-dj.md#place-voice-overs-in-a-playlist).

Pad shortcuts work in the main window on Broadcast, in the Speech view, or during a live show. They pause while typing or using a dialog. **Preview in headphones** and **Play on air** in the pad menu explicitly choose a route. To start with only stored recordings, assign a pad, pause the broadcast queue and mute **Music** in Inputs. Listeners hear silence until you trigger a pad or open a source.

## Connect a destination

| Destination | What to enter | What it receives |
|---|---|---|
| [Icecast](https://icecast.org/docs/icecast-trunk/basic_setup/) | Full mount URL such as `https://radio.example.org:8443/live.mp3`, source username (often `source`) and source password | 192 kbps stereo MP3 with the station name, using a source PUT request |
| [YouTube Live](https://support.google.com/youtube/answer/2907883) | In YouTube Studio, open the live control room and select your stream. Copy the server URL and stream key into separate fields. Gen Tracks supplies the primary [RTMPS server](https://developers.google.com/youtube/data/live/guides/rtmps-ingestion) by default. | H.264 video and stereo AAC |
| [X](https://help.x.com/en/using-x/how-to-use-live-producer) | Create an RTMP source in Media Studio Producer. Copy its regional RTMPS URL and stream key. Create a broadcast using that source and choose when to make it live. | H.264 video and stereo AAC |

Gen Tracks is an encoder. It needs an existing Icecast host or an account with live ingest access. It doesn't create platform events or change account visibility. For a first test, use an isolated mount or a private event and check the platform's auto-start setting. The Icecast source asks the host to omit it from public directories. Anyone who can access the mount may still be able to listen.

Prefer HTTPS and RTMPS. With plain HTTP or RTMP the stream and credentials travel without encryption. Keep the password or key out of the server URL. By default, credentials last only until you close the app. **Save in desktop keyring** uses Secret Service through `secret-tool` and associates the credentials with this library, service and address. Re-enter the key to replace a connection. The settings button beside a service also lets you remove its saved entry. A saved service starts switched off on the next launch.

If the desktop keyring is unavailable, **Save** still works for this session. To save across launches, start or unlock a Secret Service provider in your desktop session, then click **Retry** and enable **Save in desktop keyring**. A GPG PIN prompt alone does not provide Secret Service. Saving the connection does not start a broadcast.

## Stream an MP4

Choose **Broadcast → Video → Choose video** or drop a local MP4 onto Broadcast. Use a file you have permission to stream. Check the preview before going live. A file with H.264 video and AAC sound is a good starting point. The player accepts up to 4K, including portrait videos and clips without sound.

![The MP4 preview, transport, frame controls and video audio switch in Broadcast](broadcast-video.png)

| To do this | Use these controls |
| --- | --- |
| Loop visuals over a DJ set | Leave **Loop** on and **Video audio** off. Your existing mix continues. |
| Play a short segment | Turn off **Loop**. The last frame stays on screen until you restart, replace the clip or switch to another visual. The broadcast stays connected. |
| Include the soundtrack | Turn on **Video audio** and adjust its dB slider. Choose **Mute music** to silence the music. Queued speech, pads and other inputs can still be heard. Pause the broadcast queue to stop both songs and scheduled speech. |
| Fit a vertical or square video | Leave **Fill frame** off to keep the entire image. Turn it on to fill the 16:9 frame with a centered crop. |
| Cue or replay | Use the controls under the preview to pause, seek or restart the MP4 independently of the music player. |

When you go live, the MP4 starts from the beginning. During a show, **Replace** asks before putting a new video on air. The old picture stays until a frame can be decoded. Each new file starts with its audio muted. Enabling video sound live requires a separate confirmation. Pausing the film pauses its soundtrack. The MP4 file name and controls stay off the video feed. The file path and audio switch are never restored on launch.

YouTube and X share the picture. If Icecast is also connected it gets the same audio mix, including any enabled video sound. For an Icecast-only show the video source stays off.

## Choose the picture

![Broadcast with the Cassette radio theme selected and destination controls](broadcast-radio.png)

Broadcast visualizers follow the combined audio after the limiter. During a voice break with music paused or muted, title overlays use generic input labels so the microphone and app names stay private. A screen share still shows everything in your selected image.

The preview fits the space above the player as you resize the window. For **Party mode**, **Radio** and **Cover**, use **−** to make room for more controls or **+** to inspect a detail. At more than 100%, drag the picture to pan. Click **Fit** to see the full frame again. The 50–200% range affects only your monitor. Viewers always receive the full composition at the selected resolution.

**Screen**, **Area** and **Video** always show the full program frame. To change what viewers see, select a different source, redraw the area or use the MP4 framing controls.

- **Party mode** offers the twelve choices in the [party gallery](player.md#play-a-party-set). Choose [Night Lights](player.md#night-lights) for a fireworks and laser show that follows the outgoing mix. It blends Harbor Gold, Aurora Lake and Laser Festival. Select one of those scenes to keep it on screen. Private preview and local scene changes leave the show alone. Turn **Show titles** off for uninterrupted visuals.
- **Radio** includes Sleeve, Pulse and Dusk plus the six mini player designs. They follow the track and its artwork. **Add image** sets a station image for the session.
- **Cover** shows the current artwork or a photograph or illustration you choose. Drop a local JPEG, PNG or WebP (up to 64 megapixels) onto the page, or choose **Add image**. **Fill frame** crops it to 16:9. Turn off **Show titles** for an unadorned still. **Remove image** returns to the track's cover. This leaves the library unchanged.
- **Video** plays a [local MP4](#stream-an-mp4). Use **Loop** to keep the picture moving.
- **Screen** opens the desktop's screen-sharing picker on [Wayland](https://doc.qt.io/qt-6/qscreencapture.html). Select the display or window offered by your portal. Keep this app outside the shared region to avoid a repeating image.
- **Area** opens the same picker and freezes a frame for selection. Drag in either direction and choose **Use area**. Check the live preview, then **Redraw** if necessary. Gen Tracks crops before rescaling and adds black bars to preserve the selected aspect ratio.

While live, switch between Party mode, Radio, Cover and Video without interrupting the music player. Choose any screen or region **before** you start. Treat everything visible in that area, including notifications, as public. The editor never substitutes a different display or falls back to the full screen if a crop becomes invalid. **Stop sharing**, a lost capture or a change to the cropped display's dimensions ends the video connections. Icecast can continue independently. Leaving the page releases any screen preview that is still off air. No share, selection rectangle or custom image path is restored at startup.

## Monitor the stream

- The [player and equalizer](player.md), reference previews and edit previews stay local. **Inputs** mixes any enabled microphone and desktop audio with music before the final volume adjustment and peak limiter. Adjusting an app’s own playback or a microphone’s hardware level can change that input.
- **Loop broadcast queue** works independently of the private player’s repeat controls. You can keep working in the library while broadcasting. The sidebar shows the connection status. **Ctrl + 9** returns to the controls.
- Each service shows its connection state and media bytes sent during the session. Bytes exclude transport overhead and say nothing about viewer counts or platform billing. A stalled connection can retry independently after 2, 5 and 12 seconds. If every service fails, the stream ends.
- The video presets use 30 fps, H.264 and 128 kbps AAC at 48 kHz. Choose 720p at 2.5, 4 or 6 Mbps, or 1080p at 9 Mbps. Keyframes are two seconds apart for YouTube alone and three seconds apart when X is selected. Both video destinations reuse one encode, but each needs its own upload bandwidth. Two 4 Mbps feeds plus Icecast use about **8.45 Mbps** before transport overhead. Leave extra bandwidth for fluctuations. See [YouTube encoder settings](https://support.google.com/youtube/answer/2853702) and [X Producer specifications](https://help.x.com/en/using-x/how-to-use-live-producer).
- If connections drop or frames skip, try a lower bitrate or 720p and check upload speed and CPU load. For screen sharing, check the desktop portal and PipeWire. For Icecast, make sure the mount accepts an MP3 source, the credentials belong to a source user and another encoder is not using the same mount.
