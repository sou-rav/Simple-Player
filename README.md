# Simple Player

A simple, offline video player for Windows. It runs on VLC's playback engine (libVLC), so it plays the formats VLC plays, and its layout imitates the Windows 11 Media Player: dark theme, orange accent, a "Continue watching" home grid, a play queue, saved playlists and a settings page.

It has no network features. No streaming, no online lookups, no accounts.

## Install on Windows 11 x64

Download [Simple Player 2.0](https://github.com/sou-rav/Simple-Player/releases/tag/v2.0.0) and run SimplePlayer-2.0-x64-Setup.exe. The installer includes VLC and Qt. It installs for your Windows account and keeps your default player choice. The installer is unsigned.

Upgrading from [1.0.0](https://github.com/sou-rav/Simple-Player/releases/tag/v1.0.0) uses the same installation folder. On first launch, 2.0 imports supported preferences, recent videos, resume positions and playlists. It keeps the original profile in %APPDATA%\SimplePlayer and stores the new one in %APPDATA%\SimplePlayerRust.

## Features
- Home grid of unfinished videos with progress bars and time left. Finished videos leave it by themselves. Resume is matched by file path and size.
- Clean display names (for example `Show S01E02`). Files and paths are never renamed. You can rename a card (display name only).
- TV episodes are grouped by show and season. Folders can be added to Home and are shown as stacks.
- Play queue page, saved playlists page, mini window (always on top).
- Subtitles and audio tracks with full language names, subtitle delay and size, audio sync, playback speed, equalizer, aspect ratio and zoom, screenshots.
- Volume up to 200%. Gestures and keyboard shortcuts. Drag and drop.
- Windows 11 style title bar, page transitions, a loading page while a file starts.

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
