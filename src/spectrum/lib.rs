//! Spectral measurements shared by Auto DJ and library analysis.
//! Planning the same transform for every track is unnecessary. Share the
//! immutable plan and tables, and keep mutable scratch local to each call.
use rustfft::{Fft, FftPlanner, num_complex::Complex32};
use std::{
    f32::consts::TAU,
    sync::{Arc, LazyLock},
};

pub const RATE: usize = 12000;
pub const FRAMES: usize = 96;
pub const BANDS: usize = 12;
const WINDOW: usize = 4096;

struct Plan {
    fft: Arc<dyn Fft<f32>>,
    window: Vec<f32>,
    bins: Vec<usize>,
}

static PLAN: LazyLock<Plan> = LazyLock::new(|| {
    let window: Vec<_> = (0..WINDOW)
        .map(|i| 0.5 - 0.5 * (i as f32 * TAU / WINDOW as f32).cos())
        .collect();
    // Half-octave-like bands, including the sub and upper percussion ranges.
    let limits = [
        60., 95., 150., 230., 350., 530., 800., 1200., 1800., 2700., 4050.,
    ];
    let hz = RATE as f32 / WINDOW as f32;
    let bins: Vec<_> = (0..WINDOW / 2)
        .map(|i| limits.partition_point(|&n| n < hz * i as f32))
        .collect();
    Plan {
        fft: FftPlanner::new().plan_fft_forward(WINDOW),
        window,
        bins,
    }
});

pub struct Spectrum {
    pub timbre: [f32; BANDS],
    pub chroma: [f32; 12],
    pub slices: Vec<[f32; BANDS]>,
}

/// Analyze mono PCM at 12 kHz using the same bins for every track.
pub fn measure(pcm: &[f32]) -> Spectrum {
    let plan = &*PLAN;
    let mut timbre = [0.; BANDS];
    let mut chroma = [0.; 12];
    let mut slices = vec![[0.; BANDS]; FRAMES];
    let mut frame = vec![Complex32::default(); WINDOW];
    let mut scratch = vec![Complex32::default(); plan.fft.get_inplace_scratch_len()];
    let mut magnitudes = vec![0.; WINDOW / 2];
    let hz = RATE as f32 / WINDOW as f32;
    for (idx, chunk) in pcm.windows(WINDOW).step_by(1024).enumerate() {
        for ((z, &sample), &w) in frame.iter_mut().zip(chunk).zip(&plan.window) {
            *z = Complex32::new(sample * w, 0.);
        }
        plan.fft.process_with_scratch(&mut frame, &mut scratch);
        let mut bands = [0.; BANDS];
        for (i, (v, z)) in magnitudes.iter_mut().zip(&frame).enumerate() {
            *v = z.norm();
            bands[plan.bins[i]] += z.norm_sqr();
        }
        let slice = &mut slices[(idx * 1024 * FRAMES / pcm.len()).min(FRAMES - 1)];
        for (b, n) in bands.into_iter().enumerate() {
            let power = n.sqrt();
            timbre[b] += power;
            slice[b] += power;
        }
        for i in 20..760 {
            let (left, middle, right) = (magnitudes[i - 1], magnitudes[i], magnitudes[i + 1]);
            if middle < 0.01 || middle <= left || middle < right {
                continue;
            }
            let shift = 0.5 * (left - right) / (left - 2. * middle + right);
            let frequency = (i as f32 + shift) * hz;
            let midi = 69. + 12. * (frequency / 440.).log2();
            let note = (midi.round() as i32).rem_euclid(12) as usize;
            let weight = 1. - (midi.round() - midi).abs();
            chroma[note] += middle * weight / (1. + frequency / 1000.);
        }
    }
    Spectrum {
        timbre,
        chroma,
        slices,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn repeated_analysis_keeps_track_state_separate() {
        let tone: Vec<_> = (0..RATE)
            .map(|i| (TAU * 440. * i as f32 / RATE as f32).sin())
            .collect();
        let first = measure(&tone);
        assert!(first.chroma[9] > 0.);
        let silent = measure(&vec![0.; RATE]);
        assert_eq!(silent.chroma, [0.; 12]);
        assert_eq!(silent.timbre, [0.; BANDS]);
        assert_eq!(measure(&tone).slices, first.slices);
    }
}
