// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "overlay.hpp"
#include "bidi_arabic.hpp"
#include "theme.hpp"
#include "player_controls.hpp"

namespace bsx::overlay {

// Hold the selected skin across Begin and the header, even if a reload arrives.
// Keeping the stable ImGui suffix preserves the user's position and active tab.
class HubChrome {
    std::shared_ptr<const UiSkin> skin_;
public:
    explicit HubChrome(App& host) {
        if (host.active_tab == 1 && !host.config.show_dev_tabs && !host.selected_mod_owner.empty()) {
            skin_ = host.ui_skins.find(host.selected_mod_owner);
            if (skin_ && !skin_->enabled) skin_.reset();
        }
    }

    // Offer a per-mod initial position without constraining a subsequent
    // player drag. Restore the player's saved hub on leaving a placed page.
    bool position(App& host, float vw, float vh, float scale, bool reset = false) const {
        const auto* w = skin_ ? &skin_->window : nullptr;
        const bool placed = w && w->mode != UiSkinWindowMode::Solo && w->place_hub.value_or(false);
        auto geom = clamp_window_geometry(host.window_geometry, vw, vh, scale);
        auto& last = host.placed_hub;
        bool apply = reset || last.valid;
        if (placed) {
            const float factor = w->placement_factor(scale, true);
            if (w->w && *w->w > 0) geom.w = *w->w * factor;
            if (w->h && *w->h > 0) geom.h = *w->h * factor;
            if (w->x && *w->x >= 0) geom.x = *w->x * factor;
            if (w->y && *w->y >= 0) geom.y = *w->y * factor;
            geom.valid = true;
            geom = clamp_window_geometry(geom, vw, vh, scale);
            apply = reset || !last.valid || host.placed_hub_owner != skin_->owner ||
                    last.x != geom.x || last.y != geom.y || last.w != geom.w || last.h != geom.h;
            last = geom;
            host.placed_hub_owner = skin_->owner;
        } else {
            last = {};
            host.placed_hub_owner.clear();
        }
        if (reset) geom = default_window_geometry(vw, vh, scale);
        const ImGuiCond cond = apply ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
        ImGui::SetNextWindowPos({geom.x, geom.y}, cond);
        ImGui::SetNextWindowSize({geom.w, geom.h}, cond);
        return placed;
    }
    bool begin(App& host, bool* open, ImGuiWindowFlags flags) const {
        const auto title = skin_ && !skin_->window.hub_title.empty()
            ? skin_->window.hub_title : std::string(tr(host.locale.display_index, StrId::WindowTitle));
        const auto raw = title + "###BSX status";
        const auto label = shape_imgui_label(raw.c_str());
        if (skin_ && !skin_->window.show_hub_title.value_or(true)) {
            flags |= ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse;
            ImGui::SetNextWindowCollapsed(false, ImGuiCond_Always);
        }
        return ImGui::Begin(label.c_str(), open, flags | ImGuiWindowFlags_NoCollapse);
    }

    void header(App& host, float scale) const {
        if (!skin_ || !skin_->window.show_brand.value_or(false)) return;
        const auto text = shape_imgui_text(skin_ ? skin_->window.wordmark.c_str() : "");
        draw_cdal_brand_header(scale, host.config.show_dev_tabs ? host.model.versions.c_str() : nullptr, text.c_str());
    }
};
} // namespace bsx::overlay
