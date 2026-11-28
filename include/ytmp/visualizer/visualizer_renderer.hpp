#pragma once

#include "ytmp/visualizer/audio_analyzer.hpp"
#include <string>
#include <vector>

namespace ytmp {

enum class VisualizerType {
    Spectrum,
    Waveform,
    MirroredSpectrum,
    Columns
};

enum class VisualizerLook {
    Blocks,     // Unicode   ▂▃▄▅▆▇█
    Lines,      // Unicode ─ │ ┌ ┐
    Ascii       // ASCII . : | #
};

class VisualizerRenderer {
public:
    VisualizerRenderer();

    void set_type(VisualizerType type) { type_ = type; }
    VisualizerType get_type() const { return type_; }
    void cycle_type();

    void set_look(VisualizerLook look) { look_ = look; }
    VisualizerLook get_look() const { return look_; }
    void cycle_look();

    std::string get_type_name() const;
    std::string get_look_name() const;

    // Render visualizer into a curses window / region
    void render(
        int start_y, int start_x,
        int height, int width,
        AudioAnalyzer& analyzer,
        double time_pos,
        bool is_playing,
        const std::string& track_title = "",
        const std::string& track_artist = ""
    );

private:
    VisualizerType type_ = VisualizerType::Spectrum;
    VisualizerLook look_ = VisualizerLook::Blocks;

    void render_spectrum(
        int start_y, int start_x, int height, int width,
        AudioAnalyzer& analyzer, double time_pos, bool is_playing
    );

    void render_waveform(
        int start_y, int start_x, int height, int width,
        AudioAnalyzer& analyzer, double time_pos, bool is_playing
    );

    void render_mirrored(
        int start_y, int start_x, int height, int width,
        AudioAnalyzer& analyzer, double time_pos, bool is_playing
    );
};

} // namespace ytmp
