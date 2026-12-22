# Third-party notices for Simple Player 2.0

Simple Player source is MIT licensed. The Windows installer includes these separate components. Their upstream licenses and copyright notices apply to the respective libraries and plugins.

- Qt Core, GUI, Widgets and the Windows platform plugin, Qt 6.12.0. Copyright The Qt Company Ltd. and contributors. [Qt Base source](https://code.qt.io/cgit/qt/qtbase.git/tree/?h=v6.12.0) and [source archives](https://download.qt.io/archive/qt/6.12/6.12.0/single/). See LGPL 3.0 and GPL 3.0.
- libVLC, libvlccore and VLC plugins, 3.0.24. Copyright VideoLAN and contributors. [VLC source and build files](https://code.videolan.org/videolan/vlc/-/tree/3.0.24) and [release sources](https://download.videolan.org/pub/videolan/vlc/3.0.24/). The core libraries use LGPL 2.1 or later. The full plugin set includes GPL components. See [VideoLAN licensing](https://www.videolan.org/legal.html).
- GCC 13.1.0 runtime libraries, copyright Free Software Foundation, Inc. [GCC source](https://ftp.gnu.org/gnu/gcc/gcc-13.1.0/). See GPL 3.0 and the GCC Runtime Library Exception. [MinGW-w64 winpthreads source and notices](https://github.com/mingw-w64/mingw-w64/tree/master/mingw-w64-libraries/winpthreads).

The libraries are loaded dynamically. Close the player before replacing DLLs with compatible builds. The project permits debugging modifications to these libraries. See the [license texts](licenses/) and [build dependencies and hashes](tools/prepare_rust.ps1).
