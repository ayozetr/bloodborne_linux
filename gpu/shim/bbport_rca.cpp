// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// RecompAchievements (opt-in, BB_RCA_ACHIEVEMENTS=1, the launcher's switch): the game's trophies earn
// the achievements of the set "bbport: Bloodborne" (rca/achievement_map.h) on the account
// the launcher linked (bb-rca). The SDK's client lives on a thread of its own, the one
// thread that calls it; the runtime only hands it trophy ids. Nothing here waits for the network:
// the SDK keeps unsent unlocks on disk and sends them when it can, also on a later run.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "bbport_rca.h"
#include "rca/achievement_map.h"
#include "rca/rca_setup.h"
#include "rca/save_scan.h"
#include "shim/bb_env.h"
#include "../../src/runtime_map.h"

extern "C" int runtime_savedata_active_slot(char* dir, size_t size);

namespace {

std::mutex mutex;
std::condition_variable wake;
std::vector<int> pending; // trophy ids for the client's thread
bool stopping = false;
std::atomic<bool> active{false}; // the client's thread takes trophies
std::thread worker;
std::atomic<std::uintptr_t> image_base{0}; // 1.09's image (bbgpu_patch_image)

// FIRST_DREAM, which no trophy earns: the player's character in the Hunter's Dream (m21_00; m21_01
// is the Abandoned Old Workshop; scripts/discord_presence.py names the areas), read as Hunter's
// Atlas reads it.
bool InHuntersDream() {
    BbMapLocation location;
    return runtime_map_location_in(image_base.load(std::memory_order_relaxed), &location) &&
           location.block >> 16 == 0x1500;
}

// A character in the world: its save is the last one the game opened (src/runtime_file.c), not
// one the title menu read.
bool InWorld() {
    return runtime_map_player_in_world(image_base.load(std::memory_order_relaxed)) != 0;
}

// FIRST_WEAPON_UPGRADE and FIRST_CHALICE_DUNGEON, which no trophy earns either: read from the
// character save the game uses (rca/save_scan.h), each time the game writes it (in one rename,
// src/runtime_file.c, so never half written).
struct SaveWatch {
    std::string path;
    std::filesystem::file_time_type written{};
    bool upgrade_sent = false;
    bool dungeon_sent = false;
};

void ScanSave(rca_client* client, SaveWatch& watch) {
    if (watch.upgrade_sent && watch.dungeon_sent) {
        return;
    }
    char dir[1024];
    const int slot = runtime_savedata_active_slot(dir, sizeof(dir));
    if (slot < 0 || !dir[0]) {
        return;
    }
    char name[16];
    std::snprintf(name, sizeof(name), "userdata%04d", slot);
    const std::string path = std::string(dir) + "/" + name;
    std::error_code error;
    const auto written = std::filesystem::last_write_time(path, error);
    if (error || (path == watch.path && written == watch.written)) {
        return;
    }
    watch.path = path;
    watch.written = written;
    std::ifstream file(path, std::ios::binary);
    const std::vector<unsigned char> data{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (!watch.upgrade_sent && bb_save_max_weapon_level(data.data(), data.size()) >= 1) {
        watch.upgrade_sent = true;
        rca_unlock(client, "FIRST_WEAPON_UPGRADE");
    }
    if (!watch.dungeon_sent && bb_save_cleared_chalice_dungeon(data.data(), data.size()) == 1) {
        watch.dungeon_sent = true;
        rca_unlock(client, "FIRST_CHALICE_DUNGEON");
    }
}

// The frame rate above the PS4's 30 (BB_FPS: uncap, the default, 60 or 90): the frame rate hooks
// are in (shim/bbport_frame_rate.cpp).
bool FrameRateAbove30() {
    const char* fps = bb_env("BB_FPS");
    return !fps || !*fps || std::strcmp(fps, "uncap") == 0 || std::atoi(fps) > 30;
}

void Log(void*, rca_log_level level, const char* message) {
    if (level >= RCA_LOG_INFO) {
        std::printf("Achievements: %s\n", message);
    }
}

const char* SoftcoreReasons(unsigned reasons) {
    if (reasons & RCA_SOFTCORE_UNVERIFIED_BUILD) {
        return "softcore (this build is not a registered release)";
    }
    if (reasons & RCA_SOFTCORE_ASSIST_ON) {
        return "softcore (an assist option is on)";
    }
    return reasons ? "softcore (a mod not allowed in hardcore)" : "hardcore";
}

void Report(const rca_event& ev) {
    switch (ev.type) {
    case RCA_EVENT_SESSION_STARTED:
        std::printf("Achievements: session started, %s\n", SoftcoreReasons(ev.data.session_started.softcore_reasons));
        break;
    case RCA_EVENT_SESSION_FAILED: {
        const auto reason = ev.data.session_failed.reason;
        std::printf("Achievements: no session: %s\n",
                    reason == RCA_SESSION_FAILURE_CANNOT_COLLECT ? "confirm the account's email on recompachievements.org"
                    : reason == RCA_SESSION_FAILURE_SET_NOT_ACTIVE ? "the game's achievements are not live yet"
                    : reason == RCA_SESSION_FAILURE_UPDATE_REQUIRED ? "this version can no longer earn them (update the port)"
                                                                    : "refused (see the lines above)");
        break;
    }
    case RCA_EVENT_HARDCORE_CHANGED:
        std::printf("Achievements: now %s\n", SoftcoreReasons(ev.data.hardcore_changed.softcore_reasons));
        break;
    case RCA_EVENT_UNLOCK_RESULT: {
        const auto outcome = ev.data.unlock_result.outcome;
        std::printf("Achievements: %s %s (%s)\n", ev.data.unlock_result.api_key_name,
                    outcome == RCA_UNLOCK_OUTCOME_UNLOCKED   ? "unlocked"
                    : outcome == RCA_UNLOCK_OUTCOME_UPGRADED ? "upgraded"
                                                             : "already earned",
                    ev.data.unlock_result.state == RCA_UNLOCK_HARDCORE ? "hardcore" : "softcore");
        break;
    }
    case RCA_EVENT_UNLOCK_REJECTED:
        std::printf("Achievements: %s refused (%s)\n", ev.data.unlock_rejected.api_key_name,
                    ev.data.unlock_rejected.reason == RCA_UNLOCK_REJECTED_UNKNOWN_ACHIEVEMENT ? "unknown to the platform"
                                                                                              : "see the lines above");
        break;
    case RCA_EVENT_MEDAL_EARNED: {
        // SDK 1.1: after the unlock that earned or raised the game's completion medal.
        const auto tier = ev.data.medal_earned.tier;
        std::printf("Achievements: completion medal now %s\n",
                    tier == RCA_MEDAL_PLATINUM ? "platinum (every achievement in hardcore)"
                    : tier == RCA_MEDAL_GOLD   ? "gold (the progression achievements in hardcore)"
                    : tier == RCA_MEDAL_SILVER ? "silver (the progression achievements)"
                                               : "of a tier this version does not know");
        break;
    }
    case RCA_EVENT_SIGNED_OUT:
        std::printf("Achievements: the account's link was revoked on the website; link it again in the launcher\n");
        break;
    case RCA_EVENT_UPDATE_REQUIRED:
        std::printf("Achievements: this version can no longer earn them (update the port)\n");
        break;
    default:
        break;
    }
}

// The trophies the game unlocked in earlier sessions (BB_TROPHY_DIR/earned.tsv: "id<TAB>time"),
// not those marked in the launcher as earned on a PS4 ("id<TAB>time<TAB>manual").
std::vector<int> EarnedBefore() {
    std::vector<int> ids;
    const char* dir = bb_env("BB_TROPHY_DIR");
    if (!dir || !*dir) {
        return ids;
    }
    std::ifstream file(std::string(dir) + "/earned.tsv");
    for (std::string line; std::getline(file, line);) {
        const auto tab = line.find('\t');
        if (tab == std::string::npos || tab == 0 || line.find('\t', tab + 1) != std::string::npos ||
            line.find_first_not_of("0123456789") != tab) {
            continue;
        }
        ids.push_back(std::atoi(line.c_str()));
    }
    return ids;
}

// Once the platform accepted the session (its list says what the player has): the achievements
// of trophies earned before the account was linked, or while achievements were off. Only those
// the player doesn't have, so an unlock already counted never changes.
void SendEarlier(rca_client* client) {
    int sent = 0;
    for (const int id : EarnedBefore()) {
        const char* names[2];
        const int count = bb_achievements_for_trophy(id, names);
        for (int i = 0; i < count; ++i) {
            if (rca_unlock_state_of(client, names[i]) == RCA_UNLOCK_NONE && rca_unlock(client, names[i]) == RCA_OK) {
                ++sent;
            }
        }
    }
    if (sent) {
        std::printf("Achievements: %d from trophies earned before\n", sent);
    }
}

// The build the platform verifies (its SHA-256, registered for each release): this library, the
// port's own code. Not the process's executable: in the AppImage that is sharun's loader, the same
// file in every release.
std::string ThisLibrary() {
    Dl_info info{};
    if (!dladdr(reinterpret_cast<void*>(&ThisLibrary), &info) || !info.dli_fname) {
        return {};
    }
    char resolved[4096];
    return realpath(info.dli_fname, resolved) ? std::string(resolved) : std::string(info.dli_fname);
}

void Run(std::string data_dir) {
    rca_config config;
    rca_config_init(&config);
    if (bb_rca_configure(&config, data_dir.c_str()) != 0) {
        std::printf("Achievements: this build has no RecompAchievements game key: off\n");
        return;
    }
    config.log = Log;
    const std::string library = ThisLibrary();
    if (!library.empty()) {
        config.executable_path = library.c_str();
        std::printf("Achievements: this build is identified by %s\n", library.c_str());
    }
    rca_client* client = nullptr;
    if (rca_client_create(&config, &client) != RCA_OK) {
        std::printf("Achievements: the client did not start: off\n");
        return;
    }
    if (!rca_is_linked(client)) {
        std::printf("Achievements: no account linked (launcher: Settings, Achievements): off\n");
        rca_client_destroy(client);
        return;
    }
    // Every option that changes the game's difficulty, on or off (the platform rates each).
    const rca_toggle toggles[] = {{"uncapped_fps", FrameRateAbove30() ? 1 : 0}};
    rca_session_options options;
    rca_session_options_init(&options);
    options.toggles = toggles;
    options.toggle_count = sizeof toggles / sizeof toggles[0];
    const rca_result started = rca_session_start(client, &options);
    if (started != RCA_OK) {
        std::printf("Achievements: no session (%d): off\n", int(started));
        rca_client_destroy(client);
        return;
    }
    active = true;
    std::printf("Achievements: on\n");
    std::vector<int> trophies;
    bool earlier_sent = false;
    bool dream_sent = false;
    SaveWatch save;
    unsigned ticks = 0;
    // BB_RCA_TEST=<id>,<id>...: those trophies handed over once, as if the game unlocked
    // them (against a test platform, BB_RCA_API_URL).
    if (const char* test = bb_env("BB_RCA_TEST"); test && *test) {
        for (const char* at = test; *at;) {
            char* end = nullptr;
            const long id = std::strtol(at, &end, 10);
            if (end == at) {
                break;
            }
            trophies.push_back(int(id));
            at = *end == ',' ? end + 1 : end;
        }
    }
    for (bool last = false; !last;) {
        {
            std::unique_lock lock{mutex};
            wake.wait_for(lock, std::chrono::milliseconds(100), [] { return stopping || !pending.empty(); });
            trophies.swap(pending);
            last = stopping;
        }
        for (const int id : trophies) {
            const char* names[2];
            const int count = bb_achievements_for_trophy(id, names);
            for (int i = 0; i < count; ++i) {
                const rca_result result = rca_unlock(client, names[i]);
                if (result != RCA_OK) {
                    std::printf("Achievements: %s not sent (%d)\n", names[i], int(result));
                }
            }
        }
        trophies.clear();
        // The areas, once a second (a guarded read of a few pointers).
        ++ticks;
        if (!dream_sent && ticks % 10 == 0 && InHuntersDream()) {
            dream_sent = true;
            rca_unlock(client, "FIRST_DREAM");
        }
        // The save, every 2 seconds in the world (one file time; the file only when it changed).
        if (ticks % 20 == 5 && InWorld()) {
            ScanSave(client, save);
        }
        rca_event ev;
        while (rca_poll(client, &ev)) {
            Report(ev);
            if (ev.type == RCA_EVENT_SESSION_STARTED && !earlier_sent) {
                earlier_sent = true;
                SendEarlier(client);
            }
        }
    }
    active = false;
    rca_session_end(client);
    rca_client_destroy(client);
}

// Ends the session when the game exits (what is still unsent stays on disk for the next run).
struct Stop {
    ~Stop() {
        if (!worker.joinable()) {
            return;
        }
        {
            std::scoped_lock lock{mutex};
            stopping = true;
        }
        wake.notify_one();
        worker.join();
    }
} stop;

} // namespace

void BbRca::SetImage(unsigned char* image) {
    image_base.store(reinterpret_cast<std::uintptr_t>(image), std::memory_order_relaxed);
}

/// The runtime's sceNpTrophyRegisterContext: starts the client when the player turned
/// achievements on. Once.
extern "C" void bbgpu_rca_start(const char* user_dir) {
    static std::once_flag once;
    std::call_once(once, [user_dir] {
        const char* on = bb_env("BB_RCA_ACHIEVEMENTS");
        if (!on || std::strcmp(on, "1") != 0) {
            return;
        }
        char data_dir[4096];
        if (bb_rca_data_dir(data_dir, sizeof data_dir, user_dir) != 0) {
            std::printf("Achievements: no user folder: off\n");
            return;
        }
        worker = std::thread(Run, std::string(data_dir));
    });
}

/// The runtime's sceNpTrophyUnlockTrophy, every call (also for a trophy earned before: the
/// platform answers "already earned" without counting it twice).
extern "C" void bbgpu_rca_trophy(int id) {
    if (!active) {
        return;
    }
    {
        std::scoped_lock lock{mutex};
        pending.push_back(id);
    }
    wake.notify_one();
}
