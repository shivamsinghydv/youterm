#include "ytmp/visualizer/fft.hpp"
#include <cassert>
#include <iostream>
#include <cmath>
#include <functional>

void register_test(const std::string& name, std::function<void()> func);

static void test_fft_power_of_two() {
    // 1024-sample 440 Hz sine wave at 44100 Hz
    const size_t N = 1024;
    const double sample_rate = 44100.0;
    const double freq = 440.0;

    std::vector<double> samples(N);
    for (size_t i = 0; i < N; ++i) {
        samples[i] = std::sin(2.0 * ytmp::FFT::kPi * freq * i / sample_rate);
    }

    ytmp::FFT::apply_hann_window(samples);
    std::vector<double> mags = ytmp::FFT::compute_magnitudes(samples);

    // Peak bin should be near 440 Hz
    // bin_freq = sample_rate / N = 44100/1024 ≈ 43.07 Hz
    // Expected peak bin ≈ 440/43.07 ≈ 10
    size_t peak_bin = 0;
    double peak_val = 0.0;
    for (size_t i = 1; i < mags.size(); ++i) {
        if (mags[i] > peak_val) {
            peak_val = mags[i];
            peak_bin = i;
        }
    }

    double bin_freq = sample_rate / N;
    double detected_hz = peak_bin * bin_freq;

    // Should land within ±2 bins of 440 Hz
    assert(std::abs(detected_hz - freq) < bin_freq * 2.5 &&
           "FFT peak should be near 440 Hz");
    assert(peak_val > 0.1 && "FFT peak magnitude should be significant");
}

static void test_fft_dc_signal() {
    // DC signal (constant 1.0) → energy should be in bin 0
    const size_t N = 512;
    std::vector<double> samples(N, 1.0);

    std::vector<double> mags = ytmp::FFT::compute_magnitudes(samples);

    // Bin 0 should dominate
    assert(mags[0] > mags[1]);
    assert(mags[0] > 0.5 && "DC component should be large in bin 0");
}

static void test_fft_hann_window_symmetry() {
    // Hann window should be symmetric and peak at center
    const size_t N = 128;
    std::vector<double> samples(N, 1.0);
    ytmp::FFT::apply_hann_window(samples);

    // First and last samples should be near 0
    assert(samples[0] < 0.01);
    assert(samples[N-1] < 0.01);

    // Middle sample should be near 1.0
    assert(samples[N/2] > 0.95 && samples[N/2] <= 1.0);
}

static void test_fft_nyquist_bins() {
    // Output of compute_magnitudes should have N/2 bins
    std::vector<double> s(256, 0.5);
    auto mags = ytmp::FFT::compute_magnitudes(s);
    assert(mags.size() == 128 && "compute_magnitudes should return N/2 bins");
}

struct AutoRegisterFFT {
    AutoRegisterFFT() {
        register_test("FFT: Sine Wave Peak Detection (440 Hz)", test_fft_power_of_two);
        register_test("FFT: DC Signal Energy in Bin 0",         test_fft_dc_signal);
        register_test("FFT: Hann Window Symmetry",              test_fft_hann_window_symmetry);
        register_test("FFT: Output Nyquist Bin Count",          test_fft_nyquist_bins);
    }
} g_auto_register_fft;
