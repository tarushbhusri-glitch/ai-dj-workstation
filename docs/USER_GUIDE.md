# AI DJ Workstation - User Guide

Version 1.0 for Windows 10 and 11 (64-bit).

## 1. Install and start

1. Run `AiDjWorkstation-1.0.0-setup.exe`. It installs for your Windows account only (no
   administrator rights needed) and adds a Start menu entry.
2. Start **AI DJ Workstation**. The first page is **Home**.
3. Open **Settings > Audio output** and pick your speakers or DJ controller's sound card.
   *Windows Audio* (WASAPI) gives the lowest latency; a buffer of 256-512 samples suits most PCs.
   With a 4-output sound card, outputs 3/4 become the headphone cue.

To uninstall, use *Settings > Apps* in Windows. You are asked whether to keep your library
(database, playlists, sessions, settings) for a later reinstall. Your music files are never touched.

## 2. Add music

* **Music Library > Import** a folder, or drag files onto the window. MP3, WAV, AIFF, FLAC,
  Ogg, Opus and M4A/AAC are supported.
* Every track is analysed in the background: tempo (BPM), beat grid, key (Camelot), energy,
  sections (intro, build-up, drop, breakdown, outro) and the best points to mix in and out.
* No music yet? **AI DJ Studio > Add demo tracks** creates synthetic dance tracks so you can try
  everything right away.
* Wrong BPM or grid? Load the track on a deck (Professional interface) and use the grid tools;
  your correction is kept and used by the AI.

### Online Music (no downloading by hand)

Open **Online Music** (F3).

* **Audius** works straight away, no account needed. Type an artist, song, genre or mood and press
  *Search*, or pick a genre and press *Popular*. Double-click a song (or *Play on deck A / B*): it
  streams into the app, loads on the deck and is analysed so it can be beat-matched and mixed like
  your own files. *Add to library* / *Add all* make songs available to the AI DJ.
* **SoundCloud** needs your own free API keys: Settings > Music sources > *Get keys* opens
  soundcloud.com/you/apps; register an app, paste its Client ID and Client Secret, press *Save and
  test*. Only tracks SoundCloud allows to be played in full are offered (previews and blocked
  tracks are shown as "can't stream" with the reason).
* **AI DJ with online songs**: when you start Autopilot or Co-pilot on the whole library, the AI
  fetches about 12 Audius songs that fit your request and mixes them in with yours. With an empty
  library it starts as soon as the first ones are analysed. Switch this off in Settings > Music
  sources.
* **Streamed songs** live in the app's own cache (default limit 10 GB, Settings > Music sources).
  When the cache is full, the least recently played are removed; they stay in the library and
  stream again the next time they are played (this needs internet).

### Import your Spotify playlists

Spotify audio is DRM-protected and cannot be played in any DJ app, so the app reads only your song
lists and finds a playable copy of each song.

1. Open the [Spotify developer dashboard](https://developer.spotify.com/dashboard) (Settings >
   Music sources > *Open Spotify dashboard*) and press *Create app*.
2. Any name and description; **Redirect URI** `http://127.0.0.1:43821/callback`; tick **Web API**;
   save. (Spotify currently allows such personal "Development Mode" apps for Premium accounts.)
3. Copy the app's **Client ID** into Settings > Music sources and press *Save*.
4. Online Music > *Connect Spotify*: your browser opens Spotify; press *Agree*.
5. Pick *Liked Songs* or one of your playlists and press *Import selected*.

Each song is matched to your own files first, then Audius, then SoundCloud (if set up); matched
online songs are streamed in and analysed. The result is saved as the playlist "Spotify: name" in
Playlists and Sets. Songs with no playable copy are listed with *Beatport*, *Bandcamp* and *Juno*
buttons to buy a DRM-free download (then add its folder to the library). Spotify only shares the
songs of playlists you created or collaborate on, not ones you only follow.

Apple Music, TIDAL, Amazon Music and YouTube Music cannot be used: their audio is DRM-protected or
their terms do not allow DJ apps.

## 3. Three ways to DJ

| Mode | Who chooses the music | Who mixes |
|---|---|---|
| **Manual** | You | You |
| **Co-pilot** | The AI suggests (with alternatives); you approve or pick | You, or the AI after you approve (Settings > Co-pilot level) |
| **Autopilot** | The AI | The AI, beat-matched, with an explanation for every decision |

Switch at any time with the MANUAL / CO-PILOT / AUTOPILOT switch on the Decks page or in the
AI DJ Studio. Switching never stops the music. You can grab any control during an AI mix and
the AI hands that control to you.

**Emergency stop**: the red button or **Shift+Esc** fades everything out within a second.

## 4. AI DJ Studio

1. Describe the set in plain English, for example:
   *"Create a 90-minute Bollywood and commercial music set for a house party. Start with familiar
   songs, increase the energy gradually and finish with high-energy dance tracks."*
   or use the pickers (genre, mood, energy, length, style, music source).
2. Check **Understood:** below the box: it shows how the AI read your request (length, genres,
   tempo range, energy curve, vocals, exclusions such as "no techno", familiar tracks first).
3. Choose Autopilot or Co-pilot and press **Start**.

While it plays you see what is on now, what comes next and **why**, the planned transition with a
countdown, and the energy plan. You can:

* **Pick another** - the AI chooses a different next track (and remembers you did not want it).
* **Mix now** - start the transition at the next bar. **Play longer** - postpone it about 32 bars.
* **Update plan** - edit the request mid-set ("more energy", "no vocals").
* **Like / Dislike / Not this one** - teach the AI your taste. "Not this one" skips the playing track.
* **Good mix / Bad mix** - rate the last transition; the AI uses that technique more or less.

## 5. Playlists and Sets (set planner)

Plan a whole set before you play it:

1. Describe the set and press **Plan set**. Choose *Whole library* or one playlist as the source.
2. Review the list: start time, BPM, key, energy against the planned curve (the tick shows where
   the plan wants the energy), and why each track is there. Notes warn when the library cannot
   fill the time or follow the curve.
3. Edit: **Move up / Move down**, **Remove**, **Lock** a track you want to keep, then
   **Re-plan after this** to let the AI redo the rest around your choices.
4. **Save as playlist**, **Export** (M3U for other players, or a text track list), or
   **Play this set**: Autopilot plays it in order with planned transitions and carries on by
   itself if the set runs out.

Saved playlists can be opened as a set with **Open as set**.

## 6. Session History

Every AI and Co-pilot session is recorded: the tracks, who chose each one, skipped tracks, and
every transition with its technique, score and explanation. Select a track to rate the mix into
it, like or dislike the track, **Save as playlist**, **Export** (text or CSV), **Play this request
again**, or **Delete** the session.

## 7. MIDI controllers

1. Connect your controller and open **Settings > MIDI controllers**. Tick its input.
2. Select a function (for example *Deck A - Play / pause*) and press **Learn** (or double-click),
   then press the button or move the knob you want. Jog wheels become nudge controls.
3. Mappings are saved automatically. **Clear** removes one, **Clear all** starts again.

Functions: play/pause, cue, sync, key lock, hot cues 1-4, 4-beat loop, exit loop, beat jump,
headphone cue, volume, tempo, EQ low/mid/high, filter, trim, jog, crossfader, master volume,
and the AI actions mix now, pick another, like, dislike and emergency stop.

## 8. Settings

* **Interface**: *Beginner* (default) shows the essentials; *Professional* adds hot cues, loops,
  beat jump, grid editing, key shift and nudge.
* **Co-pilot level**: suggest only, suggest and prepare the free deck, or mix when you approve.
* **AI DJ scoring and learning**: how much rhythm, structure, energy, key, vocals and genre count
  when the AI judges two tracks; what it has learned from you; *Forget what the AI learned*.
* **Music sources**: Audius on/off, the AI DJ's online songs, SoundCloud keys, Spotify Client
  ID, the stream cache size and *Clear cache*. Keys and the Spotify sign-in are kept in Windows
  Credential Manager; the app never asks for your passwords.
* **Updates**: only when this build has an update feed; the app checks only when you press the
  button and never installs anything by itself.
* **Privacy and data**: your library, history and learning stay on your PC; the app only goes
  online for the music sources and update checks. Delete listening history and feedback here.

## 9. Keyboard shortcuts

| Key | Action |
|---|---|
| F1-F8 | Switch pages (Home, Library, Online Music, Playlists and Sets, Studio, Decks, History, Settings) |
| Space / Enter | Play / pause deck A / B |
| Shift+Esc | Emergency stop |

## 10. Troubleshooting

* **No sound**: Settings > Audio output, choose a device and press *Test*.
* **Crackles**: increase the buffer size, close other audio apps, use Windows Audio.
* **A track is skipped by the AI**: it may be shorter than a minute, still being analysed, or have
  no reliable beat grid. Check it in the Music Library.
* **An online song will not play**: you may be offline (streamed songs that were removed from the
  cache need internet), or the artist removed it. Audius / SoundCloud decide which songs can be
  streamed; the reason is shown next to the song.
* **Spotify does not connect**: check the Redirect URI is exactly `http://127.0.0.1:43821/callback`,
  that no other program uses port 43821, and that your Spotify account is allowed for the app
  (dashboard > User Management).
* **Moved your music**: missing files are marked in the library. Import the new folder (or rescan
  watched folders): moved files are recognised by their content and keep their analysis, cues and
  playlists.

Data location: `%APPDATA%\AI DJ Workstation` (library database and settings) and
`%LOCALAPPDATA%\AI DJ Workstation\cache`. Start the app with `--data-dir <folder>` for a portable
setup (for example on a USB drive).
