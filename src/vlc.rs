use std::{
    ffi::{CString, c_char, c_int, c_void},
    path::Path,
    ptr,
    sync::{Arc, Condvar, Mutex},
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
    fn qt_local_media(engine: Handle, path: *const c_char) -> Handle;
    fn libvlc_video_get_size(player: Handle, num: u32, w: *mut u32, h: *mut u32) -> c_int;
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
    fn libvlc_media_player_set_hwnd(player: Handle, hwnd: Handle);
    fn libvlc_video_set_mouse_input(player: Handle, enabled: c_int);
    fn libvlc_video_set_key_input(player: Handle, enabled: c_int);
    fn libvlc_media_player_stop(player: Handle);
    fn libvlc_media_player_set_pause(player: Handle, paused: c_int);
    fn libvlc_media_player_get_state(player: Handle) -> c_int;
    fn libvlc_media_player_get_time(player: Handle) -> i64;
    fn libvlc_media_player_get_length(player: Handle) -> i64;
    fn libvlc_media_player_set_time(player: Handle, time: i64);
    fn libvlc_video_set_format(player: Handle, chroma: *const c_char, w: u32, h: u32, pitch: u32);
    fn libvlc_video_set_format_callbacks(player: Handle,
        setup: extern "C" fn(*mut Handle,*mut u8,*mut u32,*mut u32,*mut u32,*mut u32)->u32,
        cleanup: extern "C" fn(Handle));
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

pub struct StartupAudio {
    pub volume: i32,
    pub muted: bool,
    pub prime: bool,
}

#[cfg(windows)]
fn prime_bluetooth() -> Option<std::sync::mpsc::Sender<()>> {
    use std::sync::mpsc::{channel, Sender, Receiver};
    unsafe extern "C" {
        fn qt_prime_bluetooth(context: Handle, ready: extern "C" fn(Handle));
    }
    extern "C" fn ready(context: Handle) {
        // The native call is synchronous on this worker and never retains context.
        let (started, done) = unsafe { &*context.cast::<(Sender<()>, Receiver<()>)>() };
        if started.send(()).is_ok() {
            let _ = done.recv_timeout(Duration::from_secs(2));
        }
    }
    let (started, wait) = channel::<()>();
    let (finish, done) = channel::<()>();
    thread::Builder::new().spawn(move || {
        let mut context = (started, done);
        unsafe { qt_prime_bluetooth(ptr::from_mut(&mut context).cast(), ready) };
    }).ok()?;
    // Fail open on missing devices, unsupported endpoints or a slow driver.
    wait.recv_timeout(Duration::from_millis(900)).ok()?;
    Some(finish)
}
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

    pub fn open(self, path: &Path, start: i64, hwnd: usize, audio: StartupAudio) -> Result<Player, &'static str> {
        unsafe { qt_playback_log(self.0) };
        self.open_local(path, start, hwnd, Some(audio))
    }

    fn open_local(self, path: &Path, start: i64, hwnd: usize, audio: Option<StartupAudio>) -> Result<Player, &'static str> {
        let sampling = audio.is_none();
        let path =
            CString::new(path.to_str().ok_or("Unsupported path")?).map_err(|_| "Invalid path")?;
        let mut raw = unsafe { libvlc_media_new_path(self.0, path.as_ptr()) };
        if raw.is_null() {
            raw = unsafe { qt_local_media(self.0, path.as_ptr()) };
        }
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
        let (width, height, aspect, has_audio) = media.dimensions()?;
        let sound_only = width == 0;
        if sound_only && sampling { return Err("No picture to sample"); }
        let (width, height) = if sampling {
            (480, (480.0 / aspect).round().clamp(1.0, 4096.0) as u32)
        } else if sound_only {
            (320, 180)
        } else {
            // Cap decoded surface memory, not the input resolution.
            surface_size(width,height)
        };
        let pitch = (width * 4).next_multiple_of(64);
        let native = hwnd != 0 && !sampling && !sound_only;
        if native {
            // Limit queued decoder frames on the hardware path. Keep VLC's
            // automatic thread count for the software renderer and sampling.
            unsafe { libvlc_media_add_option(media.0, c":avcodec-threads=2".as_ptr()) };
        }
        // Native surfaces belong to VLC. Do not allocate three full RGB copies.
        let buffers = Arc::new(if native { Buffers::new(1, 1)? } else { Buffers::new(width, height)? });
        if sound_only {
            // A black surface lets the normal Qt transport work without video callbacks.
            let mut pool = buffers.pool.lock().unwrap();
            pool.slots[0].1 = Use::Ready;
            pool.count = 1;
        }
        let raw = unsafe { libvlc_media_player_new_from_media(media.0) };
        if raw.is_null() {
            return Err("Cannot create player");
        }
        let player = Player {
            #[cfg(windows)]
            priming: if has_audio && audio.as_ref().is_some_and(|a| a.prime && !a.muted && a.volume>0) {
                prime_bluetooth()
            } else { None },
            raw,
            native,
            output: Box::new(Output {
                active: Mutex::new(buffers),
                painting: Mutex::new(None),
                initial: (width,height),
            }),
            _engine: self,
            width,
            height,
            pitch,
            aspect,
        };
        // The Box stays put even as Player moves from the loading thread to Qt.
        unsafe {
            if native {
                // VLC 3 disables hardware decoding when memory callbacks are installed.
                libvlc_media_player_set_hwnd(raw, hwnd as Handle);
                libvlc_video_set_mouse_input(raw, 0);
                libvlc_video_set_key_input(raw, 0);
            } else {
                libvlc_video_set_callbacks(
                    raw,
                    lock,
                    ptr::null_mut(),
                    display,
                    if sampling || sound_only {
                        Arc::as_ptr(&player.output.active.lock().unwrap()).cast_mut().cast()
                    } else {
                        ptr::from_ref(&*player.output).cast_mut().cast()
                    },
                );
                if sampling || sound_only {
                    libvlc_video_set_format(raw, c"RV32".as_ptr(), width, height, pitch);
                } else {
                    libvlc_video_set_format_callbacks(raw, setup_video, cleanup_video);
                }
            }
            // Apply saved levels before the first sample and again at first draw
            // for outputs that only accept volume after playback has started.
            if let Some(a) = audio { player.audio(a.volume, a.muted); }
            if libvlc_media_player_play(raw) != 0 {
                return Err("Playback failed");
            }
        }
        Ok(player)
    }
}

impl Media {
    fn dimensions(&self) -> Result<(u32, u32, f64, bool), &'static str> {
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
            let mut audio = false;
            let mut video = false;
            for i in 0..n as usize {
                let t = &**tracks.add(i);
                audio |= t.kind == 0;
                video |= t.kind == 1;
                if size.is_some() || t.kind != 1 || t.video.is_null() {
                    continue;
                }
                let v = &*t.video;
                if v.width > 0 && v.height > 0 {
                    let sar = if v.sar_num > 0 && v.sar_den > 0 {
                        v.sar_num as f64 / v.sar_den as f64
                    } else {
                        1.0
                    };
                    size = Some((v.width, v.height, v.width as f64 * sar / v.height as f64));
                }
            }
            libvlc_media_tracks_release(tracks, n);
            // Transport streams may only report dimensions during decoding.
            if video && size.is_none() { return Ok((320,180,16.0/9.0,audio)); }
            size.or_else(|| audio.then_some((0, 0, 16.0 / 9.0)))
                .map(|(w,h,ratio)| (w,h,ratio,audio)).ok_or("No playable audio or video track")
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
    receiver: usize,
}
// Each VLC video output holds a separate pool. Keep the last painted frame
// alive through a format switch until Qt actually takes a replacement.
struct Output {
    active: Mutex<Arc<Buffers>>,
    painting: Mutex<Option<Arc<Buffers>>>,
    initial: (u32,u32),
}
extern "C" fn setup_video(opaque: *mut Handle, chroma: *mut u8, width: *mut u32, height: *mut u32,
    pitch: *mut u32, lines: *mut u32) -> u32 {
    unsafe {
        let out=&*(*opaque).cast::<Output>();
        let (w,mut h)=(*width,*height);
        // VLC may include codec padding before the output is running.
        if w == out.initial.0 && h.abs_diff(out.initial.1)<32 {
            h=out.initial.1;
        }
        if w==0 || h==0 {return 0;}
        let (w,h)=surface_size(w,h);
        let mut active=out.active.lock().unwrap();
        if active.size!=(w,h) || Arc::strong_count(&active)>1 {
            let Ok(next)=Buffers::new(w,h) else {return 0;};
            *active=Arc::new(next);
        }
        *opaque=Arc::into_raw(active.clone()).cast_mut().cast();
        ptr::copy_nonoverlapping(b"RV32".as_ptr(),chroma,4);
        *width=w;
        *height=h;
        *pitch=(w*4).next_multiple_of(64);
        *lines=h;
        1
    }
}
extern "C" fn cleanup_video(data: Handle) {
    unsafe {drop(Arc::from_raw(data.cast::<Buffers>()));}
}
fn surface_size(width:u32,height:u32)->(u32,u32) {
    let scale=(8192.0/width.max(height) as f64).min(1.0);
    ((width as f64*scale).round().max(1.) as u32,(height as f64*scale).round().max(1.) as u32)
}
struct Buffers {
    size: (u32,u32),
    visible: std::sync::OnceLock<f64>,
    pool: Mutex<Pool>,
    free: Condvar,
}

fn aligned(bytes: &mut [u8]) -> *mut u8 {
    let p = bytes.as_mut_ptr();
    p.wrapping_add(p.align_offset(64))
}

fn pixels(bytes: &[u8]) -> &[u8] {
    // Buffers::new adds 63 bytes for alignment, outside the image.
    let offset = bytes.as_ptr().align_offset(64);
    &bytes[offset..offset + bytes.len() - 63]
}

// Keep Qt's sampling origin fixed at the left edge. Only exclude a suffix
// after checking every row. Starting in the middle usually detects full
// motion immediately, even on letterboxed films.
fn changed_width(previous: &[u8], next: &[u8], width: u32) -> u32 {
    let pitch = (width * 4).next_multiple_of(64) as usize;
    let middle = previous.len() / pitch / 2 * pitch;
    let mut right = 0;
    for row in (middle..previous.len()).chain(0..middle).step_by(pitch) {
        let end = row + width as usize * 4;
        let mut start = row + right as usize * 4;
        while previous[start..end] != next[start..end] {
            // Advance in blocks to bound the number of extra comparisons.
            right += 64;
            if right >= width {
                return width;
            }
            start += 64 * 4;
        }
    }
    right
}

#[test]
fn repaint_covers_each_changed_pixel() {
    for width in [1u32, 63, 64, 65, 1919, 1920] {
        let pitch = (width * 4).next_multiple_of(64) as usize;
        let previous = vec![0; pitch * 5];
        let mut next = previous.clone();
        assert_eq!(changed_width(&previous, &next, width), 0);
        for y in 0..5 {
            for x in 0..width {
                let byte = y * pitch + x as usize * 4 + 2;
                next[byte] = 1;
                let right = changed_width(&previous, &next, width);
                assert!(right > x && right <= width);
                next[byte] = 0;
            }
        }
        next[0] = 1;
        next[4 * pitch + width as usize * 4 - 1] = 1;
        assert_eq!(changed_width(&previous, &next, width), width);
    }
}

impl Buffers {
    fn new(width:u32,height:u32) -> Result<Self, &'static str> {
        let len=((width*4).next_multiple_of(64)*height) as usize;
        let mut slots = std::array::from_fn(|_| (Vec::new(), Use::Free));
        for (bytes, _) in &mut slots {
            bytes
                .try_reserve_exact(len + 63)
                .map_err(|_| "Not enough memory for video")?;
            bytes.resize(len + 63, 0);
        }
        Ok(Self {
            size:(width,height),
            visible:Default::default(),
            pool: Mutex::new(Pool { slots, count: 0, receiver: 0 }),
            free: Condvar::new(),
        })
    }

    // Called only on the GUI thread between paints. The previous QImage is
    // already out of scope, so its slot can safely return to the decoder.
    fn take(&self, paused: bool, compare: bool, receiver: usize) -> Option<(*const u8, u64, u32)> {
        let mut pool = self.pool.lock().unwrap();
        pool.receiver = receiver;
        let i = pool.slots.iter().position(|s| s.1 == Use::Ready)?;
        let mut changed = u32::MAX;
        // VLC redisplays the paused picture. Keep the pinned slot only for an
        // exact match, since subtitles and seeks can change pixels during pause.
        if (paused || compare) && let Some((previous, _)) = pool.slots.iter().find(|s| s.1 == Use::Painting) {
            let previous = pixels(previous);
            let next = pixels(&pool.slots[i].0);
            if paused && previous == next {
                pool.slots[i].1 = Use::Free;
                self.free.notify_one();
                return None;
            }
            if compare {
                changed = changed_width(previous, next, self.size.0);
            }
        }
        for (_, state) in &mut pool.slots {
            if *state == Use::Painting {
                *state = Use::Free;
            }
        }
        pool.slots[i].1 = Use::Painting;
        self.free.notify_one();
        Some((aligned(&mut pool.slots[i].0), pool.count, changed))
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
    let receiver = pool.receiver;
    drop(pool);
    buffers.free.notify_one();
    if receiver != 0 {
        // rs_stop joins this decoder before Qt disposes of the video widget.
        unsafe extern "C" { fn qt_frame_ready(receiver: usize); }
        unsafe { qt_frame_ready(receiver); }
    }
}

pub struct Player {
    #[cfg(windows)]
    pub(crate) priming: Option<std::sync::mpsc::Sender<()>>,
    pub native: bool,
    pub(crate) raw: Handle,
    output: Box<Output>,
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

    pub fn frame(&self, paused: bool, compare: bool, receiver: usize) -> Option<(*const u8, u64, u32, u32, f64, u32)> {
        let active=self.output.active.lock().unwrap().clone();
        let (data,count,changed)=active.take(paused,compare,receiver)?;
        let (w,h)=active.size;
        let aspect=*active.visible.get_or_init(|| {
            if active.size==self.output.initial {return self.aspect;}
            let (mut x,mut y)=(0,0);
            if unsafe {libvlc_video_get_size(self.raw,0,&mut x,&mut y)}==0 &&
                x>0 && y>0 && x.abs_diff(w)<32 && y.abs_diff(h)<32 {
                return x as f64/y as f64;
            }
            w as f64/h as f64
        });
        *self.output.painting.lock().unwrap()=Some(active.clone());
        Some((data,count,w,h,aspect,changed))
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
// synchronously before the next player.frame call can release it.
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
    let Ok(player) = Engine::new().and_then(|e| e.open_local(file, 0, 0, None)) else { return };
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
            if let Some((frame, ..)) = player.frame(false, false, 0) {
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
