#include "ytmp/cache/cache_manager.hpp"
#include <cassert>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <thread>
#include <chrono>
#include <functional>

namespace fs = std::filesystem;

void register_test(const std::string& name, std::function<void()> func);

static void create_dummy_file(const std::string& path, size_t size_bytes) {
    fs::create_directories(fs::path(path).parent_path());
    std::ofstream out(path, std::ios::binary);
    std::string data(size_bytes, 'A');
    out.write(data.data(), data.size());
}

static void test_cache_lru_eviction() {
    std::string test_dir = "/tmp/ytmp_test_cache_" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
    fs::create_directories(test_dir);

    // Max cache size 500 KB
    uint64_t max_size = 500 * 1024;
    ytmp::CacheManager mgr(test_dir, max_size);

    std::string audio_dir = mgr.get_audio_dir();
    std::string file1 = (fs::path(audio_dir) / "track1.opus").string();
    std::string file2 = (fs::path(audio_dir) / "track2.opus").string();
    std::string file3 = (fs::path(audio_dir) / "track3.opus").string();

    // 200 KB each -> total 600 KB > 500 KB limit
    create_dummy_file(file1, 200 * 1024);
    mgr.register_track("track1", file1, false);

    std::this_thread::sleep_for(std::chrono::milliseconds(20));

    create_dummy_file(file2, 200 * 1024);
    mgr.register_track("track2", file2, false);

    std::this_thread::sleep_for(std::chrono::milliseconds(20));

    create_dummy_file(file3, 200 * 1024);
    mgr.register_track("track3", file3, false);

    assert(mgr.get_current_cache_size() == 600 * 1024);

    // Enforce LRU without protections: track1 is oldest, should be evicted
    auto res = mgr.enforce_lru();
    assert(res.items_evicted == 1);
    assert(res.evicted_ids.size() == 1);
    assert(res.evicted_ids[0] == "track1");
    assert(!fs::exists(file1));
    assert(fs::exists(file2));
    assert(fs::exists(file3));
    assert(mgr.get_current_cache_size() == 400 * 1024);

    fs::remove_all(test_dir);
}

static void test_cache_lru_with_protection() {
    std::string test_dir = "/tmp/ytmp_test_cache_prot_" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
    fs::create_directories(test_dir);

    uint64_t max_size = 350 * 1024;
    ytmp::CacheManager mgr(test_dir, max_size);

    std::string audio_dir = mgr.get_audio_dir();
    std::string file1 = (fs::path(audio_dir) / "t1.opus").string();
    std::string file2 = (fs::path(audio_dir) / "t2.opus").string();

    create_dummy_file(file1, 200 * 1024);
    mgr.register_track("t1", file1, false);

    std::this_thread::sleep_for(std::chrono::milliseconds(20));

    create_dummy_file(file2, 200 * 1024);
    mgr.register_track("t2", file2, false);

    // Total = 400 KB > 350 KB.
    // t1 is older, BUT t1 is protected!
    auto res = mgr.enforce_lru({"t1"});
    assert(res.items_evicted == 1);
    assert(res.evicted_ids[0] == "t2");
    assert(fs::exists(file1));
    assert(!fs::exists(file2));

    fs::remove_all(test_dir);
}

static void test_cache_index_persistence() {
    std::string test_dir = "/tmp/ytmp_test_cache_persist_" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
    fs::create_directories(test_dir);

    std::string fpath = (fs::path(test_dir) / "audio" / "persisted_track.m4a").string();
    create_dummy_file(fpath, 1024);

    {
        ytmp::CacheManager mgr(test_dir, 10 * 1024 * 1024);
        mgr.register_track("persisted_track", fpath, true);
        mgr.save_index();
    }

    {
        // Re-open in fresh manager
        ytmp::CacheManager mgr2(test_dir, 10 * 1024 * 1024);
        assert(mgr2.get_needs_auth("persisted_track") == true);
        auto cached = mgr2.get_cached_track_path("persisted_track");
        assert(cached.has_value());
        assert(cached.value() == fpath);
    }

    fs::remove_all(test_dir);
}

struct AutoRegisterCache {
    AutoRegisterCache() {
        register_test("Cache: LRU Eviction of Oldest Item", test_cache_lru_eviction);
        register_test("Cache: LRU Eviction with Protected Items", test_cache_lru_with_protection);
        register_test("Cache: Index Persistence Across Restarts", test_cache_index_persistence);
    }
} g_auto_register_cache;
