# Portable Windows x64 build. All paths are scoped to this invocation.

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$native = Join-Path $root '.packages\native'
$compiler = Join-Path $native 'Tools\mingw1310_64\bin'
$vlc = Join-Path $root '.packages\videolan.libvlc.windows\3.0.24\build\x64'
if (!(Test-Path "$vlc\libvlc.dll")) { $vlc = Join-Path $native 'build\x64' }
$target = Join-Path $root 'artifacts\rust-target'
$dist = Join-Path $root 'artifacts\rust-phase10'
$old = @{}
$vars = @{
    PATH = "$native\rust\bin;$compiler;$env:PATH"
    CARGO_HOME = "$native\cargo"
    CARGO_TARGET_DIR = $target
    QT_ROOT = $native
    VLC_ROOT = $vlc
}
Push-Location $root
try {
    foreach ($key in $vars.Keys) {
        $old[$key] = [Environment]::GetEnvironmentVariable($key)
        [Environment]::SetEnvironmentVariable($key, $vars[$key])
    }
    cargo build --release --offline --locked
    if ($LASTEXITCODE) { throw 'Rust build failed' }
    New-Item -ItemType Directory -Force -Path "$dist\platforms" | Out-Null
    Copy-Item -LiteralPath "$target\release\simple-player.exe" -Destination "$dist\SimplePlayerRust.exe"
    Copy-Item -LiteralPath "$root\src\shell-icons" -Destination $dist -Recurse -Force
    foreach ($name in 'Qt6Core','Qt6Gui','Qt6Widgets') {
        Copy-Item -LiteralPath "$native\bin\$name.dll" -Destination $dist
    }
    Copy-Item -LiteralPath "$native\plugins\platforms\qwindows.dll" -Destination "$dist\platforms"
    foreach ($name in 'libgcc_s_seh-1','libwinpthread-1','libstdc++-6') {
        Copy-Item -LiteralPath "$compiler\$name.dll" -Destination $dist
    }
    foreach ($name in 'libvlc.dll','libvlccore.dll','plugins','lua','hrtfs') {
        Copy-Item -LiteralPath "$vlc\$name" -Destination $dist -Recurse -Force
    }
    Write-Output "$dist\SimplePlayerRust.exe"
} finally {
    foreach ($key in $old.Keys) { [Environment]::SetEnvironmentVariable($key, $old[$key]) }
    Pop-Location
}
