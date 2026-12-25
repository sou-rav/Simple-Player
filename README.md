# Simple Player

A simple, offline video player for Windows. It runs on VLC's playback engine (libVLC), so it plays the formats VLC plays, and its layout imitates the Windows 11 Media Player: dark theme, orange accent, a "Continue watching" home grid, a play queue, saved playlists and a settings page.

It has no network features. No streaming, no online lookups, no accounts.

Opening an unfinished local video from File Explorer, Open with or another app resumes its saved position. Opening the same file during playback brings the player forward without restarting it.

## Install on Windows 11 x64

Download [Simple Player 2.0.8](https://github.com/sou-rav/Simple-Player/releases/tag/v2.0.8) and run SimplePlayer-2.0.8-x64-Setup.exe. The installer includes VLC and Qt. It installs for your Windows account and keeps your default player choice. The installer is unsigned.

To upgrade from 2.0.7, run the installer without uninstalling first. Your settings, history and playlists carry over.

Upgrading from [1.0.0](https://github.com/sou-rav/Simple-Player/releases/tag/v1.0.0) uses the same installation folder. On first launch, 2.0 imports supported preferences, recent videos, resume positions and playlists. It keeps the original profile in %APPDATA%\SimplePlayer and stores the new one in %APPDATA%\SimplePlayerRust.

## Windows playback and diagnostics

In **Settings → Player → Hardware acceleration**, leave the switch **On** (default) to use the GPU when supported. The player can fall back to software automatically. Turn it **Off** to use software playback. The choice is saved across restarts. Changing it during video playback reloads the video at the current position.

Version 2.0.7 applies saved volume and mute before playback. When you first open a file with sound, the player prepares compatible Windows Bluetooth stereo headphones before playback starts. This works with Automatic and Windows Audio (WASAPI) output. The first picture may take a little longer to appear.

The display and computer stay awake while a video is playing. Pausing, stopping or closing releases the request. Opening another video in Explorer sends it to the running player for your Windows profile. Closing fullscreen keeps your previous window placement.

The first upgrade from 1.0 also imports saved window placement and available custom thumbnails. If an earlier 2.0 version already imported your profile, 2.0.4 fills missing custom pictures and repairs incorrectly decoded placement without replacing newer window settings.

Local diagnostics live in `%APPDATA%\SimplePlayerRust`. The player records startup and playback state in `player.log`. If the interface stops responding for four seconds, `freeze.log` records the time, last Qt event, video state and frame number. On Windows x64 it also records native thread stacks.

For troubleshooting, create an empty `debug.txt` in that folder and restart to record `vlc.log` and `vlc_timed.log`. An empty `trace.txt` enables `trace.log` and a coloured marker in the window. Remove the switch files and restart to disable detailed logging. Logs stay on your PC and may contain private file paths. Check them before sharing.

## Features
- Home grid of unfinished videos with progress bars and time left. Finished videos leave it by themselves. Resume is matched by file path and size.
- Clean display names (for example `Show S01E02`). Files and paths are never renamed. You can rename a card (display name only).
- TV episodes are grouped by show and season. Folders can be added to Home and are shown as stacks.
- Play queue page, saved playlists page, mini window (always on top).
- Subtitles and audio tracks with full language names, subtitle delay and size, audio sync, playback speed, equalizer, aspect ratio and zoom, screenshots.
- Volume up to 200%. Gestures and keyboard shortcuts. Drag and drop.
- Windows 11 style title bar, page transitions, a loading page while a file starts.

## Windows 11 playback performance

### Software rendering in 2.0.8

With hardware acceleration off, the player can skip drawing unchanged parts of the picture. It also wakes the playback window when a new frame arrives. The video resolution and smoothing filter stay the same.

The largest CPU savings came from 1080p video with little movement. CPU use at 60 fps and 4K varied between runs, with no consistent improvement. Average RAM use stayed within 3 MiB of 2.0.7.

| Test video | CPU 2.0.7 | CPU 2.0.8 | RAM 2.0.7 | RAM 2.0.8 |
|---|---:|---:|---:|---:|
| 1080p30 static chart | 4.35% | 2.77% | 224 MiB | 224 MiB |
| 1080p30 moving chart | 6.17% | 3.57% | 227 MiB | 229 MiB |
| 1080p30 motion across the picture | 14.15% | 12.61% | 239 MiB | 239 MiB |
| 1080p60 moving chart | 11.39% | 11.20% | 233 MiB | 233 MiB |
| 4K30 moving chart | 10.25% | 9.88% | 667 MiB | 668 MiB |

These tests compared 2.0.7 with the software rendering change shipped in 2.0.8, before the version number changed. Each result averages two 12-second runs after warm-up, reversing the order for the second pair. One pair recorded VLC frame counters. We repeated a pair interrupted by minimization. Tests used synthetic clips, clean profiles and a 1263 × 785 window at 125% scaling on one Windows 11 laptop. CPU is the player's share of eight logical processors. RAM is its average working set.

In a separate 12-second 1080p60 test, the playback window picked up 719 of 720 frames from VLC, up from 623 of 720. At 1080p30, each version missed one frame in the fixed-size test. These counts measure frame pickup inside the player. They cannot confirm what reached the monitor. VLC also reported occasional lost pictures in the motion and 4K tests. Results vary by device and video.

### Bluetooth startup in 2.0.7

On one Windows 11 laptop with realme Buds T200, VLC reported fewer audio problems at startup. The first picture took 155 ms longer at the median.

| Measurement | 2.0.6 | 2.0.7 |
|---|---:|---:|
| Late audio buffers dropped | 31 | 0 |
| Audio buffer resets | 9 | 0 |
| Median time to first picture | 579 ms | 734 ms |

Buffer counts are totals across five launches per version after 12 seconds of inactivity, three with hardware acceleration and two with software playback. First-picture times came from three separate launches per version with automatic acceleration and detailed logging off. The 1080p H.264 test clip had a silent AAC track. These measurements cover software timing and cannot establish when sound reaches the listener.

### H.264 playback in 2.0.6 and 2.0.5

Simple Player 2.0.6 automatically uses GPU video decoding and rendering when supported. VLC can decode in software, and the player retries with software output if native video fails to appear.

On a Windows 11 laptop with Intel Iris Xe, version 2.0.6 used less CPU for both H.264 clips. It used more RAM for both 1080p clips.

| Local video | CPU 2.0.5 | CPU 2.0.6 | CPU reduction | RAM 2.0.5 | RAM 2.0.6 |
|---|---:|---:|---:|---:|---:|
| 1080p30 | 6.18% | 1.48% | 76% | 230 MiB | 305 MiB |
| 1080p60 | 15.19% | 1.88% | 88% | 236 MiB | 317 MiB |

Each result averages two 12-second samples after warm-up, swapping run order between versions. Tests used separate clean profiles, a 1263 × 785 window, silent synthetic video and normal playback speed. CPU is the player’s share of eight logical processors. RAM is the working set at the end of each sample. Windows reported active GPU video decoding in every 2.0.6 run. CPU figures exclude GPU work. We excluded runs interrupted by minimization or installer compression. Results vary with the file, driver and device.

<details>
<summary>Earlier comparison of Simple Player 2.0, VLC and Windows Media Player (MJPEG)</summary>

These older measurements used a different codec and test procedure. They do not measure 2.0.6.


On one Windows 11 PC, Simple Player opened the test video fastest and used the least RAM. Windows Media Player used the least CPU during playback.

| Player | Median startup | Mean CPU | Mean RAM |
| :--- | ---: | ---: | ---: |
| Simple Player 2.0 | **0.312 s** | 4.82% | **164 MiB** |
| VLC 3.0.24 (portable) | 0.802 s | 2.47% | 196 MiB |
| Windows Media Player 11.2610.16.0 | 2.115 s | **1.15%** | 220 MiB |

Each chart has its own scale. Shorter bars indicate lower values.

~~~text
Startup time
Simple Player         ####                         0.312 s
VLC                   ##########                   0.802 s
Windows Media Player  ##########################   2.115 s

CPU during playback
Simple Player         ##########################   4.82%
VLC                   #############                2.47%
Windows Media Player  ######                       1.15%

RAM during playback
Simple Player         ###################          164 MiB
VLC                   #######################      196 MiB
Windows Media Player  ##########################   220 MiB
~~~

All three players opened the same local 1080p, 30 fps MJPEG AVI with moving color bars. Window sizes were approximately matched.

- Startup measures the time from launch to the first detected video pattern across four successful launches per player.
- CPU and RAM are averages from two 10-second playback runs per player after warm-up. We excluded interrupted runs and checked for motion throughout playback.
- CPU is the player's share of total CPU capacity across eight logical processors. RAM is the player process's working set. These measurements exclude GPU usage and separate system processes.

Results can vary with hardware, codecs and player settings.

</details>

## Build from source

The Windows version uses Rust, Qt 6 Widgets, QPainter and libVLC. In Windows PowerShell, run these commands from the checkout root. The first downloads pinned development tools and verifies their hashes. Subsequent builds work offline.

    .\tools\prepare_rust.ps1
    .\tools\build_rust.ps1
    .\artifacts\rust-phase10\SimplePlayerRust.exe

To build the installer, compile tools/SimplePlayer.iss in Inno Setup 6. The result goes in artifacts/phase11. The published installer also includes a pre-generated VLC plugin cache. Local builds let VLC discover its plugins.

## Keys and gestures
- Space play/pause. Left / Right rewind / fast forward (10 s / 30 s by default). Up / Down volume. M mute. N next. P previous. [ and ] speed. F or Enter full screen. Esc leaves it.
- S screenshot. J / K audio sync. G / H subtitle delay. Ctrl+O open file. Ctrl+I properties. Ctrl+Q play queue. Ctrl+Shift+E equalizer. F2 rename the selected card.
- Mouse wheel over the timeline seeks. Wheel elsewhere changes the volume. Two-finger swipe sideways seeks 5 s per step.

## Third-party software

The installer includes dynamically linked Qt 6.12.0, VLC 3.0.24 and MinGW runtime libraries. Their licenses apply separately, including GPL terms for some VLC plugins. See [third-party notices](THIRD-PARTY.md).

## License
The Simple Player source code is under the MIT License (see `LICENSE`). Third-party components keep their own licenses.
