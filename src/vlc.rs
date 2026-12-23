use std::{
    ffi::{CString, c_char, c_int, c_void},
    path::Path,
    ptr,
    sync::{Condvar, Mutex},
    thread,
    time::{Duration, Instant},
};

// libVLC 3.0.24, x64. Only the prefixes used from libvlc_media.h are read.
type Handle = *mut c_void;
#[repr(C)]
struct Track {
    codec: u32,
    original: u32,
    id: i32,
    kind: i32,
    profile: i32,
    level: i32,
    video: *const VideoTrack,
}
#[repr(C)]
struct VideoTrack {
    height: u32,
    width: u32,
    sar_num: u32,
    sar_den: u32,
}

unsafe extern "C" {
    fn libvlc_new(argc: c_int, argv: *const *const c_char) -> Handle;
    fn qt_playback_log(engine: Handle);
    fn libvlc_release(engine: Handle);
    fn libvlc_media_new_path(engine: Handle, path: *const c_char) -> Handle;
    fn libvlc_media_get_duration(media: Handle) -> i64;
    fn libvlc_media_release(media: Handle);
    fn libvlc_media_parse_with_options(media: Handle, flags: u32, timeout: c_int) -> c_int;
    fn libvlc_media_get_parsed_status(media: Handle) -> c_int;
    fn libvlc_media_tracks_get(media: Handle, tracks: *mut *mut *mut Track) -> u32;
    fn libvlc_media_tracks_release(tracks: *mut *mut Track, n: u32);
    fn libvlc_media_add_option(media: Handle, option: *const c_char);
    fn libvlc_audio_get_track(player: Handle) -> c_int;
    fn libvlc_audio_set_track(player: Handle, id: c_int) -> c_int;
    fn libvlc_video_get_spu(player: Handle) -> c_int;
    fn libvlc_video_set_spu(player: Handle, id: c_int) -> c_int;
    fn libvlc_media_player_new_from_media(media: Handle) -> Handle;
    fn libvlc_media_player_release(player: Handle);
    fn libvlc_audio_set_volume(player: Handle, volume: c_int) -> c_int;
    fn libvlc_audio_set_mute(player: Handle, mute: c_int);
    fn libvlc_media_player_play(player: Handle) -> c_int;
    fn libvlc_media_player_stop(player: Handle);
    fn libvlc_media_player_set_pause(player: Handle, paused: c_int);
    fn libvlc_media_player_get_state(player: Handle) -> c_int;
    fn libvlc_media_player_get_time(player: Handle) -> i64;
    fn libvlc_media_player_get_length(player: Handle) -> i64;
    fn libvlc_media_player_set_time(player: Handle, time: i64);
    fn libvlc_video_set_format(player: Handle, chroma: *const c_char, w: u32, h: u32, pitch: u32);
    fn libvlc_video_set_callbacks(
        player: Handle,
        lock: extern "C" fn(Handle, *mut Handle) -> Handle,
        unlock: Handle,
        display: extern "C" fn(Handle, Handle),
        data: Handle,
    );
}

pub struct Engine(Handle);
struct Media(Handle);
impl Drop for Engine {
    fn drop(&mut self) {
        unsafe { libvlc_release(self.0) }
    }
}
impl Drop for Media {
    fn drop(&mut self) {
        unsafe { libvlc_media_release(self.0) }
    }
}

impl Engine {
    pub fn new() -> Result<Self, &'static str> {
        Self::configured(16, 0)
    }
    pub fn configured(size: i32, output: i32) -> Result<Self, &'static str> {
        let size = CString::new(format!("--freetype-rel-fontsize={size}")).unwrap();
        let args = [
            size.as_c_str(),
            c"--no-video-title-show",
            c"--no-osd",
            c"--no-snapshot-preview",
            c"--no-media-library",
            c"--no-metadata-network-access",
            c"--quiet",
        ];
        let mut args = args.map(|s| s.as_ptr()).to_vec();
        match output {
            1 => args.push(c"--aout=mmdevice".as_ptr()),
            2 => args.push(c"--aout=directsound".as_ptr()),
            3 => args.push(c"--aout=waveout".as_ptr()),
            _ => {}
        }
        let raw = unsafe { libvlc_new(args.len() as i32, args.as_ptr()) };
        if raw.is_null() {
            return Err("Cannot start bundled VLC");
        }
        Ok(Self(raw))
    }

    pub fn open(self, path: &Path, start: i64) -> Result<Player, &'static str> {
        unsafe { qt_playback_log(self.0) };
        self.open_local(path, start, false)
    }

    fn open_local(self, path: &Path, start: i64, sampling: bool) -> Result<Player, &'static str> {
        let path =
            CString::new(path.to_str().ok_or("Unsupported path")?).map_err(|_| "Invalid path")?;
        let raw = unsafe { libvlc_media_new_path(self.0, path.as_ptr()) };
        if raw.is_null() {
            return Err("Cannot open file");
        }
        let media = Media(raw);
        if sampling {
            unsafe {
                libvlc_media_add_option(raw, c":no-audio".as_ptr());
                libvlc_media_add_option(raw, c":no-spu".as_ptr());
            }
        } else {
            // Keep subtitle tracks available for manual selection.
            unsafe { libvlc_media_add_option(raw, c":sub-language=none".as_ptr()) };
        }
        if start > 0 {
            let option = CString::new(format!(":start-time={:.3}", start as f64 / 1000.0)).unwrap();
            unsafe { libvlc_media_add_option(raw, option.as_ptr()) };
        }
        let (width, height, aspect) = media.dimensions()?;
        let (width, height) = if sampling {
            (480, (480.0 / aspect).round().clamp(1.0, 4096.0) as u32)
        } else {
            (width, height)
        };
        let pitch = (width * 4).next_multiple_of(64);
        let buffers = Box::new(Buffers::new((pitch * height) as usize)?);
        let raw = unsafe { libvlc_media_player_new_from_media(media.0) };
        if raw.is_null() {
            return Err("Cannot create player");
        }
        let player = Player {
            raw,
            buffers,
            _engine: self,
            width,
            height,
            pitch,
            aspect,
        };
        // The Box stays put even as Player moves from the loading thread to Qt.
        unsafe {
            libvlc_video_set_callbacks(
                raw,
                lock,
                ptr::null_mut(),
                display,
                ptr::from_ref(&*player.buffers).cast_mut().cast(),
            );
            libvlc_video_set_format(raw, c"RV32".as_ptr(), width, height, pitch);
            if libvlc_media_player_play(raw) != 0 {
                return Err("Playback failed");
            }
        }
        Ok(player)
    }
}

impl Media {
    fn dimensions(&self) -> Result<(u32, u32, f64), &'static str> {
        // Use actual track height. The decoder can report 1088 for a 1080-line movie.
        unsafe {
            if libvlc_media_parse_with_options(self.0, 0, 3000) != 0 {
                return Err("Cannot read video");
            }
            let started = Instant::now();
            while libvlc_media_get_parsed_status(self.0) == 0
                && started.elapsed() < Duration::from_secs(4)
            {
                thread::sleep(Duration::from_millis(10));
            }
            let mut tracks = ptr::null_mut();
            let n = libvlc_media_tracks_get(self.0, &mut tracks);
            if n == 0 || tracks.is_null() {
                return Err("No readable media tracks");
            }
            let mut size = None;
            for i in 0..n as usize {
                let t = &**tracks.add(i);
                if t.kind != 1 || t.video.is_null() {
                    continue;
                }
                let v = &*t.video;
                if (1..=8192).contains(&v.width) && (1..=8192).contains(&v.height) {
                    let sar = if v.sar_num > 0 && v.sar_den > 0 {
                        v.sar_num as f64 / v.sar_den as f64
                    } else {
                        1.0
                    };
                    size = Some((v.width, v.height, v.width as f64 * sar / v.height as f64));
                    break;
                }
            }
            libvlc_media_tracks_release(tracks, n);
            size.ok_or("The playback test needs a video track up to 8192 × 8192")
        }
    }
}

// At most one frame is pinned by Qt. Superseded frames can be reused without
// waiting for the GUI. VLC writes only to a buffer it has exclusively locked.
#[derive(Clone, Copy, PartialEq)]
enum Use {
    Free,
    Writing,
    Ready,
    Painting,
}
struct Pool {
    slots: [(Vec<u8>, Use); 3],
    count: u64,
}
struct Buffers {
    pool: Mutex<Pool>,
    free: Condvar,
}

fn aligned(bytes: &mut [u8]) -> *mut u8 {
    let p = bytes.as_mut_ptr();
    p.wrapping_add(p.align_offset(64))
}

impl Buffers {
    fn new(len: usize) -> Result<Self, &'static str> {
        let mut slots = std::array::from_fn(|_| (Vec::new(), Use::Free));
        for (bytes, _) in &mut slots {
            bytes
                .try_reserve_exact(len + 63)
                .map_err(|_| "Not enough memory for video")?;
            bytes.resize(len + 63, 0);
        }
        Ok(Self {
            pool: Mutex::new(Pool { slots, count: 0 }),
            free: Condvar::new(),
        })
    }

    // Called only on the GUI thread between paints. The previous QImage is
    // already out of scope, so its slot can safely return to the decoder.
    fn take(&self) -> Option<(*const u8, u64)> {
        let mut pool = self.pool.lock().unwrap();
        let i = pool.slots.iter().position(|s| s.1 == Use::Ready)?;
        for (_, state) in &mut pool.slots {
            if *state == Use::Painting {
                *state = Use::Free;
            }
        }
        pool.slots[i].1 = Use::Painting;
        self.free.notify_one();
        Some((aligned(&mut pool.slots[i].0), pool.count))
    }
}

extern "C" fn lock(data: Handle, planes: *mut Handle) -> Handle {
    let buffers = unsafe { &*data.cast::<Buffers>() };
    let mut pool = buffers.pool.lock().unwrap();
    loop {
        if let Some(i) = pool.slots.iter().position(|s| s.1 == Use::Free) {
            pool.slots[i].1 = Use::Writing;
            unsafe { *planes = aligned(&mut pool.slots[i].0).cast() };
            return (i + 1) as Handle;
        }
        pool = buffers.free.wait(pool).unwrap();
    }
}

extern "C" fn display(data: Handle, picture: Handle) {
    let buffers = unsafe { &*data.cast::<Buffers>() };
    let mut pool = buffers.pool.lock().unwrap();
    for (_, state) in &mut pool.slots {
        if *state == Use::Ready {
            *state = Use::Free;
        }
    }
    pool.slots[picture as usize - 1].1 = Use::Ready;
    pool.count += 1;
    buffers.free.notify_one();
}

pub struct Player {
    pub(crate) raw: Handle,
    buffers: Box<Buffers>,
    _engine: Engine,
    pub width: u32,
    pub height: u32,
    pub pitch: u32,
    pub aspect: f64,
}
// libVLC allows moving its handles between threads. There is one owner at
// a time, and only the synchronized buffer pool is accessed by callbacks.
unsafe impl Send for Player {}
impl Player {
    pub fn audio(&self, volume: i32, muted: bool) {
        unsafe {
            libvlc_audio_set_volume(self.raw, volume.clamp(0, 200));
            libvlc_audio_set_mute(self.raw, muted.into());
        }
    }

    pub fn frame(&self) -> Option<(*const u8, u64)> {
        self.buffers.take()
    }
    pub fn state(&self) -> i32 {
        unsafe { libvlc_media_player_get_state(self.raw) }
    }
    pub fn time(&self) -> i64 {
        unsafe { libvlc_media_player_get_time(self.raw).max(0) }
    }
    pub fn length(&self) -> i64 {
        unsafe { libvlc_media_player_get_length(self.raw).max(0) }
    }
    pub fn play(&self) {
        unsafe { libvlc_media_player_play(self.raw); }
    }
    pub fn restart(&self) {
        unsafe {
            libvlc_media_player_stop(self.raw);
            libvlc_media_player_play(self.raw);
        }
    }
    pub fn pause(&self, paused: bool) {
        unsafe { libvlc_media_player_set_pause(self.raw, paused.into()) }
    }
    pub fn tracks(&self, audio: &mut i32, spu: &mut i32, restore: bool) {
        unsafe {
            if restore {
                if *audio >= -1 { libvlc_audio_set_track(self.raw, *audio); }
                if *spu >= -1 { libvlc_video_set_spu(self.raw, *spu); }
            } else {
                *audio = libvlc_audio_get_track(self.raw);
                *spu = libvlc_video_get_spu(self.raw);
            }
        }
    }
    pub fn seek(&self, time: i64) {
        unsafe { libvlc_media_player_set_time(self.raw, time) }
    }
}

impl Drop for Player {
    fn drop(&mut self) {
        // Stop and join the decoder before freeing its callback context.
        unsafe {
            libvlc_media_player_stop(self.raw);
            libvlc_media_player_release(self.raw);
        }
    }
}

// Called only on the serial metadata worker. Never use the playing media here.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rs_duration(path: *const c_char) -> i64 {
    thread_local! { static ENGINE: Option<Engine> = Engine::new().ok(); }
    ENGINE.with(|engine| {
        let Some(engine) = engine else { return 0 };
        unsafe {
            let raw = libvlc_media_new_path(engine.0, path);
            if raw.is_null() { return 0; }
            let media = Media(raw);
            if libvlc_media_parse_with_options(media.0, 0, 2000) != 0 { return 0; }
            let start = Instant::now();
            while libvlc_media_get_parsed_status(media.0) == 0 && start.elapsed().as_secs() < 3 {
                thread::sleep(Duration::from_millis(30));
            }
            libvlc_media_get_duration(media.0).max(0)
        }
    })
}

// A separate muted decoder for Home. The callback copies the pinned frame
// synchronously before the next player.frame() can release it.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rs_samples(
    path: *const c_char,
    fallback: bool,
    flag: *const std::ffi::c_void,
    cancelled: extern "C" fn(*const std::ffi::c_void) -> bool,
    context: Handle,
    receive: extern "C" fn(Handle, i64, *const u8, u32, u32, u32) -> bool,
) {
    let Ok(name) = unsafe { std::ffi::CStr::from_ptr(path) }.to_str() else { return };
    let file = Path::new(name);
    if !file.is_file() { return; }
    let duration = unsafe { rs_duration(path) };
    if duration <= 0 || cancelled(flag) { return; }
    let Ok(player) = Engine::new().and_then(|e| e.open_local(file, 0, true)) else { return };
    let mut prev = None;
    let fractions: &[f64] = if fallback { &[0.20] } else { &[0.10, 0.25, 0.40, 0.55, 0.70] };
    for &fraction in fractions {
        let mut target = (duration as f64 * fraction) as i64;
        if !fallback && duration > 300_000 { target = target.max(60_000); }
        if !fallback && duration > 120_000 { target = target.min(duration - 30_000); }
        if prev.is_some_and(|last| target - last <= 1500) { continue; }
        prev = Some(target);
        let started = Instant::now();
        let mut sought = false;
        while started.elapsed() < Duration::from_secs(4) {
            if cancelled(flag) || player.state() >= 6 { return; }
            if !sought && player.state() == 3 {
                player.seek(target);
                sought = true;
            }
            if let Some((frame, _)) = player.frame() {
                if sought && player.time() >= target && started.elapsed().as_millis() >= 100 {
                    if !receive(context, target, frame, player.width, player.height, player.pitch) {
                        return;
                    }
                    break;
                }
            }
            thread::sleep(Duration::from_millis(15));
        }
    }
}
