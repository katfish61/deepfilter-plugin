//! A small C interface to DeepFilterNet 3 for the audio plug-in.
//!
//! Differences from DeepFilterNet's own C API: the model is the one compiled into the library (no file
//! to ship), and no Rust panic can cross into the host: every call catches it and reports failure.

use std::panic::{catch_unwind, AssertUnwindSafe};

use df::tract::{DfParams, DfTract, RuntimeParams};
use ndarray::{ArrayView2, ArrayViewMut2};

pub struct Dfw(DfTract);

/// Create a mono DeepFilterNet 3 state at 48 kHz. `atten_lim_db`: the most it takes off (100 = no limit).
/// Returns NULL if it can't be created.
#[no_mangle]
pub extern "C" fn dfw_create(atten_lim_db: f32) -> *mut Dfw {
    catch_unwind(|| {
        let rp = RuntimeParams::default_with_ch(1).with_atten_lim(atten_lim_db);
        DfTract::new(DfParams::default(), &rp).ok().map(|m| Box::into_raw(Box::new(Dfw(m))))
    })
    .ok()
    .flatten()
    .unwrap_or(std::ptr::null_mut())
}

/// Samples per call (480 at 48 kHz: 10 ms).
#[no_mangle]
pub extern "C" fn dfw_frame_length(st: *const Dfw) -> usize {
    match unsafe { st.as_ref() } {
        Some(s) => s.0.hop_size,
        None => 0,
    }
}

#[no_mangle]
pub extern "C" fn dfw_set_atten_lim(st: *mut Dfw, lim_db: f32) {
    if let Some(s) = unsafe { st.as_mut() } {
        let _ = catch_unwind(AssertUnwindSafe(|| s.0.set_atten_lim(lim_db)));
    }
}

/// Clean one frame (`dfw_frame_length` samples, -1..1). Returns 0 on success, -1 on failure (then `output`
/// is left as it was).
#[no_mangle]
pub extern "C" fn dfw_process(st: *mut Dfw, input: *const f32, output: *mut f32) -> i32 {
    let Some(s) = (unsafe { st.as_mut() }) else { return -1 };
    if input.is_null() || output.is_null() {
        return -1;
    }
    let n = s.0.hop_size;
    let r = catch_unwind(AssertUnwindSafe(|| {
        let i = unsafe { ArrayView2::from_shape_ptr((1, n), input) };
        let o = unsafe { ArrayViewMut2::from_shape_ptr((1, n), output) };
        s.0.process(i, o).is_ok()
    }));
    if matches!(r, Ok(true)) { 0 } else { -1 }
}

#[no_mangle]
pub extern "C" fn dfw_free(st: *mut Dfw) {
    if !st.is_null() {
        let _ = catch_unwind(AssertUnwindSafe(|| unsafe { drop(Box::from_raw(st)) }));
    }
}
