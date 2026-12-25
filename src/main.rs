#![windows_subsystem = "windows"]
mod vlc;

use std::{
    env,
    ffi::{CStr, CString, c_char},
    path::PathBuf,
    ptr,
    sync::mpsc,
    thread::{self, JoinHandle},
    time::Instant,
};
use vlc::{Engine, Player, StartupAudio};

unsafe extern "C" {
    fn qt_run(session: *mut std::ffi::c_void, file: *const c_char, probe: bool) -> i32;
}

const PLAYING: i32 = 3;
const PAUSED: i32 = 4;
const ENDED: i32 = 6;
const ERROR: i32 = 7;
// Reference player.py L1196 and L13088. The animation begins after idle.
const OUT_MS: u64 = 650;
const IN_MS: u64 = 280;

struct Fade {
    from: f64,
    target: f64,
    start: u64,
}
impl Fade {
    fn value(&self, now: u64) -> f64 {
        let duration = if self.target == 0.0 { OUT_MS } else { IN_MS };
        let t = (now.saturating_sub(self.start) as f64 / duration as f64).min(1.0);
        let eased = if t < 0.5 {
            4.0 * t.powi(3)
        } else {
            1.0 - 4.0 * (1.0 - t).powi(3)
        };
        self.from + (self.target - self.from) * eased
    }
    fn update(&mut self, now: u64, show: bool) -> f64 {
        let target = if show { 1.0 } else { 0.0 };
        let current = self.value(now);
        if target != self.target {
            *self = Self {
                from: current,
                target,
                start: now,
            };
        }
        current
    }
}

type Loading = JoinHandle<Result<Player, &'static str>>;
type Request = (PathBuf, i64, i32, i32, usize, StartupAudio);
struct Session {
    started: Instant,
    request: Option<mpsc::Sender<Request>>,
    loading: Option<Loading>,
    player: Option<Player>,
    opened: u64,
    waiting_since: Option<u64>,
    retried: bool,
    last_move: u64,
    fade: Fade,
    error: CString,
}

#[repr(C)]
struct Frame {
    pixels: *const u8,
    count: u64,
    width: u32,
    height: u32,
    pitch: u32,
    aspect: f64,
    time: i64,
    length: i64,
    opacity: f64,
    state: i32,
    native: bool,
    compare: bool,
    changed: u32,
    receiver: usize,
}

impl Session {
    fn now(&self) -> u64 {
        self.started.elapsed().as_millis() as u64
    }

    fn update(&mut self, frame: &mut Frame, over_bar: bool, idle_ms: u32, show_paused: bool) -> Result<(), &'static str> {
        let now = self.now();
        if self.loading.as_ref().is_some_and(|j| j.is_finished()) {
            self.player = Some(
                self.loading
                    .take()
                    .unwrap()
                    .join()
                    .map_err(|_| "Loading failed")??,
            );
            let p = self.player.as_ref().unwrap();
            frame.width = p.width;
            frame.height = p.height;
            frame.pitch = p.pitch;
            frame.aspect = p.aspect;
            frame.native = p.native;
            self.waiting_since = Some(now);
            self.retried = false;
            self.last_move = now;
            eprintln!("media {} {} {} {}", now, p.width, p.height, p.pitch);
        }
        if self.waiting_since.is_some_and(|began| now - began > 20_000) {
            return Err("No video picture after 20 seconds");
        }
        let Some(p) = self.player.as_mut() else {
            return Ok(());
        };
        let state = p.state();
        if !p.native && let Some((data, count, width, height, aspect, changed)) =
            p.frame(state == PAUSED && frame.state == PAUSED, frame.compare, frame.receiver) {
            if frame.count == 0 {
                eprintln!("first_buffer {now}");
            }
            frame.pixels = data;
            frame.changed = changed;
            frame.count = count;
            frame.width = width;
            frame.height = height;
            frame.pitch = (width*4).next_multiple_of(64);
            frame.aspect = aspect;
        }
        frame.state = state;
        // Python's startup watchdog leaves opening and buffering alone.
        if !self.retried && self.waiting_since.is_some_and(|began| now - began >= 4000)
            && matches!(frame.state, 0 | 5 | ENDED)
        {
            self.retried = true;
            p.play();
        }
        if self.waiting_since.is_some_and(|began| now - began >= 8000)
            && matches!(frame.state, 0 | 5 | ENDED) {
            return Err("Playback stopped before the first picture");
        }
        if frame.state == ERROR {
            return Err("VLC could not play this file");
        }
        frame.time = p.time();
        // Keep the A2DP endpoint active through VLC's initial clock correction.
        // Audio-only playback can draw a placeholder before audio is running.
        #[cfg(windows)]
        if frame.time > 0 && state == PLAYING { drop(p.priming.take()); }
        frame.length = p.length();
        let show = (frame.state != PLAYING && (frame.state != PAUSED || show_paused))
            || over_bar || now - self.last_move < u64::from(idle_ms);
        frame.opacity = self.fade.update(now, show);
        Ok(())
    }
}

// Qt calls these functions serially on the GUI thread. No Rust borrow spans
// an event loop or a modal dialog. Error text stays owned by Session.
#[unsafe(no_mangle)]
extern "C" fn rs_open(s: &mut Session, file: *const c_char, start: i64, size: i32, output: i32, hwnd: usize,
                      volume: i32, muted: bool) {
    s.opened = s.now();
    let file = unsafe { CStr::from_ptr(file) }
        .to_string_lossy()
        .into_owned();
    let audio = StartupAudio { volume, muted, prime: s.request.is_some() && matches!(output, 0 | 1) };
    if let Some(tx) = s.request.take() {
        let _ = tx.send((PathBuf::from(file), start, size, output, hwnd, audio));
    } else {
        // Prepare VLC during teardown, but never share the video HWND between players.
        let (stopped, ready) = mpsc::channel();
        let next = thread::spawn(move || {
            let path = PathBuf::from(file);
            if !path.is_file() { return Err("Select an existing local video file"); }
            let engine = Engine::configured(size, output)?;
            ready.recv().map_err(|_| "Loading cancelled")?;
            engine.open(&path, start, hwnd, audio)
        });
        rs_stop(s);
        let _ = stopped.send(());
        s.loading = Some(next);
    }
}

#[unsafe(no_mangle)]
extern "C" fn rs_stop(s: &mut Session) {
    // Closing Home before the first open must wake the loader blocked in recv().
    drop(s.request.take());
    if let Some(job) = s.loading.take() { let _ = job.join(); }
    s.player = None;
    s.waiting_since = None;
}

#[unsafe(no_mangle)]
// Borrowed on the Qt thread only until the next session update or stop.
extern "C" fn rs_player(s: &Session) -> *mut std::ffi::c_void {
    s.player.as_ref().map_or(std::ptr::null_mut(), |p| p.raw)
}

#[unsafe(no_mangle)]
extern "C" fn rs_tracks(s: &mut Session, audio: &mut i32, spu: &mut i32, restore: bool) {
    if let Some(p) = &s.player {
        p.tracks(audio, spu, restore);
    }
}

#[unsafe(no_mangle)]
extern "C" fn rs_audio(s: &mut Session, volume: i32, muted: bool) {
    if let Some(p) = &s.player { p.audio(volume, muted); }
}

#[unsafe(no_mangle)]
extern "C" fn rs_update(s: &mut Session, frame: &mut Frame, over_bar: bool, idle_ms: u32, show_paused: bool) -> *const c_char {
    match s.update(frame, over_bar, idle_ms, show_paused) {
        Ok(()) => ptr::null(),
        Err(msg) => {
            s.error = CString::new(msg).unwrap();
            s.error.as_ptr()
        }
    }
}

#[unsafe(no_mangle)]
extern "C" fn rs_first_draw(s: &mut Session) {
    let now = s.now();
    s.waiting_since = None;
    s.last_move = now;
    eprintln!("first_draw {now} {}", now - s.opened);
}

#[unsafe(no_mangle)]
extern "C" fn rs_move(s: &mut Session) {
    s.last_move = s.now();
}

#[unsafe(no_mangle)]
extern "C" fn rs_toggle(s: &mut Session) {
    rs_move(s);
    if let Some(p) = &s.player {
        match p.state() {
            PLAYING => p.pause(true),
            PAUSED => p.pause(false),
            ENDED => p.restart(),
            _ => {}
        }
    }
}

#[unsafe(no_mangle)]
extern "C" fn rs_seek(s: &mut Session, ms: i64) {
    rs_move(s);
    if let Some(p) = &s.player {
        let length = p.length();
        if p.state() == ENDED && ms == 0 {
            p.restart();
        } else if length > 0 && p.state() != ENDED {
            p.seek(ms.clamp(0, (length - 500).max(0)));
        }
    }
}

#[cfg(windows)]
#[link(name = "shell32")]
unsafe extern "system" {
    fn SetCurrentProcessExplicitAppUserModelID(id: *const u16) -> i32;
}

fn main() {
    #[cfg(windows)]
    {
        let id: Vec<u16> = "SimplePlayer.App\0".encode_utf16().collect();
        unsafe { SetCurrentProcessExplicitAppUserModelID(id.as_ptr()) };
    }
    let started = Instant::now();
    let mut args = env::args().skip(1).peekable();
    let probe = args.peek().is_some_and(|arg| arg == "--probe");
    if probe {
        args.next();
    }
    let path = args.collect::<Vec<_>>().join("\n");
    if probe && (path.is_empty() || path.contains('\n')) {
        std::process::exit(2);
    }
    let file = CString::new(path).unwrap();
    let (tx, rx) = mpsc::channel::<Request>();
    let loading = thread::spawn(move || {
        // Prime the bundled engine while Qt starts or the user selects a file.
        let engine = Engine::new()?;
        eprintln!("engine {}", started.elapsed().as_millis());
        let (path, start, size, output, hwnd, audio) = rx.recv().map_err(|_| "Cancelled")?;
        if !path.is_file() {
            return Err("Select an existing local video file");
        }
        let engine = if size == 16 && output == 0 { engine } else { Engine::configured(size, output)? };
        engine.open(&path, start, hwnd, audio)
    });
    let mut session = Session {
        started,
        request: Some(tx),
        loading: Some(loading),
        player: None,
        opened: 0,
        waiting_since: None,
        retried: false,
        last_move: 0,
        fade: Fade {
            from: 1.0,
            target: 1.0,
            start: 0,
        },
        error: CString::default(),
    };
    let code = unsafe { qt_run(ptr::from_mut(&mut session).cast(), file.as_ptr(), probe) };
    rs_stop(&mut session);
    drop(session);
    std::process::exit(code);
}
