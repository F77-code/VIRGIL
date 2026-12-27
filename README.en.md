# VIRGIL

[Русский](README.md) | **English**

**VIRGIL** is a VST3 plug-in for tuning vocals in **FL Studio**. Open a vocal clip in **Vovious** or **Melodyne** directly from your project, adjust the notes, and hear your edits with the backing track.

ARA2 sends the audio file straight to the editor, so you can skip recording the vocal in real time. Save your edits in the project or drag the finished WAV back into the Playlist.

**[Download VIRGIL from GitHub Releases](https://github.com/F77-code/VIRGIL/releases)**

## Installation

You’ll need **Windows 11**, **FL Studio 2026**, and an ARA2-compatible version of **Vovious** or **Melodyne**. Use the x64 versions. Install and activate your editor separately.

1. Launch FL Studio at least once. Save your project and close FL Studio.
2. Under **Assets** on the release page, download the file ending in `-Setup.exe`. Run it and click **Install** or **Update**.
3. Open FL Studio. If VIRGIL is missing from the effects list, choose **Add → Refresh plugin list (fast scan)**.

### One-time Auto FL setup

The installer adds **VIRGIL** to the waveform menu and enables **Auto FL** for your Windows account. Starting with 0.11.0, automatic insertion requires **VIRGIL Transport** on the **VIRGIL FL** input in **F10 → MIDI**.

If the menu still shows **VIRGIL 0.9.0** after an update, check the version in the upper left corner of the plugin. Close FL and choose **Update** or **Repair** in the 0.11.1 installer or later. It recognizes a separate copy of the 0.9.0 menu tool. If the installer reports a conflict, check **F10 → File → External tools**. Use one **VIRGIL** entry pointing to `C:\Program Files\VIRGIL\VIRGIL.exe` with **Launch with file** selected.

## Open a clip from the right-click menu

1. Stop playback and double-click the clip in the Playlist. If the vocal needs its own Mixer track, right-click the **Track** field and choose **Assign to free mixer track**.
2. In **Audio Clip**, right-click the waveform and choose **Tools → VIRGIL**. If there is no instance yet, the controller tries to load VIRGIL from FL Studio’s plug-in database. **Vovious** opens by default. Click **Melodyne** in the panel to switch editors.
3. Check the Mixer (**F9**). VIRGIL uses the selected vocal’s dedicated track if it has no effects, or looks for a free Insert. It leaves routing unchanged. For **Edit**, route only the vocal to that track. If needed, add VIRGIL manually before the effects and send the clip again.

For the next file, choose **Tools → VIRGIL** again or click **Next WAV**. Switch between up to 32 files using the list above the waveform. Each keeps its own edits and **Song start**. If several instances are open, select a target with **Receive FL** or **Next FL**.

FL Studio sends the entire source file. To edit just a trimmed phrase, choose **Make unique as sample** first. To load a file from disk, click **Open WAV**.

> In **Edit** mode, VIRGIL replaces the entire signal on its Mixer track for the duration of the phrase. Placing it on the **Master** will mute the backing track during that phrase.

## Hear the vocal with the backing track

1. Stop playback, switch to **SONG** mode, and place the Playlist cursor at the start of the phrase.
2. In VIRGIL, click **At cursor**, then **Edit**. Click **Original** to compare your edits with the original vocal.
3. Start playback in FL Studio. With **Vovious**, you can play, stop, and seek from either window. If playback doesn’t sync automatically, click **Link FL** in VIRGIL.

Controlling FL Studio from Vovious requires Windows MIDI Services with loopback support. To hear the vocal alone, stop playback in FL Studio and click **Play solo** in VIRGIL.

Press **Space** in Vovious to play or pause the song with **Link FL** enabled, or just the vocal with it disabled. To reopen the editor with your current edits, stop playback in FL Studio and click **Reconnect** in VIRGIL.

## Save your work

- **Save in the project** — Click **Save edits**, wait for **Edits captured**, then save the FLP. Keep the source files in place. Multi-file projects require VIRGIL 0.11.0 or later. Click **Connect** when you reopen the project.
- **Export a WAV** — Close Vovious or Melodyne and stop FL Studio playback. **Render on close** is enabled by default. Press **F5** and drag the green **Drag to Playlist** button from the floating window onto an empty track. Mute the original clip and turn off **Edit**.

**Project Audio** saves WAVs in the `Audio` folder next to the FLP, including projects opened with **Ctrl+O**. If VIRGIL cannot confirm the folder, click **Choose folder**. To export manually, disable **Render on close** and click **Render WAV**.

The installer includes a detailed guide in Russian at `C:\Program Files\VIRGIL\Guide-RU.txt`.

The source code is licensed under `AGPL-3.0-only`.
