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
* **Music sources**: your files work fully offline. Streaming services are listed as not
  available: none has an agreement with this app, so it never asks for your passwords.
* **Updates**: only when this build has an update feed; the app checks only when you press the
  button and never installs anything by itself.
* **Privacy and data**: everything stays on your PC; delete listening history and feedback.

## 9. Keyboard shortcuts

| Key | Action |
|---|---|
| F1-F7 | Switch pages |
| Space / Enter | Play / pause deck A / B |
| Shift+Esc | Emergency stop |

## 10. Troubleshooting

* **No sound**: Settings > Audio output, choose a device and press *Test*.
* **Crackles**: increase the buffer size, close other audio apps, use Windows Audio.
* **A track is skipped by the AI**: it may be shorter than a minute, still being analysed, or have
  no reliable beat grid. Check it in the Music Library.
* **Moved your music**: missing files are marked in the library. Import the new folder (or rescan
  watched folders): moved files are recognised by their content and keep their analysis, cues and
  playlists.

Data location: `%APPDATA%\AI DJ Workstation` (library database and settings) and
`%LOCALAPPDATA%\AI DJ Workstation\cache`. Start the app with `--data-dir <folder>` for a portable
setup (for example on a USB drive).
