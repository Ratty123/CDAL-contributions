// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "custom_ui_schema.hpp"
#include "ui_skin.hpp"
#include <imgui.h>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace bsx::overlay {

struct CustomUiTextureRef {
    ImTextureID id = 0;
    float width = 0.0f;
    float height = 0.0f;
};

// Offscreen inspection observes the same clipped rectangles submitted for drawing.
// Production environments leave this null, including during DevBridge previews.
using InspectRect = void (*)(const char* kind, const char* parent, const char* id, ImVec2 min, ImVec2 max);
struct CustomUiRenderEnv;
// In the isolated preview, a preset may supply the local effect of a Lua
// button callback. This hook is never installed by a production backend.
using SimulateAction = void (*)(const CustomUiRenderEnv&, const char* owner, const UiSurface&, const UiNode&);
struct CustomUiRenderEnv {
    float viewport_w = 1920.0f;
    float viewport_h = 1080.0f;
    float ui_scale = 1.0f;
    float dt = 1.0f / 60.0f;
    bool interactive_allowed = true;
    ImFont* (*resolve_font)(void* user, const char* font_key) = nullptr;
    CustomUiTextureRef (*resolve_texture)(void* user, const char* resolved_utf8_path) = nullptr;
    bool (*read_bound_widget)(void* user, const char* default_owner, const char* spec,
                              BoundWidgetSnapshot& out) = nullptr;
    bool (*write_bound_widget)(void* user, const char* default_owner, const char* spec,
                               const BoundWidgetWrite& write) = nullptr;
    void* user = nullptr;
    InspectRect inspect = nullptr;
    SimulateAction simulate_action = nullptr;
    const std::filesystem::path* skins_dir = nullptr;
};

struct SkinRenderEnv {
    std::filesystem::path skins_dir;
    float ui_scale = 1.0f;
    bool menu_open = false;
    ImFont* (*resolve_font)(void* user, const char* font_key) = nullptr;
    CustomUiTextureRef (*resolve_texture)(void* user, const char* resolved_utf8_path) = nullptr;
    void* user = nullptr;
    InspectRect inspect = nullptr;
    SimulateAction simulate_action = nullptr;
};

// Draws a GPU texture into [p0, p1] using Stretch, Cover, Contain, or Tile fit modes.
void draw_fitted_image(ImDrawList* dl,
                       const CustomUiTextureRef& tex,
                       ImVec2 p0, ImVec2 p1,
                       UiImageFit fit,
                       uint32_t tint_col,
                       float rounding = 0.0f);

// Draws a skin's window.bg_image and/or window.nine_slice inside [p0, p1].
void draw_skin_backdrop(ImDrawList* dl,
                        const UiSkin& skin,
                        const SkinRenderEnv& env,
                        ImVec2 p0, ImVec2 p1,
                        float rounding = 0.0f);

// Draws a skin's window.header_image banner at the current ImGui cursor. Returns true if drawn.
bool draw_skin_header_image(const UiSkin& skin,
                            const SkinRenderEnv& env,
                            float avail_w);

// Draws a skin's decorations for `layer` anchored inside [bounds_min, bounds_max].
void draw_skin_decorations(ImDrawList* dl,
                           const UiSkin& skin,
                           UiSkinDecoLayer layer,
                           const SkinRenderEnv& env,
                           ImVec2 bounds_min, ImVec2 bounds_max);

// Draws HUD-layer decorations for all enabled skins in `store` across [0, viewport_w] x [0, viewport_h].
void draw_all_skin_hud_decorations(ImDrawList* dl,
                                   const UiSkinStore& store,
                                   const SkinRenderEnv& env,
                                   float viewport_w, float viewport_h);

// Decode PNG/BMP/JPG/WEBP into RGBA8 pixels via Windows Imaging Component (COM/ole32 only,
// zero windowscodecs.lib static import). Enforces max dimension BSX_CUSTOM_UI_MAX_TEXTURE_DIM,
// max file size kMaxAssetFileBytes (8 MiB), and rejects symlinks/reparse points.
bool decode_image_rgba_wic(const std::filesystem::path& file_path,
                           uint32_t& out_width,
                           uint32_t& out_height,
                           std::vector<uint8_t>& out_rgba,
                           std::string* out_err = nullptr);

// Helper that resolves a built-in draw font slot index (0..BSX_LUA_FONT_COUNT-1) from a
// theme font name ("sans", "bold", "mono", "serif", "fantasy", "cinematic", etc.).
// Returns -1 if not a built-in font name.
int builtin_custom_font_slot(std::string_view name) noexcept;

// Stateful GPU vector renderer (ImGui + ImDrawList) for "bsx.ui/1" documents.
// Runs identically inside DetachedRenderer (D3D11), DX12 Renderer, and headless ImGui tests.
class CustomUiRenderer {
public:
    void render(CustomUiStore& store, const CustomUiRenderEnv& env);
    void draw_all(CustomUiStore& store, const CustomUiRenderEnv& env) { render(store, env); }
    void render_page(CustomUiStore& store, const CustomUiRenderEnv& env);
    void reset_runtime_state() noexcept;
    bool is_capturing_hotkey() const noexcept { return !capturing_hotkey_key_.empty(); }

private:
    struct RenderCtx;
    void render_surface(RenderCtx& rctx, const CustomUiRenderDoc& rdoc, const UiSurface& surf);
    void render_layers(RenderCtx& rctx, const UiTheme& theme, float content_w);
    void render_node(RenderCtx& rctx, const UiNode& node, const UiTheme& inherited_theme,
                     bool parent_disabled, float avail_w, bool fit_cell = false);

    float step_anim(const std::string& key, float target, float speed, float dt);

    std::unordered_map<std::string, float> surface_enter_t_;
    std::unordered_map<std::string, bool> surface_was_visible_;
    std::unordered_map<std::string, float> anim_t_;
    std::unordered_map<std::string, int> active_tabs_;
    std::unordered_map<std::string, bool> section_open_;
    std::unordered_map<std::string, std::string> input_buffers_;
    std::unordered_map<std::string, std::string> input_synced_;
    std::unordered_map<std::string, std::string> listbox_filters_;
    std::unordered_map<std::string, int> listbox_cat_idx_;
    std::string capturing_hotkey_key_;
    bool dragging_surface_ = false;
    std::string dragging_surface_key_;
    ImVec2 drag_start_mouse_{0.0f, 0.0f};
    ImVec2 drag_start_offset_{0.0f, 0.0f};
};

} // namespace bsx::overlay
