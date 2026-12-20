//! A small C interface to DeepFilterNet 3 for the audio plug-in.
//!
//! Differences from DeepFilterNet's own C API: the model is the one compiled into the library (no file
//! to ship), it works at the host's sample rate (it resamples to and from the model's 48 kHz itself), and
//! no Rust panic can cross into the host: every call catches it and reports failure.

use std::panic::{catch_unwind, AssertUnwindSafe};

use df::tract::{DfParams, DfTract, RuntimeParams};
use ndarray::{ArrayView2, ArrayViewMut2};
use rubato::{FftFixedInOut, Resampler};

const MODEL_RATE: usize = 48000;
const MODEL_HOP: usize = 480; // 10 ms
const MODEL_DELAY: usize = 1440; // DeepFilterNet 3's own delay at 48 kHz (measured, tools/dfwtest)

/// Host rate <-> 48 kHz, one 10 ms frame at a time, with a fixed delay.
struct Rs {
    up: FftFixedInOut<f32>,
    down: FftFixedInOut<f32>,
    a: Vec<f32>,   // 48 kHz frame in
    b: Vec<f32>,   // 48 kHz frame out
    pad: Vec<f32>, // delay line in the 48 kHz domain, so the total delay is whole host samples
    pad_pos: usize,
}

pub struct Dfw {
    df: DfTract,
    rs: Option<Rs>,
    frame: usize, // host samples per call
    delay: usize, // host samples from input to output (on top of the caller's frame buffering)
}

/// The resamplers for `rate` (None at 48 kHz) and the total delay in host samples.
fn resamplers(rate: usize) -> Option<(Option<Rs>, usize, usize)> {
    if rate == MODEL_RATE {
        return Some((None, MODEL_HOP, MODEL_DELAY));
    }
    if !(8000..=192000).contains(&rate) || rate % 100 != 0 {
        return None;
    }
    let h = rate / 100; // 10 ms at the host rate
    // rubato's chunk size argument is a hint; asking for the output length gives exactly h <-> 480 here
    let up = FftFixedInOut::<f32>::new(rate, MODEL_RATE, MODEL_HOP, 1).ok()?;
    let down = FftFixedInOut::<f32>::new(MODEL_RATE, rate, h, 1).ok()?;
    if up.input_frames_next() != h || up.output_frames_next() != MODEL_HOP
        || down.input_frames_next() != MODEL_HOP || down.output_frames_next() != h
    {
        return None;
    }
    // delay in the 48 kHz domain, padded so that it converts to whole host samples
    let d48 = up.output_delay() + MODEL_DELAY;
    let g = MODEL_HOP / gcd(MODEL_HOP, h);
    let pad = (g - d48 % g) % g;
    let delay = (d48 + pad) * h / MODEL_HOP + down.output_delay();
    let rs = Rs { up, down, a: vec![0.0; MODEL_HOP], b: vec![0.0; MODEL_HOP], pad: vec![0.0; pad], pad_pos: 0 };
    Some((Some(rs), h, delay))
}

fn gcd(a: usize, b: usize) -> usize {
    if b == 0 { a } else { gcd(b, a % b) }
}

impl Dfw {
    fn process(&mut self, i: &[f32], o: &mut [f32]) -> bool {
        let df = &mut self.df;
        let mut model = |x: &[f32], y: &mut [f32]| {
            let xi = ArrayView2::from_shape((1, MODEL_HOP), x).unwrap();
            let yo = ArrayViewMut2::from_shape((1, MODEL_HOP), y).unwrap();
            df.process(xi, yo).is_ok()
        };
        let Some(r) = self.rs.as_mut() else { return model(i, o) };
        if r.up.process_into_buffer(&[i], &mut [&mut r.a[..]], None).is_err() {
            return false;
        }
        for v in r.a.iter_mut() {
            if !r.pad.is_empty() {
                std::mem::swap(v, &mut r.pad[r.pad_pos]);
                r.pad_pos = (r.pad_pos + 1) % r.pad.len();
            }
        }
        if !model(&r.a, &mut r.b) {
            return false;
        }
        r.down.process_into_buffer(&[&r.b[..]], &mut [o], None).is_ok()
    }
}

/// Create a mono DeepFilterNet 3 state for audio at `sample_rate` Hz (8–192 kHz, a multiple of 100 Hz).
/// `atten_lim_db`: the most it takes off (100 = no limit). Returns NULL if it can't be created.
#[no_mangle]
pub extern "C" fn dfw_create(atten_lim_db: f32, sample_rate: u32) -> *mut Dfw {
    catch_unwind(|| {
        let (rs, frame, delay) = resamplers(sample_rate as usize)?;
        let rp = RuntimeParams::default_with_ch(1).with_atten_lim(atten_lim_db);
        let df = DfTract::new(DfParams::default(), &rp).ok()?;
        if df.hop_size != MODEL_HOP {
            return None;
        }
        Some(Box::into_raw(Box::new(Dfw { df, rs, frame, delay })))
    })
    .ok()
    .flatten()
    .unwrap_or(std::ptr::null_mut())
}

/// Samples per call: 10 ms at the host rate (480 at 48 kHz, 441 at 44.1 kHz).
#[no_mangle]
pub extern "C" fn dfw_frame_length(st: *const Dfw) -> usize {
    unsafe { st.as_ref() }.map_or(0, |s| s.frame)
}

/// Delay from a frame going in to the same sound coming out, in host samples (1440 at 48 kHz).
#[no_mangle]
pub extern "C" fn dfw_delay(st: *const Dfw) -> usize {
    unsafe { st.as_ref() }.map_or(0, |s| s.delay)
}

#[no_mangle]
pub extern "C" fn dfw_set_atten_lim(st: *mut Dfw, lim_db: f32) {
    if let Some(s) = unsafe { st.as_mut() } {
        let _ = catch_unwind(AssertUnwindSafe(|| s.df.set_atten_lim(lim_db)));
    }
}

/// Clean one frame (`dfw_frame_length` samples, -1..1). Returns 0 on success, -1 on failure (then `output`
/// may hold anything: the caller should not use it).
#[no_mangle]
pub extern "C" fn dfw_process(st: *mut Dfw, input: *const f32, output: *mut f32) -> i32 {
    let Some(s) = (unsafe { st.as_mut() }) else { return -1 };
    if input.is_null() || output.is_null() {
        return -1;
    }
    let n = s.frame;
    let r = catch_unwind(AssertUnwindSafe(|| {
        let i = unsafe { std::slice::from_raw_parts(input, n) };
        let o = unsafe { std::slice::from_raw_parts_mut(output, n) };
        s.process(i, o)
    }));
    if matches!(r, Ok(true)) { 0 } else { -1 }
}

#[no_mangle]
pub extern "C" fn dfw_free(st: *mut Dfw) {
    if !st.is_null() {
        let _ = catch_unwind(AssertUnwindSafe(|| unsafe { drop(Box::from_raw(st)) }));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The resampling chain with the model swapped for a plain 1440-sample delay: the output must be
    /// the input delayed by exactly the reported delay.
    #[test]
    fn chain_delay_is_exact() {
        for rate in [44100usize, 88200, 96000, 32000, 176400, 192000] {
            let (rs, h, delay) = resamplers(rate).unwrap();
            let mut r = rs.unwrap();
            let mut line = vec![0.0f32; MODEL_DELAY];
            let mut lp = 0usize;
            // band-limited test signal: a few sines well below 16 kHz
            let n = h * 400;
            let sig: Vec<f32> = (0..n)
                .map(|k| {
                    let t = k as f32 / rate as f32;
                    0.3 * (2.0 * std::f32::consts::PI * 440.0 * t).sin()
                        + 0.2 * (2.0 * std::f32::consts::PI * 3170.0 * t).sin()
                        + 0.1 * (2.0 * std::f32::consts::PI * 9020.0 * t).sin()
                })
                .collect();
            let mut out = vec![0.0f32; n];
            for f in 0..n / h {
                let i = &sig[f * h..(f + 1) * h];
                r.up.process_into_buffer(&[i], &mut [&mut r.a[..]], None).unwrap();
                for v in r.a.iter_mut() {
                    if !r.pad.is_empty() {
                        std::mem::swap(v, &mut r.pad[r.pad_pos]);
                        r.pad_pos = (r.pad_pos + 1) % r.pad.len();
                    }
                }
                for k in 0..MODEL_HOP {
                    r.b[k] = line[lp];
                    line[lp] = r.a[k];
                    lp = (lp + 1) % MODEL_DELAY;
                }
                r.down.process_into_buffer(&[&r.b[..]], &mut [&mut out[f * h..(f + 1) * h]], None).unwrap();
            }
            // compare with the input shifted by `delay` and by neighbours, after the start-up
            let err = |d: usize| {
                let mut e = 0.0f32;
                for k in (n / 2)..n {
                    e = e.max((out[k] - sig[k - d]).abs());
                }
                e
            };
            let (e0, em, ep) = (err(delay), err(delay - 1), err(delay + 1));
            println!("{rate} Hz: frame {h}, delay {delay}: max error {e0:.5} (at -1: {em:.3}, +1: {ep:.3})");
            assert!(e0 < 0.01 && e0 < em / 10.0 && e0 < ep / 10.0, "{rate} Hz");
        }
    }
}
