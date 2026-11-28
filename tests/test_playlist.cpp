#include "ytmp/playlist/playlist_fetcher.hpp"
#include <cassert>
#include <iostream>
#include <functional>

void register_test(const std::string& name, std::function<void()> func);

static void test_playlist_json_parsing() {
    std::string json_str = R"({
        "_type": "playlist",
        "id": "PL1234567890",
        "title": "My Favorite Tracks",
        "entries": [
            {
                "id": "dQw4w9WgXcQ",
                "title": "Never Gonna Give You Up",
                "duration": 213,
                "uploader": "Rick Astley",
                "url": "https://www.youtube.com/watch?v=dQw4w9WgXcQ"
            },
            {
                "id": "abc123xyz",
                "title": "Chill Beats 24/7",
                "duration": 1800,
                "channel": "Lofi Girl"
            },
            {
                "id": "video_no_dur",
                "title": "Live Stream or Unknown",
                "uploader_id": "Artist99"
            }
        ]
    })";

    std::vector<ytmp::Track> tracks = ytmp::PlaylistFetcher::parse_playlist_json(json_str);
    assert(tracks.size() == 3);

    assert(tracks[0].id == "dQw4w9WgXcQ");
    assert(tracks[0].title == "Never Gonna Give You Up");
    assert(tracks[0].duration == 213);
    assert(tracks[0].uploader == "Rick Astley");
    assert(tracks[0].url == "https://www.youtube.com/watch?v=dQw4w9WgXcQ");

    assert(tracks[1].id == "abc123xyz");
    assert(tracks[1].title == "Chill Beats 24/7");
    assert(tracks[1].duration == 1800);
    assert(tracks[1].uploader == "Lofi Girl");
    assert(tracks[1].url == "https://www.youtube.com/watch?v=abc123xyz");

    assert(tracks[2].id == "video_no_dur");
    assert(tracks[2].title == "Live Stream or Unknown");
    assert(tracks[2].duration == 0);
    assert(tracks[2].uploader == "Artist99");
}

static void test_playlist_empty_or_single() {
    std::string empty_json = "{}";
    assert(ytmp::PlaylistFetcher::parse_playlist_json(empty_json).empty());

    std::string single_video_json = R"({
        "id": "single123",
        "title": "Solo Video",
        "uploader": "Solo Artist",
        "duration": 120
    })";

    std::vector<ytmp::Track> single_tracks = ytmp::PlaylistFetcher::parse_playlist_json(single_video_json);
    assert(single_tracks.size() == 1);
    assert(single_tracks[0].id == "single123");
    assert(single_tracks[0].title == "Solo Video");
}

struct AutoRegisterPlaylist {
    AutoRegisterPlaylist() {
        register_test("Playlist: JSON Parsing Multiple Entries", test_playlist_json_parsing);
        register_test("Playlist: JSON Parsing Empty and Single Entry", test_playlist_empty_or_single);
    }
} g_auto_register_playlist;
