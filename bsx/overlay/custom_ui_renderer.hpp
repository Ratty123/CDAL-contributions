// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "custom_ui_schema.hpp"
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

struct CustomUiRenderEnv {
    float viewport_w = 1920.0f;
    float viewport_h = 1080.0f;
    float ui_scale = 1.0f;
    float dt = 1.0f / 60.0f;
    bool interactive_allowed = true;
    ImFont* (*resolve_font)(void* user, const char* font_key) = nullptr;
    CustomUiTextureRef (*resolve_texture)(void* user, const char* resolved_utf8_path) = nullptr;
    void* user = nullptr;
};

// Decode PNG/BMP/JPG into RGBA8 pixels via Windows Imaging Component (COM/ole32 only,
// zero windowscodecs.lib static import). Enforces max dimension BSX_CUSTOM_UI_MAX_TEXTURE_DIM.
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
    void reset_runtime_state() noexcept;
    bool is_capturing_hotkey() const noexcept { return !capturing_hotkey_key_.empty(); }

private:
    struct RenderCtx;
    void render_surface(RenderCtx& rctx, const CustomUiRenderDoc& rdoc, const UiSurface& surf);
    void render_node(RenderCtx& rctx, const UiNode& node, const UiTheme& inherited_theme,
                     bool parent_disabled, float avail_w);

    float step_anim(const std::string& key, float target, float speed, float dt);

    std::unordered_map<std::string, float> surface_enter_t_;
    std::unordered_map<std::string, bool> surface_was_visible_;
    std::unordered_map<std::string, float> anim_t_;
    std::unordered_map<std::string, int> active_tabs_;
    std::unordered_map<std::string, bool> section_open_;
    std::unordered_map<std::string, float> card_heights_;
    std::unordered_map<std::string, std::string> input_buffers_;
    std::unordered_map<std::string, std::string> input_synced_;
    std::string capturing_hotkey_key_;
    bool dragging_surface_ = false;
    std::string dragging_surface_key_;
    ImVec2 drag_start_mouse_{0.0f, 0.0f};
    ImVec2 drag_start_offset_{0.0f, 0.0f};
};

} // namespace bsx::overlay
