// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "model.h"
#include <bsx/ui.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>

namespace {
constexpr char name[] = "Combat Report";
constexpr const char* after[] = {"BSX.Overlay", nullptr};
constexpr bsx_plugin_info info{sizeof(bsx_plugin_info), BSX_API_VERSION, name, "0.1.0",
    "BSX example", nullptr, 0, nullptr, after, 0, 3};
const bsx_interface* bsx = nullptr;
const bsx_overlay_ui_service_v1* ui = nullptr;
struct Panel {
    uint64_t id, mode, detail, totals, status, sample, window, swap;
} panel{};

// Combat observations and deferred UI actions arrive on FRAME. The permanent
// plugin keeps the history. No game pointer, UI handle or callback crosses over.
struct History {
    uint64_t epoch, hits, deaths, revives;
    Hit recent[report_capacity];
} live{};
constexpr Hit sample[] = {
    {41, 7}, {41, 7}, {23, 7}, {41, 7}, {19, 3}, {41, 8},
    {23, 8}, {41, 3}, {19, 3}, {23, 1}, {41, 1}, {41, 7}
};
bool preview = false, short_window = false, dirty = true;
std::atomic<bool> clear_pending{false};

void clear(uint32_t, const void*, void*) { clear_pending.store(true); }

void begin_epoch(uint64_t epoch) {
    if (clear_pending.exchange(false) || live.epoch != epoch) {
        live = {};
        live.epoch = epoch;
    }
    dirty = true;
}

void observe(uint32_t event, const void* data, void*) {
    if (!data) return;
    if (event == BSX_EVENT_HIT) {
        const auto& hit = *static_cast<const bsx_hit_event*>(data);
        if (hit.struct_size < sizeof(hit)) return;
        begin_epoch(hit.generation);
        std::memmove(live.recent + 1, live.recent, (report_capacity - 1) * sizeof(Hit));
        live.recent[0] = {hit.skill_key, hit.target_key};
        ++live.hits;
    } else if (event == BSX_EVENT_DEATH) {
        const auto& death = *static_cast<const bsx_death_event*>(data);
        if (death.struct_size < sizeof(death)) return;
        begin_epoch(death.generation);
        ++live.deaths;
    } else if (event == BSX_EVENT_REVIVE) {
        const auto& revive = *static_cast<const bsx_revive_event*>(data);
        if (revive.struct_size < sizeof(revive)) return;
        begin_epoch(revive.generation);
        ++live.revives;
    }
}

void action(uint64_t id, uint64_t widget, uint32_t kind, uint8_t checked, float, int32_t,
            const char*, void*) {
    if (!id || id != panel.id) return;
    if (kind == BSX_OVERLAY_UI_BUTTON && widget == panel.swap) bsx_reload_request();
    if (kind == BSX_OVERLAY_UI_CHECKBOX && widget == panel.sample) preview = checked != 0;
    if (kind == BSX_OVERLAY_UI_CHECKBOX && widget == panel.window) short_window = checked != 0;
    dirty = true;
}

bool build_panel() {
    ui = static_cast<const bsx_overlay_ui_service_v1*>(bsx->get_service(BSX_OVERLAY_UI_SERVICE_V1));
    if (!ui || ui->struct_size < sizeof(*ui) || ui->api_version < 1 ||
        !ui->create_panel || !ui->remove_panel || !ui->add_text || !ui->add_progress ||
        !ui->add_button || !ui->add_checkbox || !ui->set_text || !ui->set_value) return false;
    auto* ctx = ui->context;
    return ui->create_panel(ctx, name, name, &panel.id) == BSX_OK && panel.id &&
        ui->add_text(ctx, panel.id, "Loading...", &panel.mode) == BSX_OK &&
        ui->add_progress(ctx, panel.id, 0.f, "", &panel.detail) == BSX_OK &&
        ui->add_text(ctx, panel.id, "", &panel.totals) == BSX_OK &&
        ui->add_checkbox(ctx, panel.id, "Sample data", preview, action, nullptr, &panel.sample) == BSX_OK &&
        ui->add_checkbox(ctx, panel.id, "Last 8 only", short_window, action, nullptr, &panel.window) == BSX_OK &&
        ui->add_button(ctx, panel.id, "Swap DLL", action, nullptr, &panel.swap) == BSX_OK &&
        ui->add_text(ctx, panel.id, "", &panel.status) == BSX_OK;
}

bool display(const Report& report, bsx_reload_info state) {
    if (!panel.id && !build_panel()) return false;
    auto* ctx = ui->context;
    char mode[128], totals[128];
    std::snprintf(mode, sizeof(mode), "DLL %c  #%llu  |  %.47s  |  %s  %u/%u", state.slot,
                  static_cast<unsigned long long>(state.generation), report.title,
                  preview ? "Sample" : "Live", report.count, short_window ? 8u : 32u);
    std::snprintf(totals, sizeof(totals), "Live observations   Hits %llu   Deaths %llu   Revives %llu",
                  static_cast<unsigned long long>(live.hits), static_cast<unsigned long long>(live.deaths),
                  static_cast<unsigned long long>(live.revives));
    return ui->set_text(ctx, panel.id, panel.mode, mode) == BSX_OK &&
        ui->set_value(ctx, panel.id, panel.detail, 0, report.fraction, 0) == BSX_OK &&
        ui->set_text(ctx, panel.id, panel.detail, report.detail) == BSX_OK &&
        ui->set_text(ctx, panel.id, panel.totals, totals) == BSX_OK &&
        ui->set_text(ctx, panel.id, panel.status, state.message) == BSX_OK;
}

void frame(uint32_t, const void*, void*) {
    if (clear_pending.exchange(false) && (live.epoch || live.hits || live.deaths || live.revives)) {
        live = {};
        dirty = true;
    }
    static unsigned frames = 0;
    static uint64_t last_generation = 0;
    static char last_status[160]{};
    const auto before = bsx_reload_status();
    if (!dirty && ++frames < 30 && !before.busy && !std::strcmp(last_status, before.message)) return;
    frames = 0;
    dirty = false;

    Report report{};
    const auto available = preview ? sizeof(sample) / sizeof(Hit) : live.hits;
    report.count = static_cast<uint32_t>(std::min<uint64_t>(available, short_window ? 8u : 32u));
    std::copy_n(preview ? sample : live.recent, report.count, report.recent);
    if (!bsx_reload_update(&report)) {
        std::snprintf(report.title, sizeof(report.title), "Waiting for logic");
    }
    report.detail[sizeof(report.detail) - 1] = '\0';
    const auto state = bsx_reload_status();
    if (state.generation != last_generation) {
        last_generation = state.generation;
        char line[160];
        std::snprintf(line, sizeof(line), "DLL %c %.47s | %s %u | live hits %llu, deaths %llu, revives %llu",
            state.slot, report.title, preview ? "sample" : "live", report.count,
            static_cast<unsigned long long>(live.hits), static_cast<unsigned long long>(live.deaths),
            static_cast<unsigned long long>(live.revives));
        bsx->log(bsx->self, BSX_LOG_INFO, line);
    }
    std::snprintf(last_status, sizeof(last_status), "%s", state.message);
    static bool waiting = false;
    if (!display(report, state)) {
        if (!waiting) bsx->log(bsx->self, BSX_LOG_WARN, "Waiting for BSX.Overlay.UI/1 or a free panel");
        waiting = true;
        if (panel.id) {
            const auto result = ui->remove_panel(ui->context, panel.id);
            if (result == BSX_OK || result == BSX_E_NOT_FOUND) panel = {};
        }
    } else {
        if (waiting) bsx->log(bsx->self, BSX_LOG_INFO, "Combat Report panel ready");
        waiting = false;
    }
}
} // namespace

extern "C" BSX_EXPORT const bsx_plugin_info* bsx_plugin_query() { return &info; }

extern "C" BSX_EXPORT int bsx_plugin_load(const bsx_interface* api) {
    if (!api || api->struct_size < sizeof(*api) || !api->get_service || !api->log) return 0;
    bsx = api;
    if (bsx_reload_subscribe(api, frame, nullptr) != BSX_OK) {
        api->log(api->self, BSX_LOG_ERROR, "Cannot subscribe to FRAME for reload");
        return 0;
    }
    struct Watch { uint32_t event; bsx_event_fn fn; const char* failure; };
    const Watch events[] = {
        {BSX_EVENT_HIT, observe, "HIT unavailable. Try Sample data."},
        {BSX_EVENT_DEATH, observe, "DEATH unavailable."},
        {BSX_EVENT_REVIVE, observe, "REVIVE unavailable."},
        {BSX_EVENT_TITLE_SCREEN, clear, "TITLE_SCREEN reset unavailable."},
        {BSX_EVENT_LOAD_REQUEST, clear, "LOAD_REQUEST reset unavailable."},
        {BSX_EVENT_SAVE_LOAD, clear, "SAVE_LOAD reset unavailable."}
    };
    for (const auto& event : events)
        if (api->subscribe(api->self, event.event, event.fn, nullptr) != BSX_OK)
            api->log(api->self, BSX_LOG_WARN, event.failure);
    api->log(api->self, BSX_LOG_INFO, "Open F10 > Mods > Combat Report > Sample data > Swap DLL");
    return 1;
}
