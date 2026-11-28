#pragma once

#include "ytmp/ui/ui.hpp"
#include "ytmp/config/config.hpp"
#include "ytmp/cache/cache_manager.hpp"
#include "ytmp/playlist/playlist_fetcher.hpp"
#include "ytmp/downloader/downloader.hpp"
#include "ytmp/player/mpv_controller.hpp"
#include "ytmp/visualizer/audio_analyzer.hpp"
#include "ytmp/visualizer/visualizer_renderer.hpp"
#include <vector>
#include <string>
#include <memory>
#include <atomic>
#include <mutex>

namespace ytmp {

enum class ViewMode {
    BrowsePlaylists = 1,
    PlaylistTracks = 2,
    Queue = 3,
    Help = 4,
    Visualizer = 8
};

enum class ActivePane {
    PlaylistsList,
    TracksList
};

class NCursesUI : public UI {
public:
    NCursesUI(
        Config config,
        std::shared_ptr<CacheManager> cache_mgr,
        std::shared_ptr<PlaylistFetcher> fetcher,
        std::shared_ptr<Downloader> downloader,
        std::shared_ptr<MpvController> mpv
    );
    ~NCursesUI() override;

    void run() override;
    void stop() override;

private:
    Config config_;
    std::shared_ptr<CacheManager> cache_mgr_;
    std::shared_ptr<PlaylistFetcher> fetcher_;
    std::shared_ptr<Downloader> downloader_;
    std::shared_ptr<MpvController> mpv_;

    std::atomic<bool> running_{false};
    ViewMode current_view_ = ViewMode::BrowsePlaylists;
    ViewMode prev_view_ = ViewMode::BrowsePlaylists;
    ActivePane active_pane_ = ActivePane::TracksList;

    // Visualizer
    AudioAnalyzer analyzer_;
    VisualizerRenderer visualizer_renderer_;

    // Playlists & Tracks
    std::vector<Playlist> playlists_;
    size_t current_playlist_idx_ = 0;
    int playlist_cursor_ = 0;
    int playlist_scroll_ = 0;

    int track_cursor_ = 0;
    int track_scroll_ = 0;

    // Queue
    std::vector<Track> queue_;
    int queue_cursor_ = 0;
    int queue_scroll_ = 0;
    int current_playing_queue_idx_ = -1;

    // Playback state & modes
    RepeatMode repeat_mode_ = RepeatMode::Off;
    bool shuffle_enabled_ = false;

    // Log pane
    bool show_log_pane_ = false;
    int log_scroll_ = 0;

    // Search / Filter
    bool is_search_active_ = false;
    std::string search_query_;
    std::vector<size_t> search_matches_;
    int search_match_idx_ = -1;

    // UI state
    int term_width_ = 80;
    int term_height_ = 24;
    int spinner_frame_ = 0;
    std::string status_notification_;
    std::chrono::steady_clock::time_point status_notification_time_;

    mutable std::mutex data_mutex_;

    // Initialization and rendering
    void init_curses();
    void cleanup_curses();
    void setup_colors();
    void render();
    void handle_input();
    void handle_resize();

    // Render components
    void render_header();
    void render_browse_view();
    void render_tracks_view();
    void render_queue_view();
    void render_help_view();
    void render_visualizer_view();
    void render_status_bar();
    void render_log_pane();
    void render_search_prompt();

    // Actions
    void play_current_selection();
    void play_queue_index(int idx);
    void play_track_now(const Track& track);
    void next_track();
    void prev_track();
    void add_selected_to_queue();
    void add_playlist_to_queue();
    void remove_selected_from_queue();
    void clear_queue();
    void toggle_pause();
    void stop_playback();
    void seek_relative(double seconds);
    void adjust_volume(double delta);
    void toggle_repeat();
    void toggle_shuffle();
    void refresh_current_playlist();
    void switch_pane();
    void perform_search(const std::string& query);
    void next_search_match();
    void prev_search_match();
    void set_notification(const std::string& msg);

    void prefetch_next();
};

} // namespace ytmp
