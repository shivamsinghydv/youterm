#include "ytmp/visualizer/audio_analyzer.hpp"
#include "ytmp/visualizer/fft.hpp"
#include "ytmp/common/subprocess.hpp"
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <thread>
#include <chrono>

namespace ytmp {

AudioAnalyzer::AudioAnalyzer(std::string fifo_path) : fifo_path_(std::move(fifo_path)) {}

AudioAnalyzer::~AudioAnalyzer() {
    reset();
}

void AudioAnalyzer::reset() {
    stop_flag_ = true;
    if (decoder_thread_ && decoder_thread_->joinable()) {
        decoder_thread_->join();
    }
    std::lock_guard<std::mutex> lock(samples_mutex_);
    samples_.clear();
}

void AudioAnalyzer::load_track(const std::string& filepath) {
    reset();
    stop_flag_ = false;

    if (!fifo_path_.empty() && access(fifo_path_.c_str(), R_OK) == 0) {
        decoder_thread_ = std::make_unique<std::thread>(&AudioAnalyzer::read_fifo_async, this, fifo_path_);
    } else if (!filepath.empty() && access(filepath.c_str(), R_OK) == 0) {
        decoder_thread_ = std::make_unique<std::thread>(&AudioAnalyzer::decode_file_async, this, filepath);
    }
}

void AudioAnalyzer::decode_file_async(const std::string& filepath) {
    // Run ffmpeg to decode audio into 16-bit 44.1kHz mono PCM
    std::vector<std::string> args = {
        "ffmpeg",
        "-v", "error",
        "-i", filepath,
        "-f", "s16le",
        "-ac", "1",
        "-ar", "44100",
        "-vn", "-sn",
        "-"
    };

    int pipe_fd[2];
    if (pipe(pipe_fd) < 0) return;

    pid_t pid = fork();
    if (pid < 0) {
        close(pipe_fd[0]);
        close(pipe_fd[1]);
        return;
    }

    if (pid == 0) {
        // Child
        close(pipe_fd[0]);
        dup2(pipe_fd[1], STDOUT_FILENO);
        close(pipe_fd[1]);

        int null_fd = open("/dev/null", O_RDWR);
        dup2(null_fd, STDERR_FILENO);
        close(null_fd);

        std::vector<char*> c_args;
        for (const auto& a : args) c_args.push_back(const_cast<char*>(a.c_str()));
        c_args.push_back(nullptr);

        execvp(c_args[0], c_args.data());
        _exit(127);
    }

    // Parent
    close(pipe_fd[1]);
    int read_fd = pipe_fd[0];

    std::vector<int16_t> local_buffer;
    char raw_buf[8192];

    while (!stop_flag_) {
        ssize_t bytes_read = read(read_fd, raw_buf, sizeof(raw_buf));
        if (bytes_read <= 0) break;

        size_t num_samples = bytes_read / sizeof(int16_t);
        const int16_t* ptr = reinterpret_cast<const int16_t*>(raw_buf);

        {
            std::lock_guard<std::mutex> lock(samples_mutex_);
            samples_.insert(samples_.end(), ptr, ptr + num_samples);
        }
    }

    close(read_fd);
    if (pid > 0) {
        kill(pid, SIGTERM);
        int st = 0;
        waitpid(pid, &st, 0);
    }
}

void AudioAnalyzer::read_fifo_async(const std::string& fifo_path) {
    int fd = open(fifo_path.c_str(), O_RDONLY | O_NONBLOCK);
    if (fd < 0) return;

    char raw_buf[4096];
    while (!stop_flag_) {
        ssize_t bytes_read = read(fd, raw_buf, sizeof(raw_buf));
        if (bytes_read > 0) {
            size_t num_samples = bytes_read / sizeof(int16_t);
            const int16_t* ptr = reinterpret_cast<const int16_t*>(raw_buf);
            {
                std::lock_guard<std::mutex> lock(samples_mutex_);
                // In FIFO mode, keep a sliding window of recent samples
                if (samples_.size() > 44100 * 5) {
                    samples_.erase(samples_.begin(), samples_.begin() + num_samples);
                }
                samples_.insert(samples_.end(), ptr, ptr + num_samples);
            }
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }
    close(fd);
}

SpectrumData AudioAnalyzer::get_spectrum(double time_pos, size_t num_bars, bool is_playing) {
    if (num_bars == 0) num_bars = 32;

    if (num_bars != prev_num_bars_) {
        prev_bars_.assign(num_bars, 0.0f);
        peak_bars_.assign(num_bars, 0.0f);
        peak_hold_counters_.assign(num_bars, 0);
        prev_num_bars_ = num_bars;
    }

    if (!is_playing) {
        // Decay to zero
        for (size_t i = 0; i < num_bars; ++i) {
            prev_bars_[i] *= 0.75f;
            if (peak_bars_[i] > 0.0f) {
                peak_bars_[i] -= 0.04f;
                if (peak_bars_[i] < 0.0f) peak_bars_[i] = 0.0f;
            }
        }
        return {prev_bars_, peak_bars_, peak_hold_counters_};
    }

    std::vector<double> window(1024, 0.0);
    bool has_real_samples = false;

    {
        std::lock_guard<std::mutex> lock(samples_mutex_);
        if (!samples_.empty()) {
            size_t center_idx = static_cast<size_t>(time_pos * 44100.0);
            size_t start_idx = (center_idx >= 512) ? (center_idx - 512) : 0;

            for (size_t i = 0; i < 1024 && (start_idx + i) < samples_.size(); ++i) {
                window[i] = static_cast<double>(samples_[start_idx + i]) / 32768.0;
            }
            has_real_samples = true;
        }
    }

    if (!has_real_samples) {
        return generate_procedural_spectrum(time_pos, num_bars, is_playing);
    }

    FFT::apply_hann_window(window);
    std::vector<double> magnitudes = FFT::compute_magnitudes(window);

    // Group 512 FFT bins into num_bars logarithmic bands (20 Hz to ~16 kHz)
    const double sample_rate = 44100.0;
    const double bin_freq = sample_rate / 1024.0; // ~43.06 Hz per bin
    const double min_freq = 25.0;
    const double max_freq = 16000.0;

    std::vector<float> current_raw(num_bars, 0.0f);

    for (size_t i = 0; i < num_bars; ++i) {
        double f_start = min_freq * std::pow(max_freq / min_freq, static_cast<double>(i) / num_bars);
        double f_end = min_freq * std::pow(max_freq / min_freq, static_cast<double>(i + 1) / num_bars);

        size_t b_start = static_cast<size_t>(f_start / bin_freq);
        size_t b_end = static_cast<size_t>(f_end / bin_freq);

        if (b_start >= magnitudes.size()) b_start = magnitudes.size() - 1;
        if (b_end >= magnitudes.size()) b_end = magnitudes.size() - 1;
        if (b_end < b_start) b_end = b_start;

        double sum = 0.0;
        size_t count = 0;
        for (size_t b = b_start; b <= b_end; ++b) {
            sum += magnitudes[b];
            count++;
        }
        double avg = (count > 0) ? (sum / count) : 0.0;

        // Equal-loudness curve correction (boost highs and high-mids slightly, boost sub-bass)
        double freq_ratio = static_cast<double>(i) / num_bars;
        double tilt = 1.0 + 1.8 * freq_ratio;
        avg *= tilt;

        // Logarithmic amplitude scaling (dB-like)
        float height = static_cast<float>(std::log10(1.0 + avg * 30.0) / 1.5);
        if (height < 0.0f) height = 0.0f;
        if (height > 1.0f) height = 1.0f;

        current_raw[i] = height;
    }

    // Apply attack/decay smoothing and peak physics
    for (size_t i = 0; i < num_bars; ++i) {
        float raw = current_raw[i];

        if (raw > prev_bars_[i]) {
            // Fast attack
            prev_bars_[i] = prev_bars_[i] * 0.3f + raw * 0.7f;
        } else {
            // Smooth decay
            prev_bars_[i] = prev_bars_[i] * 0.82f + raw * 0.18f;
        }

        // Peak indicator physics
        if (prev_bars_[i] >= peak_bars_[i]) {
            peak_bars_[i] = prev_bars_[i];
            peak_hold_counters_[i] = 4; // hold peak for 4 frames
        } else {
            if (peak_hold_counters_[i] > 0) {
                peak_hold_counters_[i]--;
            } else {
                peak_bars_[i] -= 0.035f; // gravity drop
                if (peak_bars_[i] < 0.0f) peak_bars_[i] = 0.0f;
            }
        }
    }

    return {prev_bars_, peak_bars_, peak_hold_counters_};
}

WaveformData AudioAnalyzer::get_waveform(double time_pos, size_t num_points, bool is_playing) {
    if (num_points == 0) num_points = 64;

    if (!is_playing) {
        return {std::vector<float>(num_points, 0.0f)};
    }

    std::vector<float> points(num_points, 0.0f);
    bool has_real_samples = false;

    {
        std::lock_guard<std::mutex> lock(samples_mutex_);
        if (!samples_.empty()) {
            size_t center_idx = static_cast<size_t>(time_pos * 44100.0);
            size_t window_size = 2048;
            size_t start_idx = (center_idx >= window_size / 2) ? (center_idx - window_size / 2) : 0;

            size_t step = window_size / num_points;
            if (step == 0) step = 1;

            for (size_t i = 0; i < num_points; ++i) {
                size_t idx = start_idx + i * step;
                if (idx < samples_.size()) {
                    points[i] = static_cast<float>(samples_[idx]) / 32768.0f;
                }
            }
            has_real_samples = true;
        }
    }

    if (!has_real_samples) {
        return generate_procedural_waveform(time_pos, num_points, is_playing);
    }

    return {points};
}

SpectrumData AudioAnalyzer::generate_procedural_spectrum(double time_pos, size_t num_bars, bool is_playing) {
    if (!is_playing) {
        for (size_t i = 0; i < num_bars; ++i) {
            prev_bars_[i] *= 0.75f;
            peak_bars_[i] *= 0.8f;
        }
        return {prev_bars_, peak_bars_, peak_hold_counters_};
    }

    double t = time_pos * 4.0;
    for (size_t i = 0; i < num_bars; ++i) {
        double freq_i = static_cast<double>(i) / num_bars;
        // Bouncing harmonic curves with beat oscillations
        double val = 0.5 * std::sin(t + i * 0.4) +
                     0.3 * std::sin(t * 2.3 + i * 0.7) +
                     0.2 * std::cos(t * 0.8 - i * 0.2);
        val = std::abs(val);
        // Bass prominence curve
        val *= std::exp(-0.8 * freq_i);
        val = std::clamp(val, 0.05, 0.95);

        float h = static_cast<float>(val);
        if (h > prev_bars_[i]) {
            prev_bars_[i] = prev_bars_[i] * 0.4f + h * 0.6f;
        } else {
            prev_bars_[i] = prev_bars_[i] * 0.85f + h * 0.15f;
        }

        if (prev_bars_[i] >= peak_bars_[i]) {
            peak_bars_[i] = prev_bars_[i];
            peak_hold_counters_[i] = 4;
        } else {
            if (peak_hold_counters_[i] > 0) {
                peak_hold_counters_[i]--;
            } else {
                peak_bars_[i] -= 0.035f;
                if (peak_bars_[i] < 0.0f) peak_bars_[i] = 0.0f;
            }
        }
    }

    return {prev_bars_, peak_bars_, peak_hold_counters_};
}

WaveformData AudioAnalyzer::generate_procedural_waveform(double time_pos, size_t num_points, bool is_playing) {
    if (!is_playing) {
        return {std::vector<float>(num_points, 0.0f)};
    }

    std::vector<float> pts(num_points, 0.0f);
    double t = time_pos * 6.0;
    for (size_t i = 0; i < num_points; ++i) {
        double phase = static_cast<double>(i) / num_points * 4.0 * FFT::kPi;
        double v = 0.6 * std::sin(phase + t) + 0.3 * std::sin(phase * 2.1 - t * 1.5);
        pts[i] = static_cast<float>(std::clamp(v, -0.9, 0.9));
    }
    return {pts};
}

} // namespace ytmp
