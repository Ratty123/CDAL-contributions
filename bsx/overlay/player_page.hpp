// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "custom_ui_renderer.hpp"
#include "overlay.hpp"

namespace bsx::overlay {

// A player's skin is presentation only. Route gestures exclusively to compatible,
// already published widgets of the selected mod. Never execute script callbacks here.
struct PlayerPageHost {
    CustomUiRenderer renderer;
    const SkinRenderEnv* skin = nullptr;
    void (*inspect_store)(CustomUiStore&) = nullptr;

    void attach(WidgetsV1& ui, const SkinRenderEnv& assets) {
        skin = &assets;
        ui.page_context = this;
        ui.draw_page = [](void* ctx, App& host_app, PlayerPage& page, bool paused) {
            auto& host = *static_cast<PlayerPageHost*>(ctx);
            CustomUiRenderEnv env{};
            env.ui_scale = host.skin->ui_scale;
            env.interactive_allowed = !paused;
            env.inspect = host.skin->inspect;
            env.simulate_action = host.skin->simulate_action;
            env.skins_dir = &host.skin->skins_dir;
            // Rendering and image resolution share the renderer's texture cache.
            struct Context { App* host_app; const SkinRenderEnv* assets; };
            Context context{&host_app, host.skin};
            env.user = &context;
            env.resolve_font = [](void* p, const char* key) -> ImFont* {
                if (!key || (std::string_view(key) != "#readout" && builtin_custom_font_slot(key) < 0))
                    return nullptr; // player pages use only the shared, built-in faces
                const auto* a = static_cast<Context*>(p)->assets;
                return a->resolve_font ? a->resolve_font(a->user,key) : nullptr;
            };
            env.resolve_texture = [](void* p, const char* path) {
                const auto* a = static_cast<Context*>(p)->assets;
                return a->resolve_texture ? a->resolve_texture(a->user, path) : CustomUiTextureRef{};
            };
            env.read_bound_widget = [](void* p, const char* owner, const char* key, BoundWidgetSnapshot& out) {
                return read(static_cast<Context*>(p)->host_app, owner, key, out);
            };
            env.write_bound_widget = [](void* p, const char* owner, const char* key, const BoundWidgetWrite& w) {
                return write(static_cast<Context*>(p)->host_app, owner, key, w);
            };
            host.renderer.render_page(page.store, env);
            if (host.inspect_store) host.inspect_store(page.store);
        };
    }

    static bool read(App* host_app, const char* owner, const char* key, BoundWidgetSnapshot& out) {
        return read_app_bound_widget(*host_app, owner, key, out) && out.owner == owner;
    }
    static bool write(App* host_app, const char* owner, const char* key, const BoundWidgetWrite& w) {
        BoundWidgetSnapshot control;
        if (!read(host_app, owner, key, control)) return false;
        using Field = BoundWidgetWrite::Field;
        const auto k = control.kind;
        const bool compatible =
            (w.field == Field::Action && (k == BSX_LUA_UI_BUTTON || k == BSX_LUA_UI_CHECKBOX)) ||
            (w.field == Field::Float && (k == BSX_LUA_UI_SLIDER || k == BSX_LUA_UI_DRAG_FLOAT)) ||
            (w.field == Field::Bool && k == BSX_LUA_UI_CHECKBOX) ||
            (w.field == Field::Int && (k == BSX_LUA_UI_COMBO || k == BSX_LUA_UI_LISTBOX)) ||
            (w.field == Field::Text && (k == BSX_LUA_UI_INPUT_TEXT || k == BSX_LUA_UI_HOTKEY)) ||
            (w.field == Field::Color && k == BSX_LUA_UI_COLOR_PICKER);
        return compatible && write_app_bound_widget(*host_app, owner, key, w);
    }
};

} // namespace bsx::overlay
