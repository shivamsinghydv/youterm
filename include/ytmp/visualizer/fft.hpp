#pragma once

#include <vector>
#include <complex>
#include <cmath>
#include <cstddef>

namespace ytmp {

using Complex = std::complex<double>;

class FFT {
public:
    static constexpr double kPi = 3.14159265358979323846;

    // Apply Hann window to input samples
    static void apply_hann_window(std::vector<double>& samples) {
        size_t n = samples.size();
        if (n <= 1) return;
        for (size_t i = 0; i < n; ++i) {
            double multiplier = 0.5 * (1.0 - std::cos(2.0 * kPi * i / (n - 1)));
            samples[i] *= multiplier;
        }
    }

    // In-place Cooley-Tukey Radix-2 FFT (size must be power of 2)
    static void transform(std::vector<Complex>& a) {
        size_t n = a.size();
        if (n <= 1) return;

        // Bit-reversal permutation
        for (size_t i = 1, j = 0; i < n; ++i) {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) {
                j ^= bit;
            }
            j ^= bit;
            if (i < j) {
                std::swap(a[i], a[j]);
            }
        }

        // Cooley-Tukey butterflies
        for (size_t len = 2; len <= n; len <<= 1) {
            double angle = -2.0 * kPi / len;
            Complex wlen(std::cos(angle), std::sin(angle));
            for (size_t i = 0; i < n; i += len) {
                Complex w(1.0, 0.0);
                for (size_t j = 0; j < len / 2; ++j) {
                    Complex u = a[i + j];
                    Complex v = a[i + j + len / 2] * w;
                    a[i + j] = u + v;
                    a[i + j + len / 2] = u - v;
                    w *= wlen;
                }
            }
        }
    }

    // Compute magnitudes from time-domain real samples
    static std::vector<double> compute_magnitudes(const std::vector<double>& real_samples) {
        size_t n = real_samples.size();
        std::vector<Complex> comp(n);
        for (size_t i = 0; i < n; ++i) {
            comp[i] = Complex(real_samples[i], 0.0);
        }

        transform(comp);

        // Magnitude for first n/2 bins
        size_t half_n = n / 2;
        std::vector<double> magnitudes(half_n);
        for (size_t i = 0; i < half_n; ++i) {
            magnitudes[i] = std::abs(comp[i]) / (n / 2.0);
        }

        return magnitudes;
    }
};

} // namespace ytmp
