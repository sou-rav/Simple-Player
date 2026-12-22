# Developer setup only. Fetch pinned Windows x64 archives into the project.
$ErrorActionPreference = 'Stop'
$packages = Join-Path (Split-Path -Parent $PSScriptRoot) '.packages'
$native = Join-Path $packages 'native'
New-Item -ItemType Directory -Force -Path $native | Out-Null

function Get-VerifiedArchive([string]$Url, [string]$Sha256) {
    $file = Join-Path $native ($Url.Split('/')[-1])
    if (!(Test-Path -LiteralPath $file)) {
        curl.exe --fail --show-error --silent --location --proto '=https' --proto-redir '=https' --retry 2 --remove-on-error --output $file $Url
        if ($LASTEXITCODE) { throw "Download failed for $Url" }
    }
    if ((Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -ne $Sha256) { throw "Checksum mismatch for $file" }
    return $file
}

$rust = Join-Path $native 'rust'
New-Item -ItemType Directory -Force -Path $rust | Out-Null
$tools = @{
    'rustc' = 'D22D212FAE56034ED225DC690816ADD8C5C66E79EF9B1BF2099487ABEC7A7E35'
    'rust-std' = '3A0F58898D137DD68C8CFC3533989914420D7F4135CDE62FBEFEC2D9A83058D6'
    'rust-mingw' = '57952DE9D26E918229A67875AAC81729E18932592AF6C21A2DE1224594DA63A6'
    'cargo' = 'BD14749FE374B07FEC634468CA97030ABE0FBE881AC5BBEE4B526ECE1A17D09C'
}
foreach ($key in $tools.Keys) {
    $archive = Get-VerifiedArchive "https://static.rust-lang.org/dist/2026-11-27/$key-1.100.1-x86_64-pc-windows-gnu.tar.xz" $tools[$key]
    tar.exe -xf $archive -C $rust --strip-components 2 --exclude 'manifest.in' --exclude '*/share'
    if ($LASTEXITCODE) { throw "Could not extract $key" }
}

$qt = 'https://download.qt.io/online/qtsdkrepository/windows_x86/desktop'
$archives = @{
    'tools_mingw1310/qt.tools.win64_mingw1310/13.1.0-202407240918mingw1310.7z' = 'A7B502294A903B64FCCD4A41BA39F48D3F6C9A5ECE167F0CFAEAC920D15B344F'
    'qt6_6120/qt6_6120_mingw/qt.qt6.6120.win64_mingw/6.12.0-0-202609280346qtbase-Windows-Windows_11_24H2-Mingw-Windows-Windows_11_24H2-X86_64.7z' = '3356346505113242A4F7C0B09BA46188424EE7938232166655F794C28A3477FC'
}
foreach ($key in $archives.Keys) {
    $archive = Get-VerifiedArchive "$qt/$key" $archives[$key]
    tar.exe -xf $archive -C $native
    if ($LASTEXITCODE) { throw "Could not extract $key" }
}

# Reuse the existing NuGet package when available. No global .NET SDK required.
if (!(Test-Path "$packages\videolan.libvlc.windows\3.0.24\build\x64\libvlc.dll")) {
    $archive = Get-VerifiedArchive 'https://api.nuget.org/v3-flatcontainer/videolan.libvlc.windows/3.0.24/videolan.libvlc.windows.3.0.24.nupkg' '3DA3F37EE2B2B10E5C788D830A3B513658C36521EA1B0F966ED86EB69F41EF3C'
    tar.exe -xf $archive -C $native 'build/x64'
    if ($LASTEXITCODE) { throw 'Could not extract VLC' }
}
& "$rust\bin\rustc.exe" --version
