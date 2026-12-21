// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Optional resident bridge. No service, UI handle or registration belongs to a companion.
#include <bsx/reload_live.h>
#include "dispatch.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
const bsx_interface* api = nullptr;
char owner[BSX_OVERLAY_UI_MAX_TEXT]{};
uint32_t allowed = 0, requested = 0, subscribed = 0, unavailable = 0;
uint64_t last_generation = 0;

// Only FRAME-delivered events are eligible. Overlay actions are deferred to
// FRAME too. Do not extend this list to arbitrary caller-thread events.
struct Source { uint32_t mask, event; };
constexpr Source sources[] = {
    {BSX_LIVE_HIT, BSX_EVENT_HIT}, {BSX_LIVE_DEATH, BSX_EVENT_DEATH},
    {BSX_LIVE_REVIVE, BSX_EVENT_REVIVE}, {BSX_LIVE_KEY, BSX_EVENT_KEY}
};
bsx_live_inbox pending{};
void push(const bsx_live_event& event) {
    if (pending.count < BSX_LIVE_CAPACITY) pending.events[pending.count++] = event;
    else if (pending.dropped != UINT32_MAX) ++pending.dropped;
}

template<class T>
bool read(const void* data, T& out) {
    if (!data || static_cast<const T*>(data)->struct_size < sizeof(T)) return false;
    out = *static_cast<const T*>(data);
    out.struct_size = sizeof(T);
    return true;
}

void receive(uint32_t type, const void* data, void*) {
    // A provider can fail an unsubscribe. Stop forwarding immediately
    // and keep its registration so an off/on change cannot duplicate it.
    for (auto s : sources) if (s.event == type && !(requested & s.mask)) return;
    bsx_live_event event{};
    event.type = type;
    switch (type) {
    case BSX_EVENT_HIT:    if (!read(data, event.data.hit)) return; break;
    case BSX_EVENT_DEATH:  if (!read(data, event.data.death)) return; break;
    case BSX_EVENT_REVIVE: if (!read(data, event.data.revive)) return; break;
    case BSX_EVENT_KEY:    if (!read(data, event.data.key)) return; break;
    default: return;
    }
    push(event);
}

void reconcile(uint32_t wanted, uint64_t generation) {
    if (generation == last_generation && wanted == requested) return;
    requested = wanted;
    if (generation != last_generation) unavailable = 0;
    last_generation = generation;
    unavailable &= wanted;
    for (auto s : sources) {
        const bool on = (wanted & s.mask) != 0;
        if (on == ((subscribed & s.mask) != 0) || (unavailable & s.mask)) continue;
        const auto result = on ? api->subscribe(api->self, s.event, receive, nullptr)
                               : api->unsubscribe(api->self, s.event, receive);
        if (result == BSX_OK || (!on && result == BSX_E_NOT_FOUND)) {
            if (on) subscribed |= s.mask;
            else subscribed &= ~s.mask;
        } else if (on) {
            unavailable |= s.mask; // retry on a new build or an off/on change
        }
        char line[128];
        std::snprintf(line, sizeof(line), "reload event %u %s, result %d", s.event,
                      on ? "subscribe" : "unsubscribe", static_cast<int>(result));
        api->log(api->self, result == BSX_OK ? BSX_LOG_INFO : BSX_LOG_WARN, line);
    }
}

bool valid(const bsx_live_panel& p) {
    if (!std::memchr(p.title, 0, sizeof(p.title)) || (p.count && !p.title[0]) ||
        p.count > BSX_OVERLAY_UI_MAX_WIDGETS) return false;
    for (uint32_t i = 0; i < p.count; ++i) {
        const auto& w = p.widgets[i];
        if (!std::memchr(w.text, 0, sizeof(w.text)) || !std::isfinite(w.value) ||
            !std::isfinite(w.low) || !std::isfinite(w.high)) return false;
        switch (w.kind) {
        case 0: // host status
        case BSX_OVERLAY_UI_TEXT:
        case BSX_OVERLAY_UI_PROGRESS:
            if (w.id) return false;
            break;
        case BSX_OVERLAY_UI_SLIDER:
        case BSX_OVERLAY_UI_CHECKBOX:
        case BSX_OVERLAY_UI_BUTTON:
            if (!w.id || !w.text[0]) return false;
            if (w.kind != BSX_OVERLAY_UI_BUTTON && w.id == BSX_LIVE_SWAP) return false;
            if (w.kind == BSX_OVERLAY_UI_SLIDER && w.low >= w.high) return false;
            for (uint32_t j = 0; j < i; ++j) if (p.widgets[j].id == w.id) return false;
            break;
        default: return false;
        }
    }
    return true;
}

// The overlay assigns fresh widget handles after clear_panel. Match both
// handles and the kind so a queued action cannot target a replacement widget.
const bsx_overlay_ui_service_v1* ui = nullptr;
bsx_live_panel visible{};
uint64_t panel = 0, handles[BSX_OVERLAY_UI_MAX_WIDGETS]{}, drawn_generation = 0;
bool refresh_values = false;

void action(uint64_t pid, uint64_t wid, uint32_t kind, uint8_t checked, float value,
            int32_t, const char*, void*) {
    if (!pid || panel != pid || !wid) return;
    for (uint32_t i = 0; i < visible.count; ++i) {
        const auto& w = visible.widgets[i];
        if (handles[i] != wid || kind != w.kind) continue;
        if (w.id == BSX_LIVE_SWAP) return bsx_reload_request();
        bsx_live_event event{};
        event.type = BSX_LIVE_ACTION;
        event.data.action.id = w.id;
        event.data.action.value = kind == BSX_OVERLAY_UI_CHECKBOX ? float(checked != 0) :
                                  kind == BSX_OVERLAY_UI_SLIDER ? value : 1.f;
        refresh_values = true;
        if (std::isfinite(event.data.action.value)) push(event);
        return;
    }
}

bool matching(const bsx_live_panel& p) {
    if (visible.count != p.count) return false;
    for (uint32_t i = 0; i < p.count; ++i) {
        const auto& a = visible.widgets[i];
        const auto& b = p.widgets[i];
        if (a.kind != b.kind || a.id != b.id || a.low != b.low || a.high != b.high) return false;
    }
    return true;
}

bsx_result add(const bsx_live_widget& w, uint64_t* id) {
    void* ctx = ui->context;
    switch (w.kind) {
    case BSX_OVERLAY_UI_BUTTON:
        return ui->add_button(ctx, panel, w.text, action, nullptr, id);
    case BSX_OVERLAY_UI_CHECKBOX:
        return ui->add_checkbox(ctx, panel, w.text, w.value != 0, action, nullptr, id);
    case BSX_OVERLAY_UI_SLIDER:
        return ui->add_slider(ctx, panel, w.text, w.low, w.high, w.value, action, nullptr, id);
    case BSX_OVERLAY_UI_PROGRESS:
        return ui->add_progress(ctx, panel, w.value, w.text, id);
    default: return ui->add_text(ctx, panel, w.text, id);
    }
}

bool remove_panel() {
    if (!panel) return true;
    const auto rc = ui->remove_panel(ui->context, panel);
    if (rc != BSX_OK && rc != BSX_E_NOT_FOUND) return false;
    panel = 0;
    visible = {};
    return true;
}

bool present(bsx_live_panel& p, const bsx_reload_info& state) {
    if (panel && std::strcmp(visible.title, p.title) && !remove_panel()) return false;
    if (!p.title[0]) return true;
    if (!ui) {
        auto* service = static_cast<const bsx_overlay_ui_service_v1*>(
            api->get_service(BSX_OVERLAY_UI_SERVICE_V1));
        if (!service || service->struct_size < sizeof(*service) || service->api_version < 1 ||
            !service->create_panel || !service->clear_panel || !service->remove_panel ||
            !service->add_button || !service->add_checkbox || !service->add_slider ||
            !service->add_progress || !service->add_text || !service->set_text || !service->set_value)
            return false;
        ui = service;
    }
    auto* ctx = ui->context;
    const bool rebuild = !panel || state.generation != drawn_generation || !matching(p);
    if (!panel) {
        if (ui->create_panel(ctx, owner, p.title, &panel) != BSX_OK || !panel) return false;
    } else if (rebuild && ui->clear_panel(ctx, panel) != BSX_OK) return false;
    for (uint32_t i = 0; i < p.count; ++i) {
        auto& w = p.widgets[i];
        if (!w.kind) std::snprintf(w.text, sizeof(w.text), "%.127s", state.message);
        if (rebuild) {
            if (add(w, &handles[i]) != BSX_OK || !handles[i]) return false;
            continue;
        }
        const auto& old = visible.widgets[i];
        if (std::strcmp(old.text, w.text) &&
            ui->set_text(ctx, panel, handles[i], w.text) != BSX_OK) return false;
        if ((refresh_values || old.value != w.value) &&
            (w.kind == BSX_OVERLAY_UI_CHECKBOX || w.kind == BSX_OVERLAY_UI_SLIDER ||
             w.kind == BSX_OVERLAY_UI_PROGRESS) &&
            ui->set_value(ctx, panel, handles[i], w.value != 0, w.value, 0) != BSX_OK) return false;
    }
    if (rebuild) {
        char line[180];
        std::snprintf(line, sizeof(line), "reload panel %s #%llu, %u widgets", p.title,
                      static_cast<unsigned long long>(state.generation), p.count);
        api->log(api->self, BSX_LOG_INFO, line);
    }
    visible = p;
    refresh_values = false;
    drawn_generation = state.generation;
    return true;
}

// The regular export copies data back on success. Stage that result until
// its event mask and complete panel have also passed resident validation.
struct Call {
    void* model;
    uint32_t bytes;
    size_t offset;
};
unsigned char staging[65536]{};
bsx_live bridge{};

int evaluate(int (*update)(void*), void* user, bool trial, char slot, uint64_t generation) {
    auto& call = *static_cast<Call*>(user);
    std::memcpy(staging, call.model, call.bytes);
    bridge = {};
    bridge.slot = slot;
    bridge.generation = generation;
    if (!trial) {
        bridge.inbox = pending;
        bridge.unavailable = unavailable;
    }
    std::memcpy(staging + call.offset, &bridge, sizeof(bridge));
    if (update(staging) != 1) return 0;
    std::memcpy(&bridge, staging + call.offset, sizeof(bridge));
    if ((bridge.listen & ~allowed) || !valid(bridge.panel)) {
        api->log(api->self, BSX_LOG_WARN, "Invalid reload panel or unsupported event mask");
        return 0;
    }
    std::memcpy(call.model, staging, call.bytes);
    return 1;
}
} // namespace

bsx_result bsx_reload_live_subscribe_v1(const bsx_interface* bsx, bsx_event_fn fn, void* user,
                                        const char* name, uint32_t events, uint32_t revision,
                                        uint32_t bytes, uint32_t alignment) {
    if (api) return BSX_E_BUSY;
    if (!bsx || bsx->struct_size < sizeof(*bsx) || !bsx->get_service || !bsx->unsubscribe ||
        !name || !*name || std::strlen(name) >= sizeof(owner) ||
        (events & ~(BSX_LIVE_HIT | BSX_LIVE_DEATH | BSX_LIVE_REVIVE | BSX_LIVE_KEY))) return BSX_E_ARGS;
    api = bsx;
    allowed = events;
    bsx_live_copy(owner, name);
    auto result = bsx_reload_subscribe_v1(bsx, fn, user, revision, bytes, alignment);
    if (result != BSX_OK) api = nullptr;
    return result;
}

int bsx_reload_live_update_v1(void* data, uint32_t revision, uint32_t bytes,
                               uint32_t alignment, size_t offset) {
    if (!api || !data || offset > bytes || sizeof(bridge) > bytes - offset ||
        !bsx_reload_detail::ready(revision, bytes, alignment)) return 0;
    Call call{data, bytes, offset};
    const int ok = bsx_reload_detail::run(&call, revision, bytes, alignment, evaluate);
    const auto state = bsx_reload_status();
    // Inputs belong to this FRAME. A rejected trial offered them exactly
    // once to the previous implementation. Never replay them on a new one.
    pending = {};
    if (ok) {
        reconcile(bridge.listen, state.generation);
    } else if (!state.generation) {
        if (state.busy && !panel) return 0;
        bridge = {};
        bsx_live_begin(&bridge, owner, 0);
        bsx_live_status(&bridge);
        bsx_live_button(&bridge, BSX_LIVE_SWAP, "Retry DLL A");
    } else {
        return 0;
    }

    static bool waiting = false;
    if (!present(bridge.panel, state)) {
        if (!waiting) api->log(api->self, BSX_LOG_WARN, "Waiting for BSX.Overlay.UI/1 or a free panel");
        waiting = true;
        if (!remove_panel()) visible.count = 0;
    } else if (waiting) {
        api->log(api->self, BSX_LOG_INFO, "Reload panel available");
        waiting = false;
    }
    return ok;
}
