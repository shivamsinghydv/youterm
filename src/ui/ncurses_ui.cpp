#include "ytmp/ui/ncurses_ui.hpp"
#include "ytmp/common/string_utils.hpp"
#include "ytmp/common/logger.hpp"
#include <ncurses.h>
#include <clocale>
#include <csignal>
#include <algorithm>
#include <random>
#include <chrono>
#include <thread>

namespace ytmp {

enum ColorPairs {
    PAIR_DEFAULT = 1,
    PAIR_HEADER,
    PAIR_STATUS,
    PAIR_SELECTED,
    PAIR_PLAYING,
    PAIR_DOWNLOADING,
    PAIR_ERROR,
    PAIR_WARN,
    PAIR_ACCENT,
    PAIR_PROGRESS_BAR
};

NCursesUI::NCursesUI(
    Config config,
    std::shared_ptr<CacheManager> cache_mgr,
    std::shared_ptr<PlaylistFetcher> fetcher,
    std::shared_ptr<Downloader> downloader,
    std::shared_ptr<MpvController> mpv
) : config_(std::move(config)),
    cache_mgr_(std::move(cache_mgr)),
    fetcher_(std::move(fetcher)),
    downloader_(std::move(downloader)),
    mpv_(std::move(mpv)),
    analyzer_(config_.visualizer_fifo) {

    // Configure visualizer defaults
    if (config_.visualizer_type == "wave" || config_.visualizer_type == "waveform") {
        visualizer_renderer_.set_type(VisualizerType::Waveform);
    } else if (config_.visualizer_type == "mirrored") {
        visualizer_renderer_.set_type(VisualizerType::MirroredSpectrum);
    } else if (config_.visualizer_type == "columns") {
        visualizer_renderer_.set_type(VisualizerType::Columns);
    } else {
        visualizer_renderer_.set_type(VisualizerType::Spectrum);
    }

    if (config_.visualizer_look == "lines") {
        visualizer_renderer_.set_look(VisualizerLook::Lines);
    } else if (config_.visualizer_look == "ascii") {
        visualizer_renderer_.set_look(VisualizerLook::Ascii);
    } else {
        visualizer_renderer_.set_look(VisualizerLook::Blocks);
    }

    // Setup initial playlists from config
    for (const auto& pc : config_.playlists) {
        Playlist pl;
        pl.name = pc.name;
        pl.url = pc.url;

        // Instant startup: load cached data if present on disk
        if (fetcher_->load_cached_playlist(pl.url, pl)) {
            Logger::instance().info("Loaded " + std::to_string(pl.tracks.size()) + " tracks from cache for: " + pl.name);
        }
        playlists_.push_back(std::move(pl));
    }

    // Set callback for mpv track end
    mpv_->set_on_track_end([this](const std::string& reason) {
        if (reason == "eof" || reason == "error") {
            next_track();
        }
    });
}

NCursesUI::~NCursesUI() {
    stop();
}

void NCursesUI::init_curses() {
    std::setlocale(LC_ALL, "");
    initscr();
    cbreak();
    noecho();
    keypad(stdscr, TRUE);
    curs_set(0);
    nodelay(stdscr, FALSE);
    timeout(50); // 50ms non-blocking refresh rate

    setup_colors();
    getmaxyx(stdscr, term_height_, term_width_);
}

void NCursesUI::cleanup_curses() {
    endwin();
}

void NCursesUI::setup_colors() {
    if (has_colors()) {
        start_color();
        use_default_colors();

        init_pair(PAIR_DEFAULT, -1, -1);
        init_pair(PAIR_HEADER, COLOR_BLACK, COLOR_CYAN);
        init_pair(PAIR_STATUS, COLOR_WHITE, COLOR_BLUE);
        init_pair(PAIR_SELECTED, COLOR_BLACK, COLOR_WHITE);
        init_pair(PAIR_PLAYING, COLOR_GREEN, -1);
        init_pair(PAIR_DOWNLOADING, COLOR_YELLOW, -1);
        init_pair(PAIR_ERROR, COLOR_RED, -1);
        init_pair(PAIR_WARN, COLOR_MAGENTA, -1);
        init_pair(PAIR_ACCENT, COLOR_CYAN, -1);
        init_pair(PAIR_PROGRESS_BAR, COLOR_CYAN, COLOR_BLACK);

        // Visualizer frequency spectrum colors
        init_pair(10, COLOR_CYAN, -1);
        init_pair(11, COLOR_GREEN, -1);
        init_pair(12, COLOR_YELLOW, -1);
        init_pair(13, COLOR_RED, -1);
        init_pair(14, COLOR_WHITE, -1); // Peak indicators
    }
}

void NCursesUI::handle_resize() {
    endwin();
    refresh();
    clear();
    getmaxyx(stdscr, term_height_, term_width_);
}

void NCursesUI::set_notification(const std::string& msg) {
    status_notification_ = msg;
    status_notification_time_ = std::chrono::steady_clock::now();
}

void NCursesUI::run() {
    init_curses();
    running_ = true;

    // Run preflight check and log results
    auto preflight = ConfigManager::run_preflight(config_);
    if (!preflight.ok) {
        for (const auto& err : preflight.errors) {
            Logger::instance().error(err);
        }
        set_notification("Preflight errors detected! Press 'L' to view.");
    }
    for (const auto& warn : preflight.warnings) {
        Logger::instance().warn(warn);
    }

    // Trigger background refresh of playlists
    for (auto& pl : playlists_) {
        fetcher_->fetch_async(pl.name, pl.url, [this](bool success, const std::string&, const std::string& url, const std::vector<Track>& tracks, const std::string&) {
            if (success) {
                std::lock_guard<std::mutex> lock(data_mutex_);
                for (auto& p : playlists_) {
                    if (p.url == url) {
                        p.tracks = tracks;
                        p.last_fetched = std::chrono::system_clock::now();
                        break;
                    }
                }
            }
        });
    }

    while (running_) {
        handle_input();
        render();
        spinner_frame_ = (spinner_frame_ + 1) % 4;
    }

    cleanup_curses();
}

void NCursesUI::stop() {
    running_ = false;
}

void NCursesUI::render() {
    erase();

    render_header();

    switch (current_view_) {
        case ViewMode::BrowsePlaylists:
            render_browse_view();
            break;
        case ViewMode::PlaylistTracks:
            render_tracks_view();
            break;
        case ViewMode::Queue:
            render_queue_view();
            break;
        case ViewMode::Help:
            render_help_view();
            break;
        case ViewMode::Visualizer:
            render_visualizer_view();
            break;
    }

    if (show_log_pane_) {
        render_log_pane();
    }

    if (is_search_active_) {
        render_search_prompt();
    }

    render_status_bar();

    refresh();
}

void NCursesUI::render_header() {
    attron(COLOR_PAIR(PAIR_HEADER) | A_BOLD);
    std::string title;
    switch (current_view_) {
        case ViewMode::BrowsePlaylists:
            title = " 1: Playlists Browse (Tab: switch pane) ";
            break;
        case ViewMode::PlaylistTracks:
            title = " 2: Playlist Tracks ";
            break;
        case ViewMode::Queue:
            title = " 3: Queue (" + std::to_string(queue_.size()) + " tracks) ";
            break;
        case ViewMode::Help:
            title = " 4: Search & Help ";
            break;
        case ViewMode::Visualizer:
            title = " 8: Visualizer | m: Mode  l: Look  v: Toggle ";
            break;
    }

    // Format top bar
    mvhline(0, 0, ' ', term_width_);
    mvprintw(0, 1, "%s", title.c_str());

    // Right-aligned status indicators
    const char spinner_chars[] = {'|', '/', '-', '\\'};
    std::string right_info;
    if (fetcher_->is_fetching()) {
        right_info += "[Refreshing PL ";
        right_info.push_back(spinner_chars[spinner_frame_]);
        right_info += "] ";
    }
    size_t active_dl = downloader_->active_downloads();
    if (active_dl > 0) {
        right_info += "[Downloading " + std::to_string(active_dl) + " ";
        right_info.push_back(spinner_chars[spinner_frame_]);
        right_info += "] ";
    }
    right_info += "ytmp v1.0 ";

    if (static_cast<int>(right_info.size()) < term_width_) {
        mvprintw(0, term_width_ - right_info.size() - 1, "%s", right_info.c_str());
    }

    attroff(COLOR_PAIR(PAIR_HEADER) | A_BOLD);
}

void NCursesUI::render_browse_view() {
    std::lock_guard<std::mutex> lock(data_mutex_);
    int start_y = 1;
    int end_y = show_log_pane_ ? (term_height_ / 2) : (term_height_ - 3);
    int view_h = end_y - start_y;
    if (view_h <= 0) return;

    int left_w = std::max(24, term_width_ / 3);
    int right_w = term_width_ - left_w - 1;

    // Draw vertical separator
    for (int y = start_y; y < end_y; ++y) {
        mvaddch(y, left_w, ACS_VLINE);
    }

    // 1. Left pane: Playlists
    bool left_active = (active_pane_ == ActivePane::PlaylistsList);
    if (left_active) {
        attron(COLOR_PAIR(PAIR_ACCENT) | A_BOLD);
        mvprintw(start_y, 1, "[ Playlists ]");
        attroff(COLOR_PAIR(PAIR_ACCENT) | A_BOLD);
    } else {
        mvprintw(start_y, 1, "  Playlists  ");
    }

    int list_y = start_y + 1;
    int list_h = view_h - 1;

    for (int i = 0; i < list_h && (i + playlist_scroll_) < static_cast<int>(playlists_.size()); ++i) {
        int idx = i + playlist_scroll_;
        const auto& pl = playlists_[idx];
        int y = list_y + i;

        bool is_selected = (left_active && idx == playlist_cursor_) || (!left_active && idx == static_cast<int>(current_playlist_idx_));
        if (is_selected) {
            attron(COLOR_PAIR(PAIR_SELECTED) | A_BOLD);
        }

        std::string name = pl.name;
        if (static_cast<int>(name.size()) > left_w - 4) {
            name = name.substr(0, left_w - 7) + "...";
        }
        mvprintw(y, 1, "%c %-*s", (idx == static_cast<int>(current_playlist_idx_) ? '>' : ' '), left_w - 4, name.c_str());

        if (is_selected) {
            attroff(COLOR_PAIR(PAIR_SELECTED) | A_BOLD);
        }
    }

    // 2. Right pane: Tracks of selected playlist
    if (current_playlist_idx_ < playlists_.size()) {
        const auto& cur_pl = playlists_[current_playlist_idx_];
        bool right_active = (active_pane_ == ActivePane::TracksList);

        if (right_active) {
            attron(COLOR_PAIR(PAIR_ACCENT) | A_BOLD);
            mvprintw(start_y, left_w + 2, "[ %s (%zu tracks) ]", cur_pl.name.c_str(), cur_pl.tracks.size());
            attroff(COLOR_PAIR(PAIR_ACCENT) | A_BOLD);
        } else {
            mvprintw(start_y, left_w + 2, "  %s (%zu tracks)  ", cur_pl.name.c_str(), cur_pl.tracks.size());
        }

        for (int i = 0; i < list_h && (i + track_scroll_) < static_cast<int>(cur_pl.tracks.size()); ++i) {
            int idx = i + track_scroll_;
            const auto& t = cur_pl.tracks[idx];
            int y = list_y + i;

            bool is_selected = right_active && (idx == track_cursor_);
            bool is_cached = cache_mgr_->get_cached_track_path(t.id).has_value();
            bool is_dl = downloader_->is_downloading(t.id);

            auto st = mpv_->get_status();
            bool is_playing = (st.current_track_id == t.id && st.state == PlaybackState::Playing);

            if (is_selected) {
                attron(COLOR_PAIR(PAIR_SELECTED) | A_BOLD);
            } else if (is_playing) {
                attron(COLOR_PAIR(PAIR_PLAYING) | A_BOLD);
            } else if (is_dl) {
                attron(COLOR_PAIR(PAIR_DOWNLOADING));
            }

            char status_mark = ' ';
            if (is_playing) status_mark = '>';
            else if (is_dl) status_mark = '~';
            else if (is_cached) status_mark = '*';

            std::string dur_str = str_util::format_time(t.duration);
            int title_max_w = right_w - static_cast<int>(dur_str.size()) - 10;
            if (title_max_w < 10) title_max_w = 10;

            std::string title = t.title;
            if (static_cast<int>(title.size()) > title_max_w) {
                title = title.substr(0, title_max_w - 3) + "...";
            }

            mvprintw(y, left_w + 2, "%c %3d. %-*s %s", status_mark, idx + 1, title_max_w, title.c_str(), dur_str.c_str());

            if (is_selected) {
                attroff(COLOR_PAIR(PAIR_SELECTED) | A_BOLD);
            } else if (is_playing) {
                attroff(COLOR_PAIR(PAIR_PLAYING) | A_BOLD);
            } else if (is_dl) {
                attroff(COLOR_PAIR(PAIR_DOWNLOADING));
            }
        }
    }
}

void NCursesUI::render_tracks_view() {
    std::lock_guard<std::mutex> lock(data_mutex_);
    int start_y = 1;
    int end_y = show_log_pane_ ? (term_height_ / 2) : (term_height_ - 3);
    int view_h = end_y - start_y;
    if (view_h <= 0) return;

    if (current_playlist_idx_ >= playlists_.size()) {
        mvprintw(start_y + 1, 2, "No playlist selected.");
        return;
    }

    const auto& cur_pl = playlists_[current_playlist_idx_];
    attron(COLOR_PAIR(PAIR_ACCENT) | A_BOLD);
    mvprintw(start_y, 2, "%s - %zu Tracks", cur_pl.name.c_str(), cur_pl.tracks.size());
    attroff(COLOR_PAIR(PAIR_ACCENT) | A_BOLD);

    int list_y = start_y + 2;
    int list_h = view_h - 2;

    for (int i = 0; i < list_h && (i + track_scroll_) < static_cast<int>(cur_pl.tracks.size()); ++i) {
        int idx = i + track_scroll_;
        const auto& t = cur_pl.tracks[idx];
        int y = list_y + i;

        bool is_selected = (idx == track_cursor_);
        bool is_cached = cache_mgr_->get_cached_track_path(t.id).has_value();
        bool is_dl = downloader_->is_downloading(t.id);
        auto st = mpv_->get_status();
        bool is_playing = (st.current_track_id == t.id && st.state == PlaybackState::Playing);

        if (is_selected) {
            attron(COLOR_PAIR(PAIR_SELECTED) | A_BOLD);
        } else if (is_playing) {
            attron(COLOR_PAIR(PAIR_PLAYING) | A_BOLD);
        } else if (is_dl) {
            attron(COLOR_PAIR(PAIR_DOWNLOADING));
        }

        std::string dur_str = str_util::format_time(t.duration);
        std::string uploader = t.uploader.empty() ? "" : (" (" + t.uploader + ")");
        std::string title_full = t.title + uploader;

        int title_w = term_width_ - static_cast<int>(dur_str.size()) - 16;
        if (title_w < 10) title_w = 10;
        if (static_cast<int>(title_full.size()) > title_w) {
            title_full = title_full.substr(0, title_w - 3) + "...";
        }

        char mark = ' ';
        if (is_playing) mark = '>';
        else if (is_dl) mark = '~';
        else if (is_cached) mark = '*';

        mvprintw(y, 2, "%c %4d. %-*s %8s", mark, idx + 1, title_w, title_full.c_str(), dur_str.c_str());

        if (is_selected) {
            attroff(COLOR_PAIR(PAIR_SELECTED) | A_BOLD);
        } else if (is_playing) {
            attroff(COLOR_PAIR(PAIR_PLAYING) | A_BOLD);
        } else if (is_dl) {
            attroff(COLOR_PAIR(PAIR_DOWNLOADING));
        }
    }
}

void NCursesUI::render_queue_view() {
    std::lock_guard<std::mutex> lock(data_mutex_);
    int start_y = 1;
    int end_y = show_log_pane_ ? (term_height_ / 2) : (term_height_ - 3);
    int view_h = end_y - start_y;
    if (view_h <= 0) return;

    attron(COLOR_PAIR(PAIR_ACCENT) | A_BOLD);
    mvprintw(start_y, 2, "Play Queue: %zu items", queue_.size());
    attroff(COLOR_PAIR(PAIR_ACCENT) | A_BOLD);

    int list_y = start_y + 2;
    int list_h = view_h - 2;

    if (queue_.empty()) {
        mvprintw(list_y + 2, 4, "Queue is empty. Press 'a' on any track to add, or 'A' to add full playlist.");
        return;
    }

    for (int i = 0; i < list_h && (i + queue_scroll_) < static_cast<int>(queue_.size()); ++i) {
        int idx = i + queue_scroll_;
        const auto& t = queue_[idx];
        int y = list_y + i;

        bool is_selected = (idx == queue_cursor_);
        bool is_current = (idx == current_playing_queue_idx_);
        bool is_cached = cache_mgr_->get_cached_track_path(t.id).has_value();
        bool is_dl = downloader_->is_downloading(t.id);

        if (is_selected) {
            attron(COLOR_PAIR(PAIR_SELECTED) | A_BOLD);
        } else if (is_current) {
            attron(COLOR_PAIR(PAIR_PLAYING) | A_BOLD);
        } else if (is_dl) {
            attron(COLOR_PAIR(PAIR_DOWNLOADING));
        }

        std::string dur_str = str_util::format_time(t.duration);
        int title_w = term_width_ - static_cast<int>(dur_str.size()) - 16;
        if (title_w < 10) title_w = 10;

        std::string title = t.title;
        if (static_cast<int>(title.size()) > title_w) {
            title = title.substr(0, title_w - 3) + "...";
        }

        char mark = ' ';
        if (is_current) mark = '>';
        else if (is_dl) mark = '~';
        else if (is_cached) mark = '*';

        mvprintw(y, 2, "%c %4d. %-*s %8s", mark, idx + 1, title_w, title.c_str(), dur_str.c_str());

        if (is_selected) {
            attroff(COLOR_PAIR(PAIR_SELECTED) | A_BOLD);
        } else if (is_current) {
            attroff(COLOR_PAIR(PAIR_PLAYING) | A_BOLD);
        } else if (is_dl) {
            attroff(COLOR_PAIR(PAIR_DOWNLOADING));
        }
    }
}

void NCursesUI::render_help_view() {
    int start_y = 1;
    int end_y = show_log_pane_ ? (term_height_ / 2) : (term_height_ - 3);
    int y = start_y + 1;

    attron(COLOR_PAIR(PAIR_ACCENT) | A_BOLD);
    mvprintw(y++, 2, "ytmp Keybindings & Reference (ncmpcpp-style):");
    attroff(COLOR_PAIR(PAIR_ACCENT) | A_BOLD);
    y++;

    struct KeyHelp { const char* key; const char* desc; };
    const KeyHelp helps[] = {
        {"1, 2, 3, 4", "Switch view: 1=Playlists, 2=Tracks, 3=Queue, 4=Help"},
        {"8  or  v",   "Toggle Visualizer (spectrum / waveform / mirrored)"},
        {"m",          "Cycle visualizer mode (while in Visualizer view)"},
        {"l",          "Cycle visualizer look: Unicode Blocks / Lines / ASCII"},
        {"Tab",        "Switch active pane in two-column view"},
        {"j/k, Up/Dn", "Move cursor up / down (vim movement)"},
        {"g / G",      "Jump to top / bottom of list"},
        {"Enter",      "Play highlighted track"},
        {"a / A",      "Add track / Add entire playlist to queue"},
        {"d / c",      "Delete track from queue / Clear queue"},
        {"p / s",      "Toggle pause / Stop playback"},
        {"> / <",      "Next track / Previous track"},
        {"f / b",      "Seek +5s / -5s (disabled in fallback streaming)"},
        {"+ / -",      "Volume up / down 5%"},
        {"r",          "Toggle repeat mode (Off -> Playlist -> Track)"},
        {"z",          "Toggle shuffle mode"},
        {"/ ",         "Search / filter prompt (n/N: next/prev match)"},
        {"u",          "Refresh current playlist in background"},
        {"L",          "Toggle yt-dlp diagnostic log pane"},
        {"q",          "Quit ytmp"}
    };

    for (const auto& item : helps) {
        if (y >= end_y - 1) break;
        attron(A_BOLD);
        mvprintw(y, 4, "%-14s", item.key);
        attroff(A_BOLD);
        mvprintw(y, 20, ": %s", item.desc);
        y++;
    }

    y++;
    if (y < end_y) {
        attron(COLOR_PAIR(PAIR_WARN));
        mvprintw(y++, 2, "Note on Stream Fetching & Auth:");
        attroff(COLOR_PAIR(PAIR_WARN));
        mvprintw(y++, 4, "- Streams are fetched via Deno JS runtime to ~/.cache/ytmp/audio.");
        mvprintw(y++, 4, "- Direct HTTP 403 streams are avoided by caching local audio first.");
        mvprintw(y++, 4, "- If cookies are configured in ~/.config/ytmp/config.toml, auth retries automatically.");
    }
}

void NCursesUI::render_status_bar() {
    int y = term_height_ - 2;
    int prog_y = term_height_ - 1;

    PlayerStatus st = mpv_->get_status();

    // Line 1: Now playing info & volume & flags
    attron(COLOR_PAIR(PAIR_STATUS) | A_BOLD);
    mvhline(y, 0, ' ', term_width_);

    std::string play_state = "[Stopped]";
    if (st.state == PlaybackState::Playing) play_state = "[Playing]";
    else if (st.state == PlaybackState::Paused) play_state = "[Paused]";

    std::string track_info;
    if (!st.current_title.empty()) {
        track_info = st.current_title;
        if (!st.current_uploader.empty()) {
            track_info += " - " + st.current_uploader;
        }
    } else {
        track_info = "Ready";
    }

    // Flags
    std::string repeat_str = (repeat_mode_ == RepeatMode::Track) ? "[r-1]" :
                             (repeat_mode_ == RepeatMode::Playlist) ? "[r-all]" : "[ ]";
    std::string shuffle_str = shuffle_enabled_ ? "[z]" : "[ ]";
    std::string vol_str = "Vol: " + std::to_string(static_cast<int>(st.volume)) + "%";

    std::string mode_flag;
    if (st.is_seeking_disabled) {
        mode_flag = " [FALLBACK STREAM: NO SEEK]";
    }

    mvprintw(y, 1, "%s %s%s", play_state.c_str(), track_info.c_str(), mode_flag.c_str());

    // Print right side flags
    std::string right_status = repeat_str + " " + shuffle_str + " " + vol_str;
    if (term_width_ > static_cast<int>(right_status.size()) + 2) {
        mvprintw(y, term_width_ - right_status.size() - 2, "%s", right_status.c_str());
    }
    attroff(COLOR_PAIR(PAIR_STATUS) | A_BOLD);

    // Line 2: Progress bar & Time
    mvhline(prog_y, 0, ' ', term_width_);

    std::string time_str = str_util::format_time(static_cast<int64_t>(st.time_pos)) + " / " +
                           str_util::format_time(static_cast<int64_t>(st.duration));

    // Progress bar
    int bar_width = term_width_ - static_cast<int>(time_str.size()) - 6;
    if (bar_width > 5) {
        double ratio = (st.duration > 0.0) ? (st.time_pos / st.duration) : 0.0;
        ratio = std::clamp(ratio, 0.0, 1.0);
        int filled = static_cast<int>(ratio * bar_width);

        mvaddch(prog_y, 1, '[');
        attron(COLOR_PAIR(PAIR_PROGRESS_BAR) | A_BOLD);
        for (int b = 0; b < bar_width; ++b) {
            if (b < filled - 1) addch('=');
            else if (b == filled - 1) addch('>');
            else addch('-');
        }
        attroff(COLOR_PAIR(PAIR_PROGRESS_BAR) | A_BOLD);
        addch(']');
    }

    mvprintw(prog_y, term_width_ - time_str.size() - 2, "%s", time_str.c_str());

    // Check notification
    if (!status_notification_.empty()) {
        auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::seconds>(now - status_notification_time_).count() < 4) {
            attron(COLOR_PAIR(PAIR_WARN) | A_BOLD);
            mvprintw(prog_y, 2, " %s ", status_notification_.c_str());
            attroff(COLOR_PAIR(PAIR_WARN) | A_BOLD);
        } else {
            status_notification_.clear();
        }
    }
}

void NCursesUI::render_log_pane() {
    int log_h = term_height_ / 2;
    int start_y = term_height_ - 2 - log_h;

    // Draw log pane border & title
    attron(COLOR_PAIR(PAIR_HEADER));
    mvhline(start_y, 0, '-', term_width_);
    mvprintw(start_y, 2, "[ Diagnostics & yt-dlp Log (Toggle 'L') ]");
    attroff(COLOR_PAIR(PAIR_HEADER));

    auto msgs = Logger::instance().get_messages(log_h - 1);
    int y = start_y + 1;

    for (const auto& m : msgs) {
        if (y >= term_height_ - 2) break;

        if (m.level == "ERROR") {
            attron(COLOR_PAIR(PAIR_ERROR) | A_BOLD);
        } else if (m.level == "WARN") {
            attron(COLOR_PAIR(PAIR_WARN));
        }

        std::string line = "[" + m.level + "] " + m.message;
        if (!m.suggestion.empty()) {
            line += " -> SUGGESTION: " + m.suggestion;
        }

        if (static_cast<int>(line.size()) > term_width_ - 2) {
            line = line.substr(0, term_width_ - 5) + "...";
        }
        mvprintw(y++, 1, "%s", line.c_str());

        if (m.level == "ERROR") {
            attroff(COLOR_PAIR(PAIR_ERROR) | A_BOLD);
        } else if (m.level == "WARN") {
            attroff(COLOR_PAIR(PAIR_WARN));
        }
    }
}

void NCursesUI::render_search_prompt() {
    int y = term_height_ - 3;
    mvhline(y, 0, ' ', term_width_);
    attron(COLOR_PAIR(PAIR_SELECTED) | A_BOLD);
    mvprintw(y, 1, " Search: %s_ ", search_query_.c_str());
    attroff(COLOR_PAIR(PAIR_SELECTED) | A_BOLD);
}

void NCursesUI::handle_input() {
    int ch = getch();
    if (ch == ERR) return;

    if (ch == KEY_RESIZE) {
        handle_resize();
        return;
    }

    if (is_search_active_) {
        if (ch == 27) { // ESC
            is_search_active_ = false;
            search_query_.clear();
        } else if (ch == '\n' || ch == KEY_ENTER) {
            is_search_active_ = false;
            perform_search(search_query_);
        } else if (ch == KEY_BACKSPACE || ch == 127 || ch == '\b') {
            if (!search_query_.empty()) search_query_.pop_back();
        } else if (ch >= 32 && ch <= 126) {
            search_query_.push_back(static_cast<char>(ch));
        }
        return;
    }

    switch (ch) {
        case 'q':
        case 'Q':
            stop();
            break;

        case '1':
            current_view_ = ViewMode::BrowsePlaylists;
            break;
        case '2':
            current_view_ = ViewMode::PlaylistTracks;
            break;
        case '3':
            current_view_ = ViewMode::Queue;
            break;
        case '4':
            current_view_ = ViewMode::Help;
            break;
        case '8':
        case 'v':
            if (current_view_ == ViewMode::Visualizer) {
                current_view_ = prev_view_;
            } else {
                prev_view_ = current_view_;
                current_view_ = ViewMode::Visualizer;
            }
            break;

        case '\t': // Tab
            switch_pane();
            break;

        // Navigation
        case 'j':
        case KEY_DOWN: {
            if (current_view_ == ViewMode::BrowsePlaylists) {
                if (active_pane_ == ActivePane::PlaylistsList) {
                    if (!playlists_.empty() && playlist_cursor_ < static_cast<int>(playlists_.size()) - 1) {
                        playlist_cursor_++;
                        current_playlist_idx_ = playlist_cursor_;
                        track_cursor_ = 0;
                        track_scroll_ = 0;
                    }
                } else {
                    if (current_playlist_idx_ < playlists_.size()) {
                        const auto& tr = playlists_[current_playlist_idx_].tracks;
                        if (!tr.empty() && track_cursor_ < static_cast<int>(tr.size()) - 1) {
                            track_cursor_++;
                        }
                    }
                }
            } else if (current_view_ == ViewMode::PlaylistTracks) {
                if (current_playlist_idx_ < playlists_.size()) {
                    const auto& tr = playlists_[current_playlist_idx_].tracks;
                    if (!tr.empty() && track_cursor_ < static_cast<int>(tr.size()) - 1) {
                        track_cursor_++;
                    }
                }
            } else if (current_view_ == ViewMode::Queue) {
                if (!queue_.empty() && queue_cursor_ < static_cast<int>(queue_.size()) - 1) {
                    queue_cursor_++;
                }
            }
            break;
        }

        case 'k':
        case KEY_UP: {
            if (current_view_ == ViewMode::BrowsePlaylists) {
                if (active_pane_ == ActivePane::PlaylistsList) {
                    if (playlist_cursor_ > 0) {
                        playlist_cursor_--;
                        current_playlist_idx_ = playlist_cursor_;
                        track_cursor_ = 0;
                        track_scroll_ = 0;
                    }
                } else {
                    if (track_cursor_ > 0) {
                        track_cursor_--;
                    }
                }
            } else if (current_view_ == ViewMode::PlaylistTracks) {
                if (track_cursor_ > 0) track_cursor_--;
            } else if (current_view_ == ViewMode::Queue) {
                if (queue_cursor_ > 0) queue_cursor_--;
            }
            break;
        }

        case 'g': {
            if (active_pane_ == ActivePane::PlaylistsList && current_view_ == ViewMode::BrowsePlaylists) {
                playlist_cursor_ = 0;
                current_playlist_idx_ = 0;
            } else if (current_view_ == ViewMode::Queue) {
                queue_cursor_ = 0;
            } else {
                track_cursor_ = 0;
            }
            break;
        }

        case 'G': {
            if (active_pane_ == ActivePane::PlaylistsList && current_view_ == ViewMode::BrowsePlaylists) {
                playlist_cursor_ = std::max(0, static_cast<int>(playlists_.size()) - 1);
                current_playlist_idx_ = playlist_cursor_;
            } else if (current_view_ == ViewMode::Queue) {
                queue_cursor_ = std::max(0, static_cast<int>(queue_.size()) - 1);
            } else if (current_playlist_idx_ < playlists_.size()) {
                track_cursor_ = std::max(0, static_cast<int>(playlists_[current_playlist_idx_].tracks.size()) - 1);
            }
            break;
        }

        // Playback Actions
        case '\n':
        case KEY_ENTER:
            play_current_selection();
            break;

        case 'a':
            add_selected_to_queue();
            break;

        case 'A':
            add_playlist_to_queue();
            break;

        case 'd':
            if (current_view_ == ViewMode::Queue) {
                remove_selected_from_queue();
            }
            break;

        case 'c':
            clear_queue();
            break;

        case 'p':
        case ' ':
            toggle_pause();
            break;

        case 's':
            stop_playback();
            break;

        case '>':
            next_track();
            break;

        case '<':
            prev_track();
            break;

        case 'f':
            seek_relative(5.0);
            break;

        case 'b':
            seek_relative(-5.0);
            break;

        case '+':
        case '=':
            adjust_volume(5.0);
            break;

        case '-':
        case '_':
            adjust_volume(-5.0);
            break;

        case 'r':
            toggle_repeat();
            break;

        case 'z':
            toggle_shuffle();
            break;

        case '/':
            is_search_active_ = true;
            search_query_.clear();
            break;

        case 'n':
            next_search_match();
            break;

        case 'N':
            prev_search_match();
            break;

        case 'u':
            refresh_current_playlist();
            break;

        case 'L':
            show_log_pane_ = !show_log_pane_;
            break;

        case 'm':
            if (current_view_ == ViewMode::Visualizer) {
                visualizer_renderer_.cycle_type();
                set_notification("Visualizer: " + visualizer_renderer_.get_type_name());
            }
            break;

        case 'l':
            if (current_view_ == ViewMode::Visualizer) {
                visualizer_renderer_.cycle_look();
                set_notification("Look: " + visualizer_renderer_.get_look_name());
            }
            break;

        default:
            break;
    }
}

void NCursesUI::switch_pane() {
    if (current_view_ == ViewMode::BrowsePlaylists) {
        if (active_pane_ == ActivePane::PlaylistsList) {
            active_pane_ = ActivePane::TracksList;
        } else {
            active_pane_ = ActivePane::PlaylistsList;
        }
    }
}

void NCursesUI::play_current_selection() {
    if (current_view_ == ViewMode::Queue) {
        play_queue_index(queue_cursor_);
    } else {
        if (current_playlist_idx_ < playlists_.size()) {
            const auto& tracks = playlists_[current_playlist_idx_].tracks;
            if (track_cursor_ >= 0 && track_cursor_ < static_cast<int>(tracks.size())) {
                const auto& track = tracks[track_cursor_];
                // Add to queue if not present or play directly
                queue_.push_back(track);
                play_queue_index(static_cast<int>(queue_.size()) - 1);
            }
        }
    }
}

void NCursesUI::play_queue_index(int idx) {
    if (idx < 0 || idx >= static_cast<int>(queue_.size())) return;

    current_playing_queue_idx_ = idx;
    queue_cursor_ = idx;
    const Track& track = queue_[idx];
    play_track_now(track);
    prefetch_next();
}

void NCursesUI::play_track_now(const Track& track) {
    set_notification("Loading: " + track.title);

    // Check cache
    auto cached = cache_mgr_->get_cached_track_path(track.id);
    if (cached.has_value()) {
        mpv_->play_file(cached.value(), track, false);
        // Load audio into analyzer for visualizer (non-blocking, async decode)
        analyzer_.load_track(cached.value());
        set_notification("Playing: " + track.title);
        prefetch_next();
        return;
    }

    // Async download and play
    downloader_->download_async(track, [this, track](const Downloader::DownloadResult& res) {
        if (res.success) {
            mpv_->play_file(res.filepath, track, false);
            // Load audio into analyzer for visualizer (non-blocking, async decode)
            analyzer_.load_track(res.filepath);
            set_notification("Playing: " + track.title);
            prefetch_next();
        } else {
            // Check fallback mode
            if (config_.fallback_mode) {
                Logger::instance().info("Direct cache download failed, attempting fallback streaming mode for: " + track.title);
                pid_t stream_pid = -1;
                std::string pipe_path = downloader_->start_fallback_stream(track, stream_pid);
                if (!pipe_path.empty()) {
                    mpv_->play_file(pipe_path, track, true /* seeking disabled */);
                    // In fallback mode, analyzer reads from the FIFO
                    analyzer_.load_track(""); // will use procedural fallback
                    set_notification("Playing via fallback stream (seeking disabled)");
                    return;
                }
            }
            set_notification("Failed to play: " + track.title + " (Check log with 'L')");
        }
    });
}

void NCursesUI::prefetch_next() {
    if (current_playing_queue_idx_ < 0 || current_playing_queue_idx_ + 1 >= static_cast<int>(queue_.size())) {
        return;
    }
    int next_idx = current_playing_queue_idx_ + 1;
    const Track& next_t = queue_[next_idx];
    downloader_->prefetch_async(next_t);
}

void NCursesUI::next_track() {
    if (queue_.empty()) return;

    if (repeat_mode_ == RepeatMode::Track && current_playing_queue_idx_ >= 0) {
        play_queue_index(current_playing_queue_idx_);
        return;
    }

    int next_idx = -1;
    if (shuffle_enabled_ && queue_.size() > 1) {
        static std::mt19937 rng(std::random_device{}());
        std::uniform_int_distribution<int> dist(0, static_cast<int>(queue_.size()) - 1);
        next_idx = dist(rng);
        if (next_idx == current_playing_queue_idx_) {
            next_idx = (next_idx + 1) % queue_.size();
        }
    } else {
        next_idx = current_playing_queue_idx_ + 1;
        if (next_idx >= static_cast<int>(queue_.size())) {
            if (repeat_mode_ == RepeatMode::Playlist) {
                next_idx = 0;
            } else {
                stop_playback();
                return;
            }
        }
    }

    play_queue_index(next_idx);
}

void NCursesUI::prev_track() {
    if (queue_.empty()) return;

    // If more than 3 seconds in, restart track
    auto st = mpv_->get_status();
    if (st.time_pos > 3.0) {
        seek_relative(-st.time_pos);
        return;
    }

    int prev_idx = current_playing_queue_idx_ - 1;
    if (prev_idx < 0) {
        prev_idx = static_cast<int>(queue_.size()) - 1;
    }
    play_queue_index(prev_idx);
}

void NCursesUI::add_selected_to_queue() {
    if (current_playlist_idx_ < playlists_.size()) {
        const auto& tracks = playlists_[current_playlist_idx_].tracks;
        if (track_cursor_ >= 0 && track_cursor_ < static_cast<int>(tracks.size())) {
            queue_.push_back(tracks[track_cursor_]);
            set_notification("Added to queue: " + tracks[track_cursor_].title);
        }
    }
}

void NCursesUI::add_playlist_to_queue() {
    if (current_playlist_idx_ < playlists_.size()) {
        const auto& tracks = playlists_[current_playlist_idx_].tracks;
        for (const auto& t : tracks) {
            queue_.push_back(t);
        }
        set_notification("Added " + std::to_string(tracks.size()) + " tracks to queue.");
    }
}

void NCursesUI::remove_selected_from_queue() {
    if (queue_cursor_ >= 0 && queue_cursor_ < static_cast<int>(queue_.size())) {
        queue_.erase(queue_.begin() + queue_cursor_);
        if (current_playing_queue_idx_ == queue_cursor_) {
            next_track();
        } else if (current_playing_queue_idx_ > queue_cursor_) {
            current_playing_queue_idx_--;
        }
        if (queue_cursor_ >= static_cast<int>(queue_.size())) {
            queue_cursor_ = std::max(0, static_cast<int>(queue_.size()) - 1);
        }
    }
}

void NCursesUI::clear_queue() {
    queue_.clear();
    current_playing_queue_idx_ = -1;
    queue_cursor_ = 0;
    stop_playback();
    set_notification("Queue cleared");
}

void NCursesUI::toggle_pause() {
    mpv_->toggle_pause();
}

void NCursesUI::stop_playback() {
    mpv_->stop_playback();
}

void NCursesUI::seek_relative(double seconds) {
    mpv_->seek(seconds);
}

void NCursesUI::adjust_volume(double delta) {
    mpv_->adjust_volume(delta);
}

void NCursesUI::toggle_repeat() {
    if (repeat_mode_ == RepeatMode::Off) {
        repeat_mode_ = RepeatMode::Playlist;
        set_notification("Repeat: Playlist");
    } else if (repeat_mode_ == RepeatMode::Playlist) {
        repeat_mode_ = RepeatMode::Track;
        set_notification("Repeat: Track");
    } else {
        repeat_mode_ = RepeatMode::Off;
        set_notification("Repeat: Off");
    }
}

void NCursesUI::toggle_shuffle() {
    shuffle_enabled_ = !shuffle_enabled_;
    set_notification(shuffle_enabled_ ? "Shuffle: Enabled" : "Shuffle: Disabled");
}

void NCursesUI::refresh_current_playlist() {
    if (current_playlist_idx_ < playlists_.size()) {
        auto& pl = playlists_[current_playlist_idx_];
        set_notification("Refreshing " + pl.name + "...");
        fetcher_->fetch_async(pl.name, pl.url, [this, url = pl.url](bool success, const std::string& name, const std::string&, const std::vector<Track>& tracks, const std::string&) {
            if (success) {
                std::lock_guard<std::mutex> lock(data_mutex_);
                for (auto& p : playlists_) {
                    if (p.url == url) {
                        p.tracks = tracks;
                        p.last_fetched = std::chrono::system_clock::now();
                        break;
                    }
                }
                set_notification("Refreshed " + name + " (" + std::to_string(tracks.size()) + " tracks)");
            }
        });
    }
}

void NCursesUI::perform_search(const std::string& query) {
    search_matches_.clear();
    search_match_idx_ = -1;
    if (query.empty()) return;

    std::string lower_q = str_util::to_lower(query);

    if (current_view_ == ViewMode::Queue) {
        for (size_t i = 0; i < queue_.size(); ++i) {
            std::string t = str_util::to_lower(queue_[i].title);
            std::string u = str_util::to_lower(queue_[i].uploader);
            if (t.find(lower_q) != std::string::npos || u.find(lower_q) != std::string::npos) {
                search_matches_.push_back(i);
            }
        }
    } else if (current_playlist_idx_ < playlists_.size()) {
        const auto& tracks = playlists_[current_playlist_idx_].tracks;
        for (size_t i = 0; i < tracks.size(); ++i) {
            std::string t = str_util::to_lower(tracks[i].title);
            std::string u = str_util::to_lower(tracks[i].uploader);
            if (t.find(lower_q) != std::string::npos || u.find(lower_q) != std::string::npos) {
                search_matches_.push_back(i);
            }
        }
    }

    if (!search_matches_.empty()) {
        search_match_idx_ = 0;
        size_t target = search_matches_[0];
        if (current_view_ == ViewMode::Queue) {
            queue_cursor_ = static_cast<int>(target);
        } else {
            track_cursor_ = static_cast<int>(target);
        }
        set_notification("Match 1 of " + std::to_string(search_matches_.size()));
    } else {
        set_notification("Pattern not found: " + query);
    }
}

void NCursesUI::next_search_match() {
    if (search_matches_.empty()) return;
    search_match_idx_ = (search_match_idx_ + 1) % search_matches_.size();
    size_t target = search_matches_[search_match_idx_];
    if (current_view_ == ViewMode::Queue) {
        queue_cursor_ = static_cast<int>(target);
    } else {
        track_cursor_ = static_cast<int>(target);
    }
    set_notification("Match " + std::to_string(search_match_idx_ + 1) + " of " + std::to_string(search_matches_.size()));
}

void NCursesUI::prev_search_match() {
    if (search_matches_.empty()) return;
    search_match_idx_ = (search_match_idx_ - 1 + search_matches_.size()) % search_matches_.size();
    size_t target = search_matches_[search_match_idx_];
    if (current_view_ == ViewMode::Queue) {
        queue_cursor_ = static_cast<int>(target);
    } else {
        track_cursor_ = static_cast<int>(target);
    }
    set_notification("Match " + std::to_string(search_match_idx_ + 1) + " of " + std::to_string(search_matches_.size()));
}

void NCursesUI::render_visualizer_view() {
    PlayerStatus st = mpv_->get_status();

    // The visualizer region: between header (row 1) and status bar (last 2 rows)
    int start_y = 1;
    int height = term_height_ - 3 - start_y;  // reserve bottom 2 for status bar
    int width  = term_width_;

    visualizer_renderer_.render(
        start_y, 0,
        height, width,
        analyzer_,
        st.time_pos,
        (st.state == PlaybackState::Playing),
        st.current_title,
        st.current_uploader
    );
}

} // namespace ytmp
