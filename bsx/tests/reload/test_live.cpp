// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "live_model.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>

#define CHECK(test) do { if (!(test)) { \
    std::fprintf(stderr, "test_live.cpp(%d) failed: %s\n", __LINE__, #test); std::exit(1); \
} } while (false)

namespace {
bsx_event_fn frame = nullptr, key = nullptr, revive = nullptr;
unsigned attempts = 0;
bool deny = true, ok = false;
Probe model{};
bsx_reload_info state{};
bsx_result subscribe(bsx_plugin*, uint32_t event, bsx_event_fn fn, void*) {
    if (event == BSX_EVENT_FRAME) frame = fn;
    else if (event == BSX_EVENT_KEY) {
        ++attempts;
        if (deny) return BSX_E_UNAVAILABLE;
        CHECK(!key);
        key = fn;
    } else if (event == BSX_EVENT_REVIVE) {
        CHECK(!revive);
        revive = fn;
    } else CHECK(false);
    return BSX_OK;
}
bsx_result unsubscribe(bsx_plugin*, uint32_t event, bsx_event_fn fn) {
    auto& registered = event == BSX_EVENT_KEY ? key : revive;
    CHECK(fn == registered);
    registered = nullptr;
    return BSX_OK;
}
void update(uint32_t, const void*, void*) {
    ok = bsx_reload_live_update(&model) != 0;
    state = bsx_reload_status();
}
void tick() { frame(BSX_EVENT_FRAME, nullptr, nullptr); }
void wait() {
    using namespace std::chrono_literals;
    const auto end = std::chrono::steady_clock::now() + 5s;
    do {
        tick();
        if (!state.busy) return;
        std::this_thread::sleep_for(2ms);
    } while (std::chrono::steady_clock::now() < end);
    CHECK(false);
}
}

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    CHECK(argc == 3 && fs::create_directory("Live"));
    CHECK(fs::copy_file(argv[1], "Live/Live.A.dll"));
    CHECK(fs::copy_file(argv[2], "Live/Live.B.dll"));
    const auto folder = fs::current_path().u8string();
    bsx_interface api{};
    api.struct_size = sizeof(api);
    api.api_version = 3;
    api.plugin_dir_utf8 = reinterpret_cast<const char*>(folder.c_str());
    api.subscribe = subscribe;
    api.unsubscribe = unsubscribe;
    api.get_service = [](const char*) -> void* { return nullptr; };
    api.log = [](bsx_plugin*, bsx_log_level, const char* text) { std::puts(text); };
    CHECK(bsx_reload_live_subscribe(&api, update, nullptr, "Probe", 128) == BSX_E_ARGS);
    CHECK(bsx_reload_live_subscribe(&api, update, nullptr, "Probe", BSX_LIVE_KEY | BSX_LIVE_REVIVE) == BSX_OK);
    CHECK(!bsx_reload_live_update(&model));
    model.events = BSX_LIVE_KEY | BSX_LIVE_REVIVE;
    wait();
    tick();
    CHECK(ok && attempts == 1 && !key && revive && model.unavailable == BSX_LIVE_KEY);
    bsx_revive_event event{sizeof(event), 8, 0, 0, 1};
    for (unsigned i = 0; i < BSX_LIVE_CAPACITY + 3; ++i) revive(BSX_EVENT_REVIVE, &event, nullptr);
    event.struct_size = 1;
    revive(BSX_EVENT_REVIVE, &event, nullptr);
    tick();
    CHECK(model.delivered == BSX_LIVE_CAPACITY && model.dropped == 3 && model.last == 8);
    CHECK(attempts == 1);
    model.events = 0;
    tick();
    CHECK(!revive && !key);
    deny = false;
    model.events = BSX_LIVE_KEY;
    tick();
    CHECK(key && !revive && attempts == 2);
    bsx_key_event press{sizeof(press), 40, 0, 1, 0, 0, 1, 0};
    key(BSX_EVENT_KEY, &press, nullptr);
    press.virtual_key = 41;
    tick();
    CHECK(model.last == 40 && model.delivered == BSX_LIVE_CAPACITY + 1);
    for (model.invalid = 1; model.invalid <= 3; ++model.invalid) {
        const auto calls = model.calls;
        tick();
        CHECK(!ok && model.calls == calls && key && !revive);
    }
    model.invalid = 0;
    model.events = BSX_LIVE_DEATH;
    tick();
    CHECK(!ok && key && !revive);
    model.events = BSX_LIVE_KEY;
    bsx_reload_request();
    wait();
    CHECK(ok && state.generation == 1 && state.slot == 'A' && model.calls < 99999);
    CHECK(std::string(state.message).find("declined") != std::string::npos && key && attempts == 2);
    model.events = 0;
    tick();
    CHECK(ok && !key && !revive);
    std::puts("PASS: live validation, fallback, unavailable events, copied payloads and overflow");
}
