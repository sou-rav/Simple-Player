use std::{env, path::PathBuf, process::Command};

fn main() {
    for name in ["names", "folders", "board", "pictures", "controls", "volume", "diagnostics", "launch"] {
        println!("cargo:rerun-if-changed=src/{name}.hpp");
    }
    println!("cargo:rerun-if-changed=src/mini.hpp");
    println!("cargo:rerun-if-changed=src/video_surface.hpp");
    println!("cargo:rerun-if-changed=src/bluetooth.hpp");
    println!("cargo:rerun-if-changed=src/player.cpp");
    println!("cargo:rerun-if-changed=src/settings.hpp");
    println!("cargo:rerun-if-changed=src/playback.hpp");
    println!("cargo:rerun-if-changed=src/shell.hpp");
    println!("cargo:rerun-if-changed=src/history.hpp");
    println!("cargo:rerun-if-changed=src/legacy_profile.hpp");
    println!("cargo:rerun-if-changed=src/library.hpp");
    println!("cargo:rerun-if-env-changed=QT_ROOT");
    println!("cargo:rerun-if-env-changed=VLC_ROOT");
    let qt = PathBuf::from(env::var_os("QT_ROOT").expect("Run tools/build_rust.ps1"));
    let vlc = PathBuf::from(env::var_os("VLC_ROOT").expect("Run tools/build_rust.ps1"));
    let out = PathBuf::from(env::var_os("OUT_DIR").unwrap());
    if env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("windows") {
        println!("cargo:rerun-if-changed=src/player.rc");
        println!("cargo:rerun-if-changed=src/player.manifest");
        println!("cargo:rerun-if-changed=icon.ico");
        let icon = out.join("player-icon.o");
        assert!(Command::new("windres")
            .args(["-I", ".", "-i", "src/player.rc", "-O", "coff", "-o"])
            .arg(&icon).status().expect("MinGW windres").success(),
            "Windows icon compilation failed");
        println!("cargo:rustc-link-arg={}", icon.display());
    }
    let obj = out.join("player.o");
    let mut cxx = Command::new("g++");
    cxx.args([
        "-std=c++17",
        "-O2",
        "-Wall",
        "-Wextra",
        "-DQT_NO_DEBUG",
        "-c",
        "src/player.cpp",
        "-o",
    ])
    .arg(&obj).arg("-isystem").arg(vlc.join("include"));
    for module in ["", "QtCore", "QtGui", "QtWidgets"] {
        cxx.arg("-isystem").arg(qt.join("include").join(module));
    }
    assert!(
        cxx.status().expect("MinGW g++").success(),
        "Qt compilation failed"
    );
    let archive = out.join("libplayer.a");
    assert!(
        Command::new("ar")
            .arg("rcs")
            .arg(archive)
            .arg(&obj)
            .status()
            .expect("MinGW ar")
            .success()
    );
    println!("cargo:rustc-link-search=native={}", out.display());
    println!("cargo:rustc-link-lib=static=player");
    println!(
        "cargo:rustc-link-search=native={}",
        qt.join("lib").display()
    );
    for lib in ["Qt6Widgets", "Qt6Gui", "Qt6Core", "stdc++", "dwmapi", "gdiplus", "gdi32", "ole32"] {
        println!("cargo:rustc-link-lib=dylib={lib}");
    }
    println!("cargo:rustc-link-arg={}", vlc.join("libvlc.lib").display());
}
