use std::ffi::c_void;

use librespot::playback::audio_backend::{Sink, SinkResult};
use librespot::playback::convert::Converter;
use librespot::playback::decoder::AudioPacket;

use crate::SharedCallbackGate;

pub struct CallbackSink {
    gate: SharedCallbackGate,
}
unsafe impl Send for CallbackSink {}
unsafe impl Sync for CallbackSink {}

impl CallbackSink {
    pub fn new(gate: SharedCallbackGate) -> Self {
        Self { gate }
    }
}

impl Sink for CallbackSink {
    fn write(&mut self, packet: AudioPacket, converter: &mut Converter) -> SinkResult<()> {
        if let AudioPacket::Samples(samples) = packet {
            let f32s = converter.f64_to_f32(&samples);
            if let Ok(guard) = self.gate.read() {
                if let Some(ref cb) = *guard {
                    if let Some(pcm_fn) = cb.pcm {
                        unsafe {
                            pcm_fn(f32s.as_ptr(), f32s.len() / 2, cb.userdata as *mut c_void)
                        };
                    }
                }
            }
        }
        Ok(())
    }
}
