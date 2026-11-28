#include "ytmp/visualizer/visualizer_renderer.hpp"
#include <ncurses.h>
#include <algorithm>
#include <cmath>

namespace ytmp {

VisualizerRenderer::VisualizerRenderer() = default;

void VisualizerRenderer::cycle_type() {
    switch (type_) {
        case VisualizerType::Spectrum:
            type_ = VisualizerType::Waveform;
            break;
        case VisualizerType::Waveform:
            type_ = VisualizerType::MirroredSpectrum;
            break;
        case VisualizerType::MirroredSpectrum:
            type_ = VisualizerType::Columns;
            break;
        case VisualizerType::Columns:
            type_ = VisualizerType::Spectrum;
            break;
    }
}

void VisualizerRenderer::cycle_look() {
    switch (look_) {
        case VisualizerLook::Blocks:
            look_ = VisualizerLook::Lines;
            break;
        case VisualizerLook::Lines:
            look_ = VisualizerLook::Ascii;
            break;
        case VisualizerLook::Ascii:
            look_ = VisualizerLook::Blocks;
            break;
    }
}

std::string VisualizerRenderer::get_type_name() const {
    switch (type_) {
        case VisualizerType::Spectrum: return "Spectrum Analyzer";
        case VisualizerType::Waveform: return "Waveform / Oscilloscope";
        case VisualizerType::MirroredSpectrum: return "Mirrored Stereo Spectrum";
        case VisualizerType::Columns: return "Solid Columns";
    }
    return "Spectrum";
}

std::string VisualizerRenderer::get_look_name() const {
    switch (look_) {
        case VisualizerLook::Blocks: return "Unicode Blocks";
        case VisualizerLook::Lines: return "Lines";
        case VisualizerLook::Ascii: return "ASCII";
    }
    return "Blocks";
}

static int get_color_for_height(double ratio) {
    if (ratio < 0.35) {
        return 10; // Cyan
    } else if (ratio < 0.65) {
        return 11; // Green
    } else if (ratio < 0.85) {
        return 12; // Yellow
    } else {
        return 13; // Red / Magenta
    }
}

void VisualizerRenderer::render(
    int start_y, int start_x,
    int height, int width,
    AudioAnalyzer& analyzer,
    double time_pos,
    bool is_playing,
    const std::string& track_title,
    const std::string& track_artist
) {
    if (height <= 3 || width <= 10) return;

    // Header info line
    attron(A_BOLD);
    std::string info = "[ Visualizer: " + get_type_name() + " (" + get_look_name() + ") | Space/m: Change Mode | L: Look ]";
    mvprintw(start_y, start_x + 2, "%s", info.c_str());
    attroff(A_BOLD);

    if (!track_title.empty()) {
        std::string meta = track_title;
        if (!track_artist.empty()) meta += " - " + track_artist;
        if (static_cast<int>(meta.size()) > width - 4) {
            meta = meta.substr(0, width - 7) + "...";
        }
        attron(COLOR_PAIR(5) | A_BOLD); // PAIR_PLAYING
        mvprintw(start_y + 1, start_x + 2, ">>> %s", meta.c_str());
        attroff(COLOR_PAIR(5) | A_BOLD);
    }

    int viz_y = start_y + 3;
    int viz_h = height - 4;
    int viz_x = start_x + 1;
    int viz_w = width - 2;

    if (viz_h <= 1 || viz_w <= 2) return;

    switch (type_) {
        case VisualizerType::Spectrum:
        case VisualizerType::Columns:
            render_spectrum(viz_y, viz_x, viz_h, viz_w, analyzer, time_pos, is_playing);
            break;
        case VisualizerType::Waveform:
            render_waveform(viz_y, viz_x, viz_h, viz_w, analyzer, time_pos, is_playing);
            break;
        case VisualizerType::MirroredSpectrum:
            render_mirrored(viz_y, viz_x, viz_h, viz_w, analyzer, time_pos, is_playing);
            break;
    }
}

void VisualizerRenderer::render_spectrum(
    int start_y, int start_x, int height, int width,
    AudioAnalyzer& analyzer, double time_pos, bool is_playing
) {
    static const char* kUtf8Blocks[] = {
        " ", " ", "▂", "▃", "▄", "▅", "▆", "▇", "█"
    };

    // Determine bar spacing: 1 char per bar or 2 chars per bar (ncmpcpp style)
    int bar_width = (width > 60) ? 2 : 1;
    size_t num_bars = width / (bar_width + 1);
    if (num_bars < 8) num_bars = 8;
    if (num_bars > 128) num_bars = 128;

    SpectrumData data = analyzer.get_spectrum(time_pos, num_bars, is_playing);

    for (size_t i = 0; i < num_bars; ++i) {
        int x = start_x + static_cast<int>(i) * (bar_width + 1);
        if (x + bar_width > start_x + width) break;

        float val = (i < data.bars.size()) ? data.bars[i] : 0.0f;
        float peak = (i < data.peaks.size()) ? data.peaks[i] : 0.0f;

        val = std::clamp(val, 0.0f, 1.0f);
        peak = std::clamp(peak, 0.0f, 1.0f);

        // Height in 1/8th blocks
        int total_eighths = static_cast<int>(val * height * 8.0f);
        int full_cells = total_eighths / 8;
        int rem_eighths = total_eighths % 8;

        int peak_row = start_y + height - 1 - static_cast<int>(peak * (height - 1));

        for (int row = 0; row < height; ++row) {
            int y = start_y + height - 1 - row;
            double height_ratio = static_cast<double>(row) / height;
            int color_pair = get_color_for_height(height_ratio);

            attron(COLOR_PAIR(color_pair) | A_BOLD);

            if (row < full_cells) {
                // Full block
                for (int b = 0; b < bar_width; ++b) {
                    if (look_ == VisualizerLook::Blocks) {
                        mvprintw(y, x + b, "%s", "█");
                    } else if (look_ == VisualizerLook::Lines) {
                        mvprintw(y, x + b, "%s", "│");
                    } else {
                        mvprintw(y, x + b, "%c", '#');
                    }
                }
            } else if (row == full_cells && rem_eighths > 0 && type_ != VisualizerType::Columns) {
                // Partial block
                for (int b = 0; b < bar_width; ++b) {
                    if (look_ == VisualizerLook::Blocks) {
                        mvprintw(y, x + b, "%s", kUtf8Blocks[rem_eighths]);
                    } else if (look_ == VisualizerLook::Lines) {
                        mvprintw(y, x + b, "%s", "─");
                    } else {
                        mvprintw(y, x + b, "%c", (rem_eighths > 4 ? ':' : '.'));
                    }
                }
            } else {
                // Empty space, check peak
                if (y == peak_row && is_playing && peak > 0.05f) {
                    attroff(COLOR_PAIR(color_pair) | A_BOLD);
                    attron(COLOR_PAIR(14) | A_BOLD); // White/Bright Peak
                    for (int b = 0; b < bar_width; ++b) {
                        mvprintw(y, x + b, "%s", look_ == VisualizerLook::Blocks ? "▔" : "-");
                    }
                    attroff(COLOR_PAIR(14) | A_BOLD);
                    attron(COLOR_PAIR(color_pair) | A_BOLD);
                } else {
                    for (int b = 0; b < bar_width; ++b) {
                        mvaddch(y, x + b, ' ');
                    }
                }
            }

            attroff(COLOR_PAIR(color_pair) | A_BOLD);
        }
    }
}

void VisualizerRenderer::render_waveform(
    int start_y, int start_x, int height, int width,
    AudioAnalyzer& analyzer, double time_pos, bool is_playing
) {
    size_t num_points = width;
    WaveformData data = analyzer.get_waveform(time_pos, num_points, is_playing);

    int mid_y = start_y + height / 2;

    // Draw center baseline
    attron(COLOR_PAIR(10));
    for (int x = 0; x < width; ++x) {
        mvaddch(mid_y, start_x + x, '.');
    }
    attroff(COLOR_PAIR(10));

    // Draw wave points
    for (size_t i = 0; i < data.points.size(); ++i) {
        int x = start_x + static_cast<int>(i);
        float amp = data.points[i];
        int offset = static_cast<int>(amp * (height / 2 - 1));
        int y = mid_y - offset;

        if (y < start_y) y = start_y;
        if (y >= start_y + height) y = start_y + height - 1;

        double ratio = std::abs(amp);
        int color_pair = get_color_for_height(ratio);

        attron(COLOR_PAIR(color_pair) | A_BOLD);
        if (look_ == VisualizerLook::Blocks) {
            mvprintw(y, x, "%s", (amp >= 0.0f ? "▀" : "▄"));
        } else if (look_ == VisualizerLook::Lines) {
            mvprintw(y, x, "%s", "─");
        } else {
            mvaddch(y, x, '*');
        }
        attroff(COLOR_PAIR(color_pair) | A_BOLD);
    }
}

void VisualizerRenderer::render_mirrored(
    int start_y, int start_x, int height, int width,
    AudioAnalyzer& analyzer, double time_pos, bool is_playing
) {
    static const char* kUtf8Blocks[] = {
        " ", " ", "▂", "▃", "▄", "▅", "▆", "▇", "█"
    };

    int half_w = width / 2;
    size_t num_bars = half_w / 2;
    if (num_bars < 4) num_bars = 4;

    SpectrumData data = analyzer.get_spectrum(time_pos, num_bars, is_playing);

    // Left half (mirrored) and Right half
    int center_x = start_x + half_w;

    for (size_t i = 0; i < num_bars; ++i) {
        int right_x = center_x + static_cast<int>(i) * 2;
        int left_x  = center_x - 1 - static_cast<int>(i) * 2;

        float val = (i < data.bars.size()) ? data.bars[i] : 0.0f;
        float peak = (i < data.peaks.size()) ? data.peaks[i] : 0.0f;

        int total_eighths = static_cast<int>(val * height * 8.0f);
        int full_cells = total_eighths / 8;
        int rem_eighths = total_eighths % 8;
        int peak_row = start_y + height - 1 - static_cast<int>(peak * (height - 1));

        for (int row = 0; row < height; ++row) {
            int y = start_y + height - 1 - row;
            double height_ratio = static_cast<double>(row) / height;
            int color_pair = get_color_for_height(height_ratio);

            attron(COLOR_PAIR(color_pair) | A_BOLD);

            const char* block_char = " ";
            if (row < full_cells) {
                block_char = "█";
            } else if (row == full_cells && rem_eighths > 0) {
                block_char = kUtf8Blocks[rem_eighths];
            }

            if (right_x + 1 < start_x + width) {
                if (row >= full_cells && y == peak_row && is_playing && peak > 0.05f) {
                    mvprintw(y, right_x, "▔▔");
                } else {
                    mvprintw(y, right_x, "%s%s", block_char, block_char);
                }
            }

            if (left_x >= start_x) {
                if (row >= full_cells && y == peak_row && is_playing && peak > 0.05f) {
                    mvprintw(y, left_x, "▔▔");
                } else {
                    mvprintw(y, left_x, "%s%s", block_char, block_char);
                }
            }

            attroff(COLOR_PAIR(color_pair) | A_BOLD);
        }
    }
}

} // namespace ytmp
