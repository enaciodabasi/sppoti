#![allow(clippy::not_unsafe_ptr_arg_deref)]

pub mod sink;

use std::ffi::{c_char, c_void, CStr, CString};
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::time::Duration;

use librespot::core::authentication::Credentials;
use librespot::core::cache::Cache;
use librespot::core::config::SessionConfig;
use librespot::core::session::Session;
use librespot::core::spotify_uri::SpotifyUri;
use librespot::oauth::OAuthClientBuilder;
use librespot::playback::config::PlayerConfig;
use librespot::playback::mixer::NoOpVolume;
use librespot::playback::player::{Player, PlayerEvent};

use crate::sink::CallbackSink;

const ERR_ARG: i32 = -1;

#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SpEventType {
    SessionReady = 1,
    TrackReady = 2,
    TrackEnded = 3,
    PositionUpdate = 4,
    Error = 5,
    Disconnected = 6,
}

pub type SpPcmCallback = Option<unsafe extern "C" fn(*const f32, usize, *mut c_void)>;
pub type SpEventCallback =
    Option<unsafe extern "C" fn(SpEventType, i32, u32, *const c_char, *mut c_void)>;

pub struct CallbackGate {
    pub pcm: SpPcmCallback,
    pub evt: SpEventCallback,
    pub userdata: usize,
}

pub type SharedCallbackGate = Arc<RwLock<Option<CallbackGate>>>;

pub struct SpBridgeHandle {
    runtime: tokio::runtime::Runtime,
    cache_dir: PathBuf,
    callbacks: SharedCallbackGate,
    state: Arc<BridgeState>,
}

struct BridgeState {
    player: Mutex<Option<Arc<Player>>>,
    session: Mutex<Option<Session>>,
    connected: AtomicBool,
}

unsafe fn valid_cstr<'a>(ptr: *const c_char) -> Option<&'a str> {
    if ptr.is_null() {
        None
    } else {
        CStr::from_ptr(ptr).to_str().ok()
    }
}

fn dispatch_event(
    gate: &SharedCallbackGate,
    event_type: SpEventType,
    code: i32,
    pos_ms: u32,
    msg: Option<&str>,
) {
    if let Ok(guard) = gate.read() {
        if let Some(ref cb) = *guard {
            if let Some(evt_fn) = cb.evt {
                let c_msg = msg.and_then(|s| CString::new(s).ok());
                let msg_ptr = c_msg.as_ref().map_or(std::ptr::null(), |c| c.as_ptr());
                unsafe {
                    evt_fn(
                        event_type,
                        code,
                        pos_ms,
                        msg_ptr,
                        cb.userdata as *mut c_void,
                    )
                };
            }
        }
    }
}

fn with_handle(
    h: *const SpBridgeHandle,
    f: impl FnOnce(&SpBridgeHandle) + std::panic::UnwindSafe,
) -> i32 {
    std::panic::catch_unwind(|| {
        if h.is_null() {
            ERR_ARG
        } else {
            f(unsafe { &*h });
            0
        }
    })
    .unwrap_or(ERR_ARG)
}

#[no_mangle]
pub extern "C" fn sp_bridge_create(
    dir: *const c_char,
    pcm: SpPcmCallback,
    evt: SpEventCallback,
    ud: *mut c_void,
) -> *mut SpBridgeHandle {
    std::panic::catch_unwind(|| {
        let _ = env_logger::Builder::from_env(
            env_logger::Env::default().default_filter_or("librespot=warn"),
        )
        .try_init();
        let dir_str = match unsafe { valid_cstr(dir) } {
            Some(s) => s,
            None => return std::ptr::null_mut(),
        };
        let rt = match tokio::runtime::Builder::new_multi_thread()
            .worker_threads(2)
            .enable_all()
            .build()
        {
            Ok(rt) => rt,
            Err(_) => return std::ptr::null_mut(),
        };
        Box::into_raw(Box::new(SpBridgeHandle {
            runtime: rt,
            cache_dir: PathBuf::from(dir_str),
            callbacks: Arc::new(RwLock::new(Some(CallbackGate {
                pcm,
                evt,
                userdata: ud as usize,
            }))),
            state: Arc::new(BridgeState {
                player: Mutex::new(None),
                session: Mutex::new(None),
                connected: AtomicBool::new(false),
            }),
        }))
    })
    .unwrap_or(std::ptr::null_mut())
}

async fn run_session_loop(
    session: Session,
    creds: Credentials,
    persist_creds: bool,
    state: Arc<BridgeState>,
    gate: SharedCallbackGate,
) -> Result<(), String> {
    session
        .connect(creds, persist_creds)
        .await
        .map_err(|e| e.to_string())?;

    state.connected.store(true, Ordering::SeqCst);
    *state.session.lock().unwrap() = Some(session.clone());
    dispatch_event(&gate, SpEventType::SessionReady, 0, 0, None);

    let player = Player::new(PlayerConfig::default(), session, Box::new(NoOpVolume), {
        let gate_sink = Arc::clone(&gate);
        move || Box::new(CallbackSink::new(gate_sink))
    });
    *state.player.lock().unwrap() = Some(player.clone());

    let mut rx = player.get_player_event_channel();
    while let Some(ev) = rx.recv().await {
        let (t, c, p, m) = match ev {
            PlayerEvent::Playing { position_ms, .. } => {
                (SpEventType::TrackReady, 0, position_ms, None)
            }
            PlayerEvent::TrackChanged { .. } => (SpEventType::TrackReady, 0, 0, None),
            PlayerEvent::EndOfTrack { .. } => (SpEventType::TrackEnded, 0, 0, None),
            PlayerEvent::PositionCorrection { position_ms, .. }
            | PlayerEvent::Seeked { position_ms, .. } => {
                (SpEventType::PositionUpdate, 0, position_ms, None)
            }
            PlayerEvent::Unavailable { track_id, .. } => {
                eprintln!("[sp_bridge] Track unavailable: {}", track_id);
                (SpEventType::Error, -1, 0, Some("Track unavailable"))
            }
            PlayerEvent::SessionDisconnected { .. } => {
                state.connected.store(false, Ordering::SeqCst);
                dispatch_event(
                    &gate,
                    SpEventType::Disconnected,
                    0,
                    0,
                    Some("Session disconnected"),
                );
                break;
            }
            _ => continue,
        };
        dispatch_event(&gate, t, c, p, m);
    }
    Ok(())
}

fn reset_session(handle: &SpBridgeHandle) {
    if let Some(p) = handle.state.player.lock().unwrap().take() {
        p.stop();
    }
    if let Some(s) = handle.state.session.lock().unwrap().take() {
        s.shutdown();
    }
    handle.state.connected.store(false, Ordering::SeqCst);
}

#[no_mangle]
pub extern "C" fn sp_bridge_connect_oauth(h: *mut SpBridgeHandle, tok: *const c_char) -> i32 {
    std::panic::catch_unwind(|| {
        if h.is_null() {
            return ERR_ARG;
        }
        let token_str = match unsafe { valid_cstr(tok) } {
            Some(s) if !s.is_empty() => s.to_string(),
            _ => return ERR_ARG,
        };
        let handle = unsafe { &*h };
        reset_session(handle);

        let (state, cache_dir) = (Arc::clone(&handle.state), handle.cache_dir.clone());
        let gate = Arc::clone(&handle.callbacks);

        handle.runtime.spawn(async move {
            let session = Session::new(
                SessionConfig::default(),
                Cache::new(Some(&cache_dir), None, None, None).ok(),
            );
            if let Err(err) = run_session_loop(
                session,
                Credentials::with_access_token(token_str),
                false,
                state,
                Arc::clone(&gate),
            )
            .await
            {
                dispatch_event(&gate, SpEventType::Error, -1, 0, Some(&err));
            }
        });
        0
    })
    .unwrap_or(ERR_ARG)
}

#[no_mangle]
pub extern "C" fn sp_bridge_connect_streaming(h: *mut SpBridgeHandle) -> i32 {
    std::panic::catch_unwind(|| {
        if h.is_null() {
            return ERR_ARG;
        }
        let handle = unsafe { &*h };
        reset_session(handle);

        let (state, cache_dir) = (Arc::clone(&handle.state), handle.cache_dir.clone());
        let gate = Arc::clone(&handle.callbacks);

        handle.runtime.spawn(async move {
            let config = SessionConfig::default();
            let cache = Cache::new(Some(&cache_dir), None, None, None).ok();

            if let Some(cached_creds) = cache.as_ref().and_then(|c| c.credentials()) {
                let session = Session::new(config.clone(), cache.clone());
                match run_session_loop(
                    session,
                    cached_creds,
                    false,
                    Arc::clone(&state),
                    Arc::clone(&gate),
                )
                .await
                {
                    Ok(()) => return,
                    Err(e) => {
                        eprintln!(
                            "[sp_bridge] Cached librespot credentials failed ({}), starting OAuth",
                            e
                        );
                    }
                }
            }

            let oauth_client = match OAuthClientBuilder::new(
                &config.client_id,
                "http://127.0.0.1:8898/login",
                vec!["streaming"],
            )
            .open_in_browser()
            .build()
            {
                Ok(c) => c,
                Err(e) => {
                    let msg = format!("Failed to initialize librespot OAuth: {}", e);
                    dispatch_event(&gate, SpEventType::Error, -1, 0, Some(&msg));
                    return;
                }
            };

            let token = match oauth_client.get_access_token_async().await {
                Ok(t) => t,
                Err(e) => {
                    let msg = format!("librespot OAuth failed: {}", e);
                    dispatch_event(&gate, SpEventType::Error, -1, 0, Some(&msg));
                    return;
                }
            };

            let session = Session::new(config, cache);
            if let Err(err) = run_session_loop(
                session,
                Credentials::with_access_token(token.access_token),
                true,
                state,
                Arc::clone(&gate),
            )
            .await
            {
                dispatch_event(&gate, SpEventType::Error, -1, 0, Some(&err));
            }
        });
        0
    })
    .unwrap_or(ERR_ARG)
}

#[no_mangle]
pub extern "C" fn sp_bridge_load_track(
    h: *mut SpBridgeHandle,
    uri: *const c_char,
    pos: u32,
    play: bool,
) -> i32 {
    std::panic::catch_unwind(|| {
        if h.is_null() {
            return ERR_ARG;
        }
        let parsed = match unsafe { valid_cstr(uri) }.and_then(|s| SpotifyUri::from_uri(s).ok()) {
            Some(u @ SpotifyUri::Track { .. }) => u,
            _ => return ERR_ARG,
        };
        let handle = unsafe { &*h };

        let player_guard = handle.state.player.lock().unwrap();
        match player_guard.as_ref() {
            Some(p) => {
                p.load(parsed, play, pos);
                0
            }
            None => ERR_ARG,
        }
    })
    .unwrap_or(ERR_ARG)
}

#[no_mangle]
pub extern "C" fn sp_bridge_pause(h: *mut SpBridgeHandle) -> i32 {
    with_handle(h, |h| {
        if let Some(p) = h.state.player.lock().unwrap().as_ref() {
            p.pause();
        }
    })
}

#[no_mangle]
pub extern "C" fn sp_bridge_resume(h: *mut SpBridgeHandle) -> i32 {
    with_handle(h, |h| {
        if let Some(p) = h.state.player.lock().unwrap().as_ref() {
            p.play();
        }
    })
}

#[no_mangle]
pub extern "C" fn sp_bridge_seek(h: *mut SpBridgeHandle, pos: u32) -> i32 {
    with_handle(h, |h| {
        if let Some(p) = h.state.player.lock().unwrap().as_ref() {
            p.seek(pos);
        }
    })
}

#[no_mangle]
pub extern "C" fn sp_bridge_stop(h: *mut SpBridgeHandle) -> i32 {
    with_handle(h, |h| {
        if let Some(p) = h.state.player.lock().unwrap().as_ref() {
            p.stop();
        }
    })
}

/// # Safety
/// `h` must be null or a valid pointer from `sp_bridge_create`.
#[no_mangle]
pub unsafe extern "C" fn sp_bridge_destroy(h: *mut SpBridgeHandle) {
    let _ = std::panic::catch_unwind(|| {
        if !h.is_null() {
            let handle = unsafe { Box::from_raw(h) };
            if let Ok(mut guard) = handle.callbacks.write() {
                guard.take();
            }
            if let Some(p) = handle.state.player.lock().unwrap().take() {
                p.stop();
            }
            if let Some(s) = handle.state.session.lock().unwrap().take() {
                s.shutdown();
            }
            handle.runtime.shutdown_timeout(Duration::from_millis(100));
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;
    use librespot::playback::audio_backend::Sink;
    use librespot::playback::convert::Converter;
    use librespot::playback::decoder::AudioPacket;
    use std::ffi::CString;
    use std::ptr::{null, null_mut};
    use std::sync::atomic::{AtomicUsize, Ordering};

    static PCM_FRAMES: AtomicUsize = AtomicUsize::new(0);

    unsafe extern "C" fn test_pcm(frames: *const f32, count: usize, _ud: *mut c_void) {
        assert!(!frames.is_null());
        PCM_FRAMES.fetch_add(count, Ordering::SeqCst);
    }

    #[test]
    fn test_callback_sink_write_and_gate_suppression() {
        let gate = Arc::new(RwLock::new(Some(CallbackGate {
            pcm: Some(test_pcm),
            evt: None,
            userdata: 0,
        })));

        let mut sink = CallbackSink::new(Arc::clone(&gate));
        let mut conv = Converter::new(None);
        let packet = AudioPacket::Samples(vec![0.5, -0.5, 0.25, -0.25]);

        PCM_FRAMES.store(0, Ordering::SeqCst);
        sink.write(packet, &mut conv).unwrap();
        assert_eq!(PCM_FRAMES.load(Ordering::SeqCst), 2);

        gate.write().unwrap().take();
        sink.write(AudioPacket::Samples(vec![1.0, 1.0]), &mut conv)
            .unwrap();
        assert_eq!(PCM_FRAMES.load(Ordering::SeqCst), 2);
    }

    #[test]
    fn test_invalid_utf8_and_null_args() {
        assert!(sp_bridge_create(null(), None, None, null_mut()).is_null());
        unsafe { sp_bridge_destroy(null_mut()) };

        let invalid_bytes = [0xff, 0xff, 0x00];
        let invalid_ptr = invalid_bytes.as_ptr() as *const c_char;
        assert!(sp_bridge_create(invalid_ptr, None, None, null_mut()).is_null());

        let dir = CString::new("/tmp/sp_test").unwrap();
        let h = sp_bridge_create(dir.as_ptr(), None, None, null_mut());
        assert!(!h.is_null());

        assert_eq!(sp_bridge_connect_oauth(h, invalid_ptr), ERR_ARG);
        assert_eq!(sp_bridge_load_track(h, invalid_ptr, 0, false), ERR_ARG);
        unsafe { sp_bridge_destroy(h) };
    }

    #[test]
    fn test_unauthenticated_load_track_fails() {
        let dir = CString::new("/tmp/sp_test").unwrap();
        let h = sp_bridge_create(dir.as_ptr(), None, None, null_mut());
        assert!(!h.is_null());

        let uri = CString::new("spotify:track:4cOdK2wGLETKBW3PvgPWqT").unwrap();
        assert_ne!(sp_bridge_load_track(h, uri.as_ptr(), 0, false), 0);

        unsafe { sp_bridge_destroy(h) };
    }

    #[test]
    fn test_lifecycle_and_transport() {
        let dir = CString::new("/tmp/sp_test").unwrap();
        let tok = CString::new("any_token").unwrap();
        let h = sp_bridge_create(dir.as_ptr(), None, None, null_mut());
        assert!(!h.is_null());

        assert_eq!(sp_bridge_connect_oauth(h, tok.as_ptr()), 0);
        for f in [sp_bridge_pause, sp_bridge_resume, sp_bridge_stop] {
            assert_eq!(f(h), 0);
        }
        assert_eq!(sp_bridge_seek(h, 500), 0);
        unsafe { sp_bridge_destroy(h) };
    }
}
