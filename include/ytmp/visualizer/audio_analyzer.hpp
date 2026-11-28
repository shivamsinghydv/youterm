#pragma once

#include <vector>
#include <string>
#include <mutex>
#include <thread>
#include <atomic>
#include <cstdint>

namespace ytmp {

struct SpectrumData {
    std::vector<float> bars;       // 0.0 to 1.0
    std::vector<float> peaks;      // 0.0 to 1.0 (falling peak position)
    std::vector<int> peak_hold;    // frames remaining before peak drops
};

struct WaveformData {
    std::vector<float> points;     // -1.0 to +1.0
};

class AudioAnalyzer {
public:
    explicit AudioAnalyzer(std::string fifo_path = "");
    ~AudioAnalyzer();

    // Start loading/decoding audio for current track
    void load_track(const std::string& filepath);

    // Reset current audio stream
    void reset();

    // Compute frequency spectrum for current playback time
    SpectrumData get_spectrum(double time_pos, size_t num_bars, bool is_playing);

    // Compute waveform points for current playback time
    WaveformData get_waveform(double time_pos, size_t num_points, bool is_playing);

    bool has_audio_data() const { return !samples_.empty(); }

private:
    std::string fifo_path_;
    std::vector<int16_t> samples_;
    mutable std::mutex samples_mutex_;

    std::atomic<bool> stop_flag_{false};
    std::unique_ptr<std::thread> decoder_thread_;

    // Visualization physics smoothing state
    std::vector<float> prev_bars_;
    std::vector<float> peak_bars_;
    std::vector<int> peak_hold_counters_;
    size_t prev_num_bars_ = 0;

    void decode_file_async(const std::string& filepath);
    void read_fifo_async(const std::string& fifo_path);

    // Procedural fallback when audio is streaming or decoding in progress
    SpectrumData generate_procedural_spectrum(double time_pos, size_t num_bars, bool is_playing);
    WaveformData generate_procedural_waveform(double time_pos, size_t num_points, bool is_playing);
};

} // namespace ytmp
