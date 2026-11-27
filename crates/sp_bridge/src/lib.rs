use std::ffi::{c_char, c_void, CStr};

const ERR_ARG: i32 = -1;
const ERR_TODO: i32 = -2;

#[repr(C)]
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

pub struct SpBridgeHandle {
    _private: u8,
}

fn valid_cstr(ptr: *const c_char) -> bool {
    !ptr.is_null() && unsafe { CStr::from_ptr(ptr) }.to_str().is_ok()
}

fn stub(h: *mut SpBridgeHandle) -> i32 {
    if h.is_null() {
        ERR_ARG
    } else {
        ERR_TODO
    }
}

#[no_mangle]
pub extern "C" fn sp_bridge_create(
    cache_dir: *const c_char,
    _pcm: SpPcmCallback,
    _evt: SpEventCallback,
    _ud: *mut c_void,
) -> *mut SpBridgeHandle {
    if !valid_cstr(cache_dir) {
        return std::ptr::null_mut();
    }
    Box::into_raw(Box::new(SpBridgeHandle { _private: 0 }))
}

#[no_mangle]
pub extern "C" fn sp_bridge_connect_oauth(h: *mut SpBridgeHandle, tok: *const c_char) -> i32 {
    if valid_cstr(tok) {
        stub(h)
    } else {
        ERR_ARG
    }
}

#[no_mangle]
pub extern "C" fn sp_bridge_load_track(
    h: *mut SpBridgeHandle,
    uri: *const c_char,
    _pos: u32,
    _play: bool,
) -> i32 {
    if valid_cstr(uri) {
        stub(h)
    } else {
        ERR_ARG
    }
}

#[no_mangle]
pub extern "C" fn sp_bridge_pause(h: *mut SpBridgeHandle) -> i32 {
    stub(h)
}
#[no_mangle]
pub extern "C" fn sp_bridge_resume(h: *mut SpBridgeHandle) -> i32 {
    stub(h)
}
#[no_mangle]
pub extern "C" fn sp_bridge_seek(h: *mut SpBridgeHandle, _pos: u32) -> i32 {
    stub(h)
}
#[no_mangle]
pub extern "C" fn sp_bridge_stop(h: *mut SpBridgeHandle) -> i32 {
    stub(h)
}

/// # Safety
/// `h` must be null or a pointer returned by `sp_bridge_create` that has not been destroyed.
#[no_mangle]
pub unsafe extern "C" fn sp_bridge_destroy(h: *mut SpBridgeHandle) {
    if !h.is_null() {
        drop(Box::from_raw(h));
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::ffi::CString;
    use std::ptr::{null, null_mut};

    #[test]
    fn null_args_and_stub_lifecycle() {
        assert!(sp_bridge_create(null(), None, None, null_mut()).is_null());
        unsafe { sp_bridge_destroy(null_mut()) };

        let (dir, tok, uri) = (
            CString::new("/tmp/sp").unwrap(),
            CString::new("tok").unwrap(),
            CString::new("spotify:track:1").unwrap(),
        );
        assert_eq!(sp_bridge_connect_oauth(null_mut(), tok.as_ptr()), ERR_ARG);
        assert_eq!(
            sp_bridge_load_track(null_mut(), uri.as_ptr(), 0, true),
            ERR_ARG
        );
        for f in [sp_bridge_pause, sp_bridge_resume, sp_bridge_stop] {
            assert_eq!(f(null_mut()), ERR_ARG);
        }
        assert_eq!(sp_bridge_seek(null_mut(), 0), ERR_ARG);

        let h = sp_bridge_create(dir.as_ptr(), None, None, null_mut());
        assert!(!h.is_null());
        assert_eq!(sp_bridge_connect_oauth(h, null()), ERR_ARG);
        assert_eq!(sp_bridge_load_track(h, null(), 0, false), ERR_ARG);
        assert_eq!(sp_bridge_connect_oauth(h, tok.as_ptr()), ERR_TODO);
        assert_eq!(sp_bridge_load_track(h, uri.as_ptr(), 0, true), ERR_TODO);
        for f in [sp_bridge_pause, sp_bridge_resume, sp_bridge_stop] {
            assert_eq!(f(h), ERR_TODO);
        }
        assert_eq!(sp_bridge_seek(h, 500), ERR_TODO);
        unsafe { sp_bridge_destroy(h) };
    }
}
