// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "custom_ui_renderer.hpp"
#include "bidi_arabic.hpp"
#include "hotkey_capture.hpp"
#include <bsx/lua_service.h>
#include <Windows.h>
#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace bsx::overlay {

namespace {

using Microsoft::WRL::ComPtr;

constexpr float kPi = 3.14159265358979323846f;

// Define WIC GUIDs locally so BSX.Overlay never links windowscodecs.lib.
const GUID kClsidWicImagingFactory = {
    0xcacaf262, 0x9370, 0x4615, {0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a}
};
const GUID kGuidWicPixelFormat32bppRGBA = {
    0xf5c7ad2d, 0x6a8d, 0x43dd, {0xa7, 0xa8, 0xa2, 0x99, 0x35, 0x26, 0x1a, 0xe9}
};

std::string to_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : static_cast<char>(c));
    }
    return out;
}

std::string shape_str(const char* s) {
    const auto shaped = shape_imgui_text(s);
    return std::string(shaped.c_str());
}

float ease_out_cubic(float t) noexcept {
    const float c = std::clamp(t, 0.0f, 1.0f);
    const float inv = 1.0f - c;
    return 1.0f - inv * inv * inv;
}

UiColor lerp_color(const UiColor& a, const UiColor& b, float t) noexcept {
    const float k = std::clamp(t, 0.0f, 1.0f);
    return UiColor::rgba(
        a.r + (b.r - a.r) * k,
        a.g + (b.g - a.g) * k,
        a.b + (b.b - a.b) * k,
        a.a + (b.a - a.a) * k);
}

ImVec4 to_imvec4(const UiColor& c, float alpha_mul = 1.0f) noexcept {
    return ImVec4(std::clamp(c.r, 0.0f, 1.0f),
                  std::clamp(c.g, 0.0f, 1.0f),
                  std::clamp(c.b, 0.0f, 1.0f),
                  std::clamp(c.a * alpha_mul, 0.0f, 1.0f));
}

// Shade vertex colors along a linear gradient while preserving AA fringe alpha.
void shade_verts_linear_gradient(ImDrawList* dl, int vtx_start, int vtx_end,
                                 const ImVec2& p0, const ImVec2& p1,
                                 const UiColor& c0, const UiColor& c1,
                                 float alpha_mul) noexcept {
    if (!dl || vtx_end <= vtx_start) return;
    const float dx = p1.x - p0.x;
    const float dy = p1.y - p0.y;
    const float len_sq = dx * dx + dy * dy;
    if (len_sq < 1e-4f) return;
    const float inv_len_sq = 1.0f / len_sq;
    ImDrawVert* verts = dl->VtxBuffer.Data;
    for (int i = vtx_start; i < vtx_end; ++i) {
        const float px = verts[i].pos.x - p0.x;
        const float py = verts[i].pos.y - p0.y;
        const float t = std::clamp((px * dx + py * dy) * inv_len_sq, 0.0f, 1.0f);
        const UiColor g = lerp_color(c0, c1, t);
        const uint32_t orig_a = (verts[i].col >> 24) & 0xFFu;
        const float aa_factor = static_cast<float>(orig_a) / 255.0f;
        verts[i].col = g.to_u32(alpha_mul * aa_factor);
    }
}

void draw_gradient_rect_filled(ImDrawList* dl, const ImVec2& p0, const ImVec2& p1,
                               const UiColor& c0, const UiColor& c1,
                               float radius, bool horizontal, float alpha_mul) noexcept {
    if (!dl) return;
    const int vtx_start = dl->VtxBuffer.Size;
    dl->AddRectFilled(p0, p1, IM_COL32(255, 255, 255, 255), radius);
    const int vtx_end = dl->VtxBuffer.Size;
    const ImVec2 g1 = horizontal ? ImVec2(p1.x, p0.y) : ImVec2(p0.x, p1.y);
    shade_verts_linear_gradient(dl, vtx_start, vtx_end, p0, g1, c0, c1, alpha_mul);
}

void draw_soft_shadow(ImDrawList* dl, const ImVec2& p0, const ImVec2& p1,
                      float radius, float shadow_size, float shadow_alpha,
                      float alpha_mul) noexcept {
    if (!dl || shadow_size <= 0.5f || shadow_alpha <= 0.005f || alpha_mul <= 0.005f) return;
    constexpr int kRings = 5;
    for (int i = kRings; i >= 1; --i) {
        const float frac = static_cast<float>(i) / static_cast<float>(kRings);
        const float expand = shadow_size * frac;
        const float falloff = (1.0f - frac * 0.82f);
        const float ring_a = shadow_alpha * falloff * falloff * 0.36f * alpha_mul;
        if (ring_a <= 0.002f) continue;
        const uint32_t col = IM_COL32(0, 0, 0, static_cast<int>(std::clamp(ring_a, 0.0f, 1.0f) * 255.0f));
        dl->AddRectFilled(ImVec2(p0.x - expand, p0.y - expand * 0.65f + expand * 0.25f),
                          ImVec2(p1.x + expand, p1.y + expand * 1.15f),
                          col, radius + expand * 0.5f);
    }
}

void draw_nine_slice_image(ImDrawList* dl, ImTextureID tex, float tex_w, float tex_h,
                           const ImVec2& p0, const ImVec2& p1,
                           const UiNineSlice& ns, float alpha_mul) {
    if (!dl || !tex || tex_w <= 0.0f || tex_h <= 0.0f) return;
    const auto quads = compute_nine_slice_quads(p0.x, p0.y, p1.x, p1.y, tex_w, tex_h,
                                                ns.l, ns.t, ns.r, ns.b);
    const uint32_t tint = ns.tint.set ? ns.tint.to_u32(alpha_mul)
                                      : UiColor::rgba(1.0f, 1.0f, 1.0f, 1.0f).to_u32(alpha_mul);
    for (const auto& q : quads) {
        dl->AddImage(tex, ImVec2(q.x0, q.y0), ImVec2(q.x1, q.y1),
                     ImVec2(q.u0, q.v0), ImVec2(q.u1, q.v1), tint);
    }
}

void draw_annular_sector(ImDrawList* dl, const ImVec2& center,
                         float inner_r, float outer_r,
                         float a0_rad, float a1_rad,
                         uint32_t fill_col, uint32_t border_col, float border_w) noexcept {
    if (!dl || outer_r <= inner_r || a1_rad <= a0_rad) return;
    constexpr int kSteps = 18;
    const float da = (a1_rad - a0_rad) / static_cast<float>(kSteps);
    for (int i = 0; i < kSteps; ++i) {
        const float t0 = a0_rad + da * static_cast<float>(i);
        const float t1 = t0 + da;
        const float c0 = std::cos(t0), s0 = std::sin(t0);
        const float c1 = std::cos(t1), s1 = std::sin(t1);
        const ImVec2 pi0(center.x + c0 * inner_r, center.y + s0 * inner_r);
        const ImVec2 po0(center.x + c0 * outer_r, center.y + s0 * outer_r);
        const ImVec2 po1(center.x + c1 * outer_r, center.y + s1 * outer_r);
        const ImVec2 pi1(center.x + c1 * inner_r, center.y + s1 * inner_r);
        dl->AddQuadFilled(pi0, po0, po1, pi1, fill_col);
    }
    if (border_w > 0.1f && (border_col >> 24) != 0u) {
        dl->PathClear();
        dl->PathArcTo(center, outer_r, a0_rad, a1_rad, kSteps);
        dl->PathStroke(border_col, 0, border_w);
    }
}

void draw_gradient_arc(ImDrawList* dl, const ImVec2& center, float radius,
                       float start_rad, float end_rad, float thickness,
                       const UiColor& c0, const UiColor& c1, float alpha_mul) noexcept {
    if (!dl || radius <= 1.0f || std::fabs(end_rad - start_rad) < 1e-4f) return;
    constexpr int kSegs = 28;
    const float sweep = end_rad - start_rad;
    for (int i = 0; i < kSegs; ++i) {
        const float f0 = static_cast<float>(i) / static_cast<float>(kSegs);
        const float f1 = static_cast<float>(i + 1) / static_cast<float>(kSegs);
        const float a0 = start_rad + sweep * f0;
        const float a1 = start_rad + sweep * f1;
        const UiColor col = lerp_color(c0, c1, (f0 + f1) * 0.5f);
        dl->PathClear();
        dl->PathArcTo(center, radius, a0, a1, 3);
        dl->PathStroke(col.to_u32(alpha_mul), 0, thickness);
    }
}

std::string format_number_safe(std::string_view fmt, float value) {
    char buf[64]{};
    // Allow only safe numeric printf-style formats (no %s/%n/%p injection).
    if (!fmt.empty() && fmt.size() < 24 && fmt.find('%') != std::string_view::npos) {
        size_t percent_count = 0;
        bool valid_spec = true;
        bool saw_float_spec = false;
        for (size_t i = 0; i < fmt.size(); ++i) {
            if (fmt[i] != '%') continue;
            if (i + 1 < fmt.size() && fmt[i + 1] == '%') { ++i; continue; }
            ++percent_count;
            ++i;
            while (i < fmt.size() && (fmt[i] == '+' || fmt[i] == '-' || fmt[i] == ' ' || fmt[i] == '0')) ++i;
            while (i < fmt.size() && fmt[i] >= '0' && fmt[i] <= '9') ++i;
            if (i < fmt.size() && fmt[i] == '.') {
                ++i;
                while (i < fmt.size() && fmt[i] >= '0' && fmt[i] <= '9') ++i;
            }
            if (i < fmt.size() && (fmt[i] == 'f' || fmt[i] == 'g' || fmt[i] == 'F' || fmt[i] == 'G')) {
                saw_float_spec = true;
            } else {
                valid_spec = false;
                break;
            }
        }
        if (valid_spec && percent_count == 1 && saw_float_spec) {
            const std::string safe_fmt(fmt);
            std::snprintf(buf, sizeof buf, safe_fmt.c_str(), static_cast<double>(value));
            return buf;
        }
    }
    std::snprintf(buf, sizeof buf, "%.2f", static_cast<double>(value));
    return buf;
}

std::string color_to_hex_rgba(const float col[4]) {
    auto b = [](float f) -> unsigned {
        return static_cast<unsigned>(std::lround(std::clamp(f, 0.0f, 1.0f) * 255.0f));
    };
    char buf[16]{};
    std::snprintf(buf, sizeof buf, "#%02X%02X%02X%02X", b(col[0]), b(col[1]), b(col[2]), b(col[3]));
    return buf;
}

} // namespace

int builtin_custom_font_slot(std::string_view name) noexcept {
    const std::string low = to_lower_ascii(name);
    if (low.empty() || low == "default") return BSX_LUA_FONT_DEFAULT;
    if (low == "sans") return BSX_LUA_FONT_SANS;
    if (low == "bold") return BSX_LUA_FONT_BOLD;
    if (low == "impact") return BSX_LUA_FONT_IMPACT;
    if (low == "serif") return BSX_LUA_FONT_SERIF;
    if (low == "mono" || low == "monospace") return BSX_LUA_FONT_MONO;
    if (low == "condensed") return BSX_LUA_FONT_CONDENSED;
    if (low == "black") return BSX_LUA_FONT_BLACK;
    if (low == "fantasy") return BSX_LUA_FONT_FANTASY;
    if (low == "cinematic") return BSX_LUA_FONT_CINEMATIC;
    if (low == "gothic") return BSX_LUA_FONT_GOTHIC;
    if (low == "tactical") return BSX_LUA_FONT_TACTICAL;
    if (low == "display") return BSX_LUA_FONT_DISPLAY;
    if (low == "medieval") return BSX_LUA_FONT_MEDIEVAL;
    if (low == "wide") return BSX_LUA_FONT_WIDE;
    if (low == "clean") return BSX_LUA_FONT_CLEAN;
    if (low == "custom") return BSX_LUA_FONT_CUSTOM;
    return -1;
}

bool decode_image_rgba_wic(const std::filesystem::path& file_path,
                           uint32_t& out_width,
                           uint32_t& out_height,
                           std::vector<uint8_t>& out_rgba,
                           std::string* out_err) {
    out_width = 0;
    out_height = 0;
    out_rgba.clear();
    if (file_path.empty()) {
        if (out_err) *out_err = "empty image path";
        return false;
    }

    const HRESULT com_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool did_init = SUCCEEDED(com_hr);
    if (FAILED(com_hr) && com_hr != RPC_E_CHANGED_MODE) {
        if (out_err) *out_err = "COM initialization failed";
        return false;
    }
    struct ComGuard {
        bool active = false;
        ~ComGuard() { if (active) CoUninitialize(); }
    } com_guard{did_init};

    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = CoCreateInstance(kClsidWicImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  __uuidof(IWICImagingFactory),
                                  reinterpret_cast<void**>(factory.GetAddressOf()));
    if (FAILED(hr) || !factory) {
        if (out_err) *out_err = "WIC imaging factory unavailable";
        return false;
    }

    ComPtr<IWICBitmapDecoder> decoder;
    hr = factory->CreateDecoderFromFilename(file_path.c_str(), nullptr, GENERIC_READ,
                                            WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr) || !decoder) {
        if (out_err) *out_err = "failed to decode image file";
        return false;
    }

    ComPtr<IWICBitmapFrameDecode> frame;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr) || !frame) {
        if (out_err) *out_err = "failed to read image frame";
        return false;
    }

    UINT w = 0, h = 0;
    hr = frame->GetSize(&w, &h);
    if (FAILED(hr) || w == 0 || h == 0 ||
        w > BSX_CUSTOM_UI_MAX_TEXTURE_DIM || h > BSX_CUSTOM_UI_MAX_TEXTURE_DIM) {
        if (out_err) *out_err = "image dimensions out of bounds (max 2048x2048)";
        return false;
    }

    ComPtr<IWICFormatConverter> conv;
    hr = factory->CreateFormatConverter(&conv);
    if (FAILED(hr) || !conv) {
        if (out_err) *out_err = "failed to create WIC format converter";
        return false;
    }

    hr = conv->Initialize(frame.Get(), kGuidWicPixelFormat32bppRGBA,
                          WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) {
        if (out_err) *out_err = "failed to convert image to 32bpp RGBA";
        return false;
    }

    const UINT stride = w * 4u;
    const size_t total = static_cast<size_t>(stride) * static_cast<size_t>(h);
    out_rgba.resize(total);
    hr = conv->CopyPixels(nullptr, stride, static_cast<UINT>(total), out_rgba.data());
    if (FAILED(hr)) {
        out_rgba.clear();
        if (out_err) *out_err = "failed to copy RGBA image pixels";
        return false;
    }
    out_width = static_cast<uint32_t>(w);
    out_height = static_cast<uint32_t>(h);
    return true;
}

struct CustomUiRenderer::RenderCtx {
    CustomUiStore& store;
    const CustomUiRenderEnv& env;
    const CustomUiRenderDoc* rdoc = nullptr;
    const UiSurface* surface = nullptr;
    float alpha = 1.0f;
    float scale = 1.0f;
    bool surface_interactive = true;

    CustomUiTextureRef resolve_asset_texture(const std::string& rel_path) const {
        if (!env.resolve_texture || !rdoc || !rdoc->doc || rel_path.empty()) return {};
        if (rdoc->doc->asset_root.empty()) return {};
        std::filesystem::path resolved;
        if (!resolve_confined_asset_path(rdoc->doc->asset_root, rel_path, AssetKind::Image, resolved)) {
            return {};
        }
        const std::string u8 = resolved.u8string();
        return env.resolve_texture(env.user, u8.c_str());
    }

    ImFont* resolve_theme_font(const std::string& font_name) const {
        if (!env.resolve_font || !rdoc || !rdoc->doc || font_name.empty()) return nullptr;
        const std::string doc_key = rdoc->doc->owner + "/" + rdoc->doc->doc_id + ":" + font_name;
        if (ImFont* f = env.resolve_font(env.user, doc_key.c_str())) return f;
        return env.resolve_font(env.user, font_name.c_str());
    }

    std::string node_key(const std::string& nid) const {
        return rdoc->doc->owner + "|" + rdoc->doc->doc_id + "|" + surface->id + "|" + nid;
    }
};

void CustomUiRenderer::reset_runtime_state() noexcept {
    surface_enter_t_.clear();
    surface_was_visible_.clear();
    anim_t_.clear();
    active_tabs_.clear();
    section_open_.clear();
    card_heights_.clear();
    input_buffers_.clear();
    input_synced_.clear();
    capturing_hotkey_key_.clear();
    dragging_surface_ = false;
    dragging_surface_key_.clear();
}

float CustomUiRenderer::step_anim(const std::string& key, float target, float speed, float dt) {
    auto it = anim_t_.find(key);
    if (it == anim_t_.end()) {
        anim_t_[key] = target;
        return target;
    }
    const float k = 1.0f - std::exp(-speed * std::clamp(dt, 0.001f, 0.1f));
    it->second += (target - it->second) * k;
    if (std::fabs(it->second - target) < 0.002f) it->second = target;
    return it->second;
}

void CustomUiRenderer::render(CustomUiStore& store, const CustomUiRenderEnv& env) {
    const auto docs = store.snapshot_for_render();
    if (docs.empty()) {
        capturing_hotkey_key_.clear();
        return;
    }
    const float safe_scale = (std::isfinite(env.ui_scale) && env.ui_scale > 0.1f) ? env.ui_scale : 1.0f;
    RenderCtx rctx{store, env, nullptr, nullptr, 1.0f, safe_scale, true};

    for (const auto& rdoc : docs) {
        if (!rdoc.doc) continue;
        rctx.rdoc = &rdoc;
        for (const auto& surf : rdoc.doc->surfaces) {
            const std::string skey = rdoc.doc->owner + "|" + rdoc.doc->doc_id + "|" + surf.id;
            const auto vit = rdoc.surface_visible.find(surf.id);
            const bool explicit_vis = vit != rdoc.surface_visible.end() ? vit->second : surf.default_visible;
            const bool cond_vis = eval_ui_condition(surf.visible_when, rdoc.state, true);
            const bool vis_now = explicit_vis && cond_vis;
            if (!vis_now) {
                surface_was_visible_[skey] = false;
                surface_enter_t_[skey] = 0.0f;
                continue;
            }
            const bool was_vis = surface_was_visible_[skey];
            if (!was_vis) {
                surface_was_visible_[skey] = true;
                surface_enter_t_[skey] = (surf.animation.enter == UiEnterAnim::None ||
                                          surf.animation.duration_ms <= 1.0f) ? 1.0f : 0.0f;
            }
            rctx.surface = &surf;
            render_surface(rctx, rdoc, surf);
        }
    }
}

void CustomUiRenderer::render_surface(RenderCtx& rctx, const CustomUiRenderDoc& rdoc, const UiSurface& surf) {
    const std::string skey = rdoc.doc->owner + "|" + rdoc.doc->doc_id + "|" + surf.id;
    const float dur_sec = (std::max)(0.001f, surf.animation.duration_ms / 1000.0f);
    float& raw_t = surface_enter_t_[skey];
    if (raw_t < 1.0f) {
        raw_t = (std::min)(1.0f, raw_t + std::clamp(rctx.env.dt, 0.001f, 0.1f) / dur_sec);
    }
    const float eased = ease_out_cubic(raw_t);
    const UiTheme theme = merge_ui_style(rdoc.doc->theme, surf.style);
    const float opacity = surf.style.opacity.value_or(1.0f);
    const float anim_alpha = (surf.animation.enter == UiEnterAnim::None) ? 1.0f : eased;
    rctx.alpha = std::clamp(opacity * anim_alpha, 0.0f, 1.0f);
    rctx.surface_interactive = surf.interactive && rctx.env.interactive_allowed;

    const float base_w = surf.has_w ? surf.w : (surf.kind == UiSurfaceKind::Radial ? 320.0f : 360.0f);
    const float base_h = surf.has_h ? surf.h : (surf.kind == UiSurfaceKind::Radial ? 320.0f : 0.0f);
    UiRect rect = compute_anchor_rect(surf.anchor, surf.x, surf.y,
                                      surf.has_x_pct, surf.x_pct,
                                      surf.has_y_pct, surf.y_pct,
                                      base_w, base_h,
                                      rctx.env.viewport_w, rctx.env.viewport_h, rctx.scale);

    float drag_dx = 0.0f, drag_dy = 0.0f;
    if (const auto dit = rdoc.surface_drag_offsets.find(surf.id); dit != rdoc.surface_drag_offsets.end()) {
        drag_dx = dit->second.first;
        drag_dy = dit->second.second;
    }

    float anim_dx = 0.0f;
    float anim_scale = 1.0f;
    if (surf.animation.enter == UiEnterAnim::SlideRight) {
        anim_dx = (1.0f - eased) * 48.0f * rctx.scale;
    } else if (surf.animation.enter == UiEnterAnim::SlideLeft) {
        anim_dx = -(1.0f - eased) * 48.0f * rctx.scale;
    } else if (surf.animation.enter == UiEnterAnim::Scale) {
        anim_scale = 0.90f + 0.10f * eased;
    }

    const float pos_x = rect.x + drag_dx + anim_dx;
    const float pos_y = rect.y + drag_dy;
    const float win_w = rect.w * anim_scale;
    const float win_h = rect.h > 0.0f ? (rect.h * anim_scale) : 0.0f;

    ImGui::SetNextWindowPos(ImVec2(pos_x, pos_y), ImGuiCond_Always);
    if (win_h > 0.0f) {
        ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);
    } else {
        ImGui::SetNextWindowSizeConstraints(ImVec2(win_w, 40.0f * rctx.scale),
                                            ImVec2(win_w, rctx.env.viewport_h * 0.92f));
    }

    ImGuiWindowFlags wflags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                              ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;
    if (win_h <= 0.0f) wflags |= ImGuiWindowFlags_AlwaysAutoResize;
    if (!rctx.surface_interactive) {
        wflags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove;
    } else {
        wflags |= ImGuiWindowFlags_NoMove; // custom drag handled cleanly below
    }

    const float pad = theme.padding * rctx.scale;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(theme.spacing * rctx.scale, theme.spacing * rctx.scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(theme.text, rctx.alpha));

    ImFont* custom_font = rctx.resolve_theme_font(theme.font);
    if (custom_font) ImGui::PushFont(custom_font);

    const std::string win_id = "##bsx_cui_" + skey;
    if (ImGui::Begin(win_id.c_str(), nullptr, wflags)) {
        const ImVec2 wpos = ImGui::GetWindowPos();
        const ImVec2 wsz = ImGui::GetWindowSize();
        const ImVec2 p1(wpos.x + wsz.x, wpos.y + wsz.y);
        ImDrawList* dl = ImGui::GetWindowDrawList();

        // Radial surfaces render transparent canvas (the wheel itself is the visual).
        if (surf.kind != UiSurfaceKind::Radial) {
            const float rad = theme.radius * rctx.scale;
            draw_soft_shadow(dl, wpos, p1, rad, theme.shadow_size * rctx.scale, theme.shadow_alpha, rctx.alpha);
            const CustomUiTextureRef ns_tex = theme.nine_slice.active
                ? rctx.resolve_asset_texture(theme.nine_slice.image)
                : CustomUiTextureRef{};
            if (ns_tex.id != 0) {
                draw_nine_slice_image(dl, ns_tex.id, ns_tex.width, ns_tex.height,
                                      wpos, p1, theme.nine_slice, rctx.alpha);
            } else {
                const bool horiz = surf.style.bg_gradient_dir.value_or("vertical") == "horizontal";
                draw_gradient_rect_filled(dl, wpos, p1, theme.bg, theme.bg_gradient_end,
                                          rad, horiz, rctx.alpha);
                if (theme.border_width > 0.05f) {
                    dl->AddRect(wpos, p1, theme.border.to_u32(rctx.alpha), rad, 0,
                                theme.border_width * rctx.scale);
                }
            }
            // Subtle accent top highlight bar on windows and drawers.
            if (surf.show_title_bar && (surf.kind == UiSurfaceKind::Window || surf.kind == UiSurfaceKind::Drawer)) {
                const float bar_h = 2.5f * rctx.scale;
                draw_gradient_rect_filled(dl, ImVec2(wpos.x + rad * 0.5f, wpos.y),
                                          ImVec2(p1.x - rad * 0.5f, wpos.y + bar_h),
                                          theme.accent, theme.accent_secondary, bar_h * 0.5f, true, rctx.alpha);
            }
        }

        // Custom title bar + dragging + close button
        if (surf.show_title_bar) {
            const float tb_h = 26.0f * rctx.scale;
            const ImVec2 tb_p0 = ImGui::GetCursorScreenPos();
            const float tb_w = (std::max)(40.0f, ImGui::GetContentRegionAvail().x);
            const float close_sz = surf.closable ? (20.0f * rctx.scale) : 0.0f;
            const std::string title_shaped = shape_str(surf.title.c_str());

            dl->AddText(ImVec2(tb_p0.x, tb_p0.y + (tb_h - ImGui::GetTextLineHeight()) * 0.5f),
                        theme.text.to_u32(rctx.alpha), title_shaped.c_str());

            // Drag handle over title area
            if (rctx.surface_interactive && surf.draggable) {
                ImGui::SetCursorScreenPos(tb_p0);
                ImGui::InvisibleButton("##title_drag", ImVec2((std::max)(16.0f, tb_w - close_sz - 6.0f * rctx.scale), tb_h));
                if (ImGui::IsItemActivated()) {
                    dragging_surface_ = true;
                    dragging_surface_key_ = skey;
                    drag_start_mouse_ = ImGui::GetIO().MousePos;
                    drag_start_offset_ = ImVec2(drag_dx, drag_dy);
                }
                if (dragging_surface_ && dragging_surface_key_ == skey) {
                    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                        const ImVec2 m = ImGui::GetIO().MousePos;
                        const float ndx = drag_start_offset_.x + (m.x - drag_start_mouse_.x);
                        const float ndy = drag_start_offset_.y + (m.y - drag_start_mouse_.y);
                        rctx.store.set_surface_drag_offset(rdoc.doc->owner, rdoc.doc->doc_id, surf.id, ndx, ndy);
                    } else {
                        dragging_surface_ = false;
                        dragging_surface_key_.clear();
                    }
                }
            } else {
                ImGui::SetCursorScreenPos(tb_p0);
                ImGui::Dummy(ImVec2((std::max)(16.0f, tb_w - close_sz), tb_h));
            }

            if (surf.closable && rctx.surface_interactive) {
                const ImVec2 cb_p0(tb_p0.x + tb_w - close_sz, tb_p0.y + (tb_h - close_sz) * 0.5f);
                const ImVec2 cb_p1(cb_p0.x + close_sz, cb_p0.y + close_sz);
                ImGui::SetCursorScreenPos(cb_p0);
                const bool clicked = ImGui::InvisibleButton("##surface_close", ImVec2(close_sz, close_sz));
                const bool hov = ImGui::IsItemHovered();
                const float ht = step_anim(skey + ":close_hov", hov ? 1.0f : 0.0f, 14.0f, rctx.env.dt);
                if (ht > 0.01f) {
                    dl->AddRectFilled(cb_p0, cb_p1, theme.accent.to_u32(0.35f * ht * rctx.alpha), 4.0f * rctx.scale);
                }
                const float ins = 5.0f * rctx.scale;
                const uint32_t xcol = lerp_color(theme.text_muted, theme.text, ht).to_u32(rctx.alpha);
                dl->AddLine(ImVec2(cb_p0.x + ins, cb_p0.y + ins), ImVec2(cb_p1.x - ins, cb_p1.y - ins), xcol, 1.6f * rctx.scale);
                dl->AddLine(ImVec2(cb_p1.x - ins, cb_p0.y + ins), ImVec2(cb_p0.x + ins, cb_p1.y - ins), xcol, 1.6f * rctx.scale);
                if (clicked) {
                    rctx.store.set_surface_visible(rdoc.doc->owner.c_str(), rdoc.doc->doc_id.c_str(), surf.id.c_str(), false);
                    rctx.store.emit_event(rdoc.doc->owner, rdoc.doc->doc_id, surf.id, "", "close", "{\"reason\":\"button\"}");
                }
            }

            // Title separator rule
            const ImVec2 sep_p0(tb_p0.x, tb_p0.y + tb_h + 2.0f * rctx.scale);
            dl->AddLine(sep_p0, ImVec2(tb_p0.x + tb_w, sep_p0.y), theme.border.to_u32(0.6f * rctx.alpha), 1.0f);
            ImGui::SetCursorScreenPos(ImVec2(tb_p0.x, sep_p0.y + theme.spacing * rctx.scale));
        }

        // Render child tree
        const float content_w = (std::max)(40.0f, ImGui::GetContentRegionAvail().x);
        for (const auto& child : surf.children) {
            render_node(rctx, child, theme, false, content_w);
        }
    }
    ImGui::End();

    if (custom_font) ImGui::PopFont();
    ImGui::PopStyleColor(1);
    ImGui::PopStyleVar(3);
}

void CustomUiRenderer::render_node(RenderCtx& rctx, const UiNode& node,
                                   const UiTheme& inherited_theme,
                                   bool parent_disabled, float avail_w) {
    const auto& state = rctx.rdoc->state;
    if (!eval_ui_condition(node.visible_when, state, true)) return;
    const bool disabled = parent_disabled || !rctx.surface_interactive ||
                          eval_ui_condition(node.disabled_when, state, false);

    const UiTheme theme = merge_ui_style(inherited_theme, node.style);
    const float s = rctx.scale;
    const float node_alpha = std::clamp(rctx.alpha * node.style.opacity.value_or(1.0f) * (disabled ? 0.55f : 1.0f), 0.0f, 1.0f);
    const std::string nkey = rctx.node_key(node.id);
    const float target_w = node.has_w ? (node.w * s) : (node.style.width ? (*node.style.width * s) : avail_w);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImFont* node_font = nullptr;
    if (node.style.font && !node.style.font->empty()) {
        node_font = rctx.resolve_theme_font(*node.style.font);
    }
    if (node_font) ImGui::PushFont(node_font);
    ImGui::PushID(node.id.c_str());

    auto maybe_tooltip = [&]() {
        if (!node.tooltip.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::BeginTooltip();
            ImGui::TextUnformatted(shape_imgui_text(node.tooltip.c_str()).c_str());
            ImGui::EndTooltip();
        }
    };

    switch (node.kind) {
    case UiNodeKind::Column: {
        ImGui::BeginGroup();
        for (const auto& ch : node.children) {
            render_node(rctx, ch, theme, disabled, target_w);
        }
        ImGui::EndGroup();
        break;
    }

    case UiNodeKind::Row: {
        ImGui::BeginGroup();
        const size_t cnt = node.children.size();
        const float gap = theme.spacing * s;
        const float cell_w = cnt > 0
            ? (std::max)(24.0f, (target_w - gap * static_cast<float>(cnt > 1 ? cnt - 1 : 0)) / static_cast<float>(cnt))
            : target_w;
        for (size_t i = 0; i < cnt; ++i) {
            if (i > 0) ImGui::SameLine(0.0f, gap);
            ImGui::BeginGroup();
            const float cw = node.children[i].has_w ? (node.children[i].w * s) : cell_w;
            render_node(rctx, node.children[i], theme, disabled, cw);
            ImGui::EndGroup();
        }
        ImGui::EndGroup();
        break;
    }

    case UiNodeKind::Grid: {
        const int cols = std::clamp(node.columns, 1, 12);
        const std::string tid = "##grid_" + node.id;
        if (ImGui::BeginTable(tid.c_str(), cols,
                              ImGuiTableFlags_NoBordersInBody | ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoSavedSettings,
                              ImVec2(target_w, 0.0f))) {
            const float col_w = (std::max)(24.0f, target_w / static_cast<float>(cols) - theme.spacing * s);
            for (const auto& ch : node.children) {
                ImGui::TableNextColumn();
                render_node(rctx, ch, theme, disabled, col_w);
            }
            ImGui::EndTable();
        }
        break;
    }

    case UiNodeKind::Stack: {
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const float sh = node.has_h ? (node.h * s) : (node.style.height ? (*node.style.height * s) : 160.0f * s);
        ImGui::Dummy(ImVec2(target_w, sh));
        const ImVec2 after = ImGui::GetCursorScreenPos();
        for (const auto& ch : node.children) {
            const float cx = origin.x + (ch.has_x ? ch.x * s : 0.0f);
            const float cy = origin.y + (ch.has_y ? ch.y * s : 0.0f);
            ImGui::SetCursorScreenPos(ImVec2(cx, cy));
            render_node(rctx, ch, theme, disabled, ch.has_w ? (ch.w * s) : target_w);
        }
        ImGui::SetCursorScreenPos(after);
        break;
    }

    case UiNodeKind::Card: {
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float pad = theme.padding * s;
        const float rad = theme.radius * s;
        const float prev_h = card_heights_.count(nkey) ? card_heights_[nkey] : (node.has_h ? node.h * s : 72.0f * s);
        const ImVec2 p1_est(p0.x + target_w, p0.y + prev_h);

        draw_soft_shadow(dl, p0, p1_est, rad, theme.shadow_size * 0.6f * s, theme.shadow_alpha * 0.7f, node_alpha);
        const UiNineSlice& active_ns = node.nine_slice.active ? node.nine_slice : theme.nine_slice;
        const CustomUiTextureRef ns_tex = active_ns.active
            ? rctx.resolve_asset_texture(active_ns.image)
            : CustomUiTextureRef{};
        if (ns_tex.id != 0) {
            draw_nine_slice_image(dl, ns_tex.id, ns_tex.width, ns_tex.height, p0, p1_est, active_ns, node_alpha);
        } else {
            const UiColor c0 = node.style.bg.set ? theme.bg : theme.surface;
            const UiColor c1 = node.style.bg_gradient_end.set ? theme.bg_gradient_end : c0;
            const bool horiz = node.style.bg_gradient_dir.value_or("vertical") == "horizontal";
            draw_gradient_rect_filled(dl, p0, p1_est, c0, c1, rad, horiz, node_alpha);
            if (theme.border_width > 0.05f) {
                dl->AddRect(p0, p1_est, theme.border.to_u32(node_alpha), rad, 0, theme.border_width * s);
            }
        }

        ImGui::SetCursorScreenPos(ImVec2(p0.x + pad, p0.y + pad));
        ImGui::BeginGroup();
        const float inner_w = (std::max)(24.0f, target_w - pad * 2.0f);
        if (!node.title.empty()) {
            const std::string t = shape_str(node.title.c_str());
            ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(theme.accent, node_alpha));
            ImGui::TextUnformatted(t.c_str());
            ImGui::PopStyleColor();
        }
        for (const auto& ch : node.children) {
            render_node(rctx, ch, theme, disabled, inner_w);
        }
        ImGui::EndGroup();
        const float actual_h = (std::max)(node.has_h ? node.h * s : 24.0f * s,
                                          (ImGui::GetItemRectMax().y - p0.y) + pad);
        card_heights_[nkey] = actual_h;
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + actual_h));
        ImGui::Dummy(ImVec2(target_w, 0.0f));
        break;
    }

    case UiNodeKind::Tabs: {
        if (node.children.empty()) break;
        int& active = active_tabs_[nkey];
        if (active < 0 || active >= static_cast<int>(node.children.size())) active = 0;

        const ImVec2 bar_p0 = ImGui::GetCursorScreenPos();
        const float bar_h = 28.0f * s;
        const float rad = (std::min)(theme.radius * s, bar_h * 0.5f);
        dl->AddRectFilled(bar_p0, ImVec2(bar_p0.x + target_w, bar_p0.y + bar_h),
                          theme.surface.to_u32(0.85f * node_alpha), rad);

        const float tab_w = target_w / static_cast<float>(node.children.size());
        for (size_t i = 0; i < node.children.size(); ++i) {
            const auto& tab = node.children[i];
            const bool is_sel = (static_cast<int>(i) == active);
            const ImVec2 tp0(bar_p0.x + tab_w * static_cast<float>(i) + 2.0f * s, bar_p0.y + 2.0f * s);
            const ImVec2 tp1(bar_p0.x + tab_w * static_cast<float>(i + 1) - 2.0f * s, bar_p0.y + bar_h - 2.0f * s);
            ImGui::SetCursorScreenPos(tp0);
            ImGui::PushID(static_cast<int>(i));
            const bool clicked = !disabled && ImGui::InvisibleButton("##tab_btn", ImVec2((std::max)(8.0f, tp1.x - tp0.x), tp1.y - tp0.y));
            const bool hov = !disabled && ImGui::IsItemHovered();
            ImGui::PopID();
            if (clicked) {
                active = static_cast<int>(i);
                rctx.store.emit_event(rctx.rdoc->doc->owner,
                                      rctx.rdoc->doc->doc_id, rctx.surface->id, node.id, "tab",
                                      "{\"index\":" + std::to_string(active) + ",\"tab_id\":\"" + escape_json_string(tab.id) + "\"}");
            }
            const float st = step_anim(nkey + ":tab_" + std::to_string(i), is_sel ? 1.0f : (hov ? 0.35f : 0.0f), 16.0f, rctx.env.dt);
            if (st > 0.01f) {
                draw_gradient_rect_filled(dl, tp0, tp1, theme.accent, theme.accent_secondary,
                                          (std::max)(2.0f, rad - 2.0f * s), true, st * node_alpha);
            }
            const std::string tlbl = shape_str((!tab.title.empty() ? tab.title : (!tab.label.empty() ? tab.label : tab.id)).c_str());
            const ImVec2 tsz = ImGui::CalcTextSize(tlbl.c_str());
            const ImVec2 text_pos(tp0.x + ((tp1.x - tp0.x) - tsz.x) * 0.5f, tp0.y + ((tp1.y - tp0.y) - tsz.y) * 0.5f);
            dl->AddText(text_pos, lerp_color(theme.text_muted, theme.text, is_sel ? 1.0f : st).to_u32(node_alpha), tlbl.c_str());
        }
        ImGui::SetCursorScreenPos(ImVec2(bar_p0.x, bar_p0.y + bar_h + theme.spacing * s));
        if (active >= 0 && active < static_cast<int>(node.children.size())) {
            const auto& tab = node.children[static_cast<size_t>(active)];
            for (const auto& ch : tab.children) {
                render_node(rctx, ch, theme, disabled, target_w);
            }
        }
        break;
    }

    case UiNodeKind::Tab: {
        for (const auto& ch : node.children) {
            render_node(rctx, ch, theme, disabled, target_w);
        }
        break;
    }

    case UiNodeKind::Section: {
        if (section_open_.find(nkey) == section_open_.end()) section_open_[nkey] = node.default_open;
        bool& open = section_open_[nkey];
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float hh = 24.0f * s;
        const ImVec2 p1(p0.x + target_w, p0.y + hh);
        const bool clicked = !disabled && ImGui::InvisibleButton("##sec_hdr", ImVec2(target_w, hh));
        const bool hov = !disabled && ImGui::IsItemHovered();
        if (clicked) open = !open;
        const float ht = step_anim(nkey + ":hov", hov ? 1.0f : 0.0f, 14.0f, rctx.env.dt);
        dl->AddRectFilled(p0, p1, lerp_color(theme.surface, theme.accent, ht * 0.25f).to_u32(0.8f * node_alpha), 4.0f * s);
        const std::string hdr = std::string(open ? "v " : "> ") + shape_str((!node.title.empty() ? node.title : node.label).c_str());
        dl->AddText(ImVec2(p0.x + 8.0f * s, p0.y + (hh - ImGui::GetTextLineHeight()) * 0.5f),
                    theme.text.to_u32(node_alpha), hdr.c_str());
        if (open) {
            ImGui::Indent(8.0f * s);
            for (const auto& ch : node.children) {
                render_node(rctx, ch, theme, disabled, (std::max)(24.0f, target_w - 8.0f * s));
            }
            ImGui::Unindent(8.0f * s);
        }
        break;
    }

    case UiNodeKind::Scroll: {
        const float sh = node.has_h ? (node.h * s) : (node.style.height ? (*node.style.height * s) : 180.0f * s);
        const std::string cid = "##scroll_" + node.id;
        if (ImGui::BeginChild(cid.c_str(), ImVec2(target_w, sh), ImGuiChildFlags_None)) {
            const float cw = (std::max)(24.0f, ImGui::GetContentRegionAvail().x);
            for (const auto& ch : node.children) {
                render_node(rctx, ch, theme, disabled, cw);
            }
        }
        ImGui::EndChild();
        break;
    }

    case UiNodeKind::Spacer: {
        const float sw = node.has_w ? (node.w * s) : 4.0f * s;
        const float sh = node.has_h ? (node.h * s) : 10.0f * s;
        ImGui::Dummy(ImVec2(sw, sh));
        break;
    }

    case UiNodeKind::Divider: {
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float y = p0.y + 4.0f * s;
        dl->AddLine(ImVec2(p0.x, y), ImVec2(p0.x + target_w, y), theme.border.to_u32(0.75f * node_alpha), 1.0f * s);
        ImGui::Dummy(ImVec2(target_w, 8.0f * s));
        break;
    }

    case UiNodeKind::Label:
    case UiNodeKind::Heading: {
        std::string txt = !node.text.empty() ? node.text : node.label;
        if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) {
                if (bv->is_string()) txt = bv->str_val;
                else if (bv->is_number()) txt = format_number_safe(node.format, static_cast<float>(bv->num_val));
                else if (bv->is_bool()) txt = bv->bool_val ? "true" : "false";
            }
        }
        const std::string shaped = shape_str(txt.c_str());
        const UiColor col = (node.kind == UiNodeKind::Heading)
            ? (node.style.text.set ? theme.text : theme.accent)
            : (node.style.text.set ? theme.text : theme.text);
        if (node.kind == UiNodeKind::Heading) {
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImFont* f = ImGui::GetFont();
            const float px = (std::max)(ImGui::GetFontSize() * 1.25f, theme.font_size * 1.2f * s);
            dl->AddText(f, px, p0, col.to_u32(node_alpha), shaped.c_str());
            const ImVec2 sz = f ? f->CalcTextSizeA(px, FLT_MAX, 0.0f, shaped.c_str()) : ImGui::CalcTextSize(shaped.c_str());
            ImGui::Dummy(ImVec2((std::min)(target_w, sz.x), sz.y + 2.0f * s));
        } else {
            ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(col, node_alpha));
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + target_w);
            ImGui::TextUnformatted(shaped.c_str());
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
        }
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Badge: {
        std::string txt = !node.text.empty() ? node.text : node.label;
        if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) {
                if (bv->is_string()) txt = bv->str_val;
                else if (bv->is_number()) txt = format_number_safe(node.format, static_cast<float>(bv->num_val));
            }
        }
        const std::string shaped = shape_str(txt.c_str());
        const ImVec2 tsz = ImGui::CalcTextSize(shaped.c_str());
        const float px = 8.0f * s;
        const float py = 3.0f * s;
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + tsz.x + px * 2.0f, p0.y + tsz.y + py * 2.0f);
        const UiColor bg = node.fill_color.set ? node.fill_color : theme.accent;
        dl->AddRectFilled(p0, p1, bg.to_u32(0.24f * node_alpha), (p1.y - p0.y) * 0.5f);
        dl->AddRect(p0, p1, bg.to_u32(0.75f * node_alpha), (p1.y - p0.y) * 0.5f, 0, 1.0f * s);
        dl->AddText(ImVec2(p0.x + px, p0.y + py), theme.text.to_u32(node_alpha), shaped.c_str());
        ImGui::Dummy(ImVec2(p1.x - p0.x, p1.y - p0.y));
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Button: {
        const std::string lbl = shape_str((!node.label.empty() ? node.label : (!node.text.empty() ? node.text : node.id)).c_str());
        const float bh = node.has_h ? (node.h * s) : (30.0f * s);
        const ImVec2 tsz = ImGui::CalcTextSize(lbl.c_str());
        const float bw = node.has_w ? (node.w * s) : (std::max)(tsz.x + 24.0f * s, (std::min)(target_w, target_w));
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + bw, p0.y + bh);

        const bool clicked = !disabled && ImGui::InvisibleButton("##btn", ImVec2(bw, bh));
        const bool hov = !disabled && ImGui::IsItemHovered();
        const bool act = !disabled && ImGui::IsItemActive();
        const float ht = step_anim(nkey + ":hov", act ? 1.0f : (hov ? 0.65f : 0.0f), 16.0f, rctx.env.dt);

        const std::string var = to_lower_ascii(node.variant);
        const float rad = (std::min)(theme.radius * s, bh * 0.5f);
        if (var == "primary") {
            const UiColor c0 = lerp_color(theme.accent, UiColor::rgba(1.0f, 1.0f, 1.0f, 1.0f), ht * 0.16f);
            const UiColor c1 = lerp_color(theme.accent_secondary, theme.accent, ht * 0.4f);
            draw_gradient_rect_filled(dl, p0, p1, c0, c1, rad, true, node_alpha);
        } else if (var == "danger") {
            const UiColor d0 = UiColor::rgba(0.84f, 0.20f, 0.24f, 1.0f);
            const UiColor d1 = UiColor::rgba(0.64f, 0.12f, 0.16f, 1.0f);
            draw_gradient_rect_filled(dl, p0, p1, lerp_color(d0, UiColor::rgba(1.0f, 0.35f, 0.38f, 1.0f), ht * 0.5f),
                                      d1, rad, true, node_alpha);
        } else if (var == "ghost") {
            if (ht > 0.01f) {
                dl->AddRectFilled(p0, p1, theme.accent.to_u32(0.22f * ht * node_alpha), rad);
            }
            dl->AddRect(p0, p1, lerp_color(theme.border, theme.accent, ht).to_u32(0.6f * node_alpha), rad, 0, 1.0f * s);
        } else {
            const UiColor bg = lerp_color(theme.surface, theme.accent, ht * 0.28f);
            dl->AddRectFilled(p0, p1, bg.to_u32(node_alpha), rad);
            dl->AddRect(p0, p1, lerp_color(theme.border, theme.accent, ht).to_u32(node_alpha), rad, 0, 1.0f * s);
        }
        const ImVec2 tp(p0.x + (bw - tsz.x) * 0.5f, p0.y + (bh - tsz.y) * 0.5f);
        dl->AddText(tp, theme.text.to_u32(node_alpha), lbl.c_str());

        if (clicked) {
            JsonValue pay = JsonValue::make_object();
            if (!node.action.empty()) pay.set("action", JsonValue::make_string(node.action));
            pay.set("label", JsonValue::make_string(node.label));
            rctx.store.emit_event(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                  rctx.surface->id, node.id, "click", serialize_json(pay));
        }
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Toggle: {
        bool val = node.value != 0.0f;
        if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) val = bv->as_bool(val);
        }
        const float pill_w = 38.0f * s;
        const float pill_h = 20.0f * s;
        const float row_h = (std::max)(pill_h, ImGui::GetTextLineHeight() + 4.0f * s);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const bool clicked = !disabled && ImGui::InvisibleButton("##toggle", ImVec2(target_w, row_h));
        if (clicked) {
            val = !val;
            rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                         rctx.surface->id, node.id, node.bind,
                                         JsonValue::make_bool(val), "change");
        }
        const float anim = step_anim(nkey + ":val", val ? 1.0f : 0.0f, 16.0f, rctx.env.dt);
        const std::string lbl = shape_str(node.label.c_str());
        dl->AddText(ImVec2(p0.x, p0.y + (row_h - ImGui::GetTextLineHeight()) * 0.5f),
                    theme.text.to_u32(node_alpha), lbl.c_str());

        const ImVec2 tp0(p0.x + target_w - pill_w, p0.y + (row_h - pill_h) * 0.5f);
        const ImVec2 tp1(tp0.x + pill_w, tp0.y + pill_h);
        const UiColor track_col = lerp_color(theme.surface, theme.accent, anim);
        dl->AddRectFilled(tp0, tp1, track_col.to_u32(node_alpha), pill_h * 0.5f);
        dl->AddRect(tp0, tp1, lerp_color(theme.border, theme.accent, anim).to_u32(node_alpha), pill_h * 0.5f, 0, 1.0f * s);
        const float kr = (pill_h * 0.5f) - 2.5f * s;
        const float kx = tp0.x + (pill_h * 0.5f) + anim * (pill_w - pill_h);
        const float ky = tp0.y + pill_h * 0.5f;
        dl->AddCircleFilled(ImVec2(kx, ky + 1.0f * s), kr, IM_COL32(0, 0, 0, static_cast<int>(80 * node_alpha)));
        dl->AddCircleFilled(ImVec2(kx, ky), kr, UiColor::rgba(0.98f, 0.98f, 0.99f, 1.0f).to_u32(node_alpha));
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Slider: {
        const float lo = node.min_val;
        const float hi = node.max_val > lo ? node.max_val : (lo + 1.0f);
        float val = std::clamp(node.value, lo, hi);
        if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) {
                val = std::clamp(static_cast<float>(bv->as_number(val)), lo, hi);
            }
        }
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float lbl_h = ImGui::GetTextLineHeight();
        const float track_h = 6.0f * s;
        const float knob_r = 7.5f * s;
        const float total_h = lbl_h + 6.0f * s + knob_r * 2.0f;

        const std::string lbl = shape_str(node.label.c_str());
        const std::string val_str = format_number_safe(node.format, val);
        const ImVec2 vsz = ImGui::CalcTextSize(val_str.c_str());
        dl->AddText(p0, theme.text.to_u32(node_alpha), lbl.c_str());
        dl->AddText(ImVec2(p0.x + target_w - vsz.x, p0.y), theme.text_muted.to_u32(node_alpha), val_str.c_str());

        const float ty = p0.y + lbl_h + 6.0f * s + knob_r;
        const ImVec2 tr_p0(p0.x + knob_r, ty - track_h * 0.5f);
        const ImVec2 tr_p1(p0.x + target_w - knob_r, ty + track_h * 0.5f);
        const float span = (std::max)(1.0f, tr_p1.x - tr_p0.x);

        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + lbl_h + 4.0f * s));
        (void)ImGui::InvisibleButton("##slider", ImVec2(target_w, knob_r * 2.0f + 4.0f * s));
        const bool active = !disabled && ImGui::IsItemActive();
        const bool hov = !disabled && ImGui::IsItemHovered();
        if (active && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const float mx = ImGui::GetIO().MousePos.x;
            float t = std::clamp((mx - tr_p0.x) / span, 0.0f, 1.0f);
            float next = lo + t * (hi - lo);
            if (node.step > 0.0f) {
                next = std::round((next - lo) / node.step) * node.step + lo;
                next = std::clamp(next, lo, hi);
            }
            if (std::fabs(next - val) > 1e-4f) {
                val = next;
                rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                             rctx.surface->id, node.id, node.bind,
                                             JsonValue::make_number(val), "change");
            }
        }
        const float norm = std::clamp((val - lo) / (hi - lo), 0.0f, 1.0f);
        const float kx = tr_p0.x + span * norm;
        const UiColor tr_col = node.track_color.set ? node.track_color : theme.surface;
        const UiColor f0 = node.fill_color.set ? node.fill_color : theme.accent;
        const UiColor f1 = node.fill_gradient_end.set ? node.fill_gradient_end : theme.accent_secondary;
        dl->AddRectFilled(tr_p0, tr_p1, tr_col.to_u32(node_alpha), track_h * 0.5f);
        if (kx > tr_p0.x + 1.0f) {
            draw_gradient_rect_filled(dl, tr_p0, ImVec2(kx, tr_p1.y), f0, f1, track_h * 0.5f, true, node_alpha);
        }
        const float ht = step_anim(nkey + ":hov", active ? 1.0f : (hov ? 0.55f : 0.0f), 16.0f, rctx.env.dt);
        if (ht > 0.05f) {
            dl->AddCircleFilled(ImVec2(kx, ty), knob_r + 3.5f * s * ht, f0.to_u32(0.28f * ht * node_alpha));
        }
        dl->AddCircleFilled(ImVec2(kx, ty), knob_r, UiColor::rgba(0.98f, 0.98f, 1.0f, 1.0f).to_u32(node_alpha));
        dl->AddCircle(ImVec2(kx, ty), knob_r, f0.to_u32(node_alpha), 0, 1.5f * s);
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + total_h));
        ImGui::Dummy(ImVec2(target_w, 0.0f));
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Segmented: {
        if (node.options.empty()) break;
        std::string cur = node.options[0];
        if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) {
                if (bv->is_string()) cur = bv->str_val;
                else if (bv->is_number()) {
                    const int idx = static_cast<int>(bv->num_val);
                    if (idx >= 0 && idx < static_cast<int>(node.options.size())) cur = node.options[static_cast<size_t>(idx)];
                }
            }
        }
        if (!node.label.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(theme.text_muted, node_alpha));
            ImGui::TextUnformatted(shape_imgui_text(node.label.c_str()).c_str());
            ImGui::PopStyleColor();
        }
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float h = 28.0f * s;
        const float rad = (std::min)(theme.radius * s, h * 0.5f);
        dl->AddRectFilled(p0, ImVec2(p0.x + target_w, p0.y + h), theme.surface.to_u32(node_alpha), rad);
        dl->AddRect(p0, ImVec2(p0.x + target_w, p0.y + h), theme.border.to_u32(0.75f * node_alpha), rad, 0, 1.0f * s);
        const float seg_w = target_w / static_cast<float>(node.options.size());
        for (size_t i = 0; i < node.options.size(); ++i) {
            const bool sel = (node.options[i] == cur);
            const ImVec2 sp0(p0.x + seg_w * static_cast<float>(i) + 2.0f * s, p0.y + 2.0f * s);
            const ImVec2 sp1(p0.x + seg_w * static_cast<float>(i + 1) - 2.0f * s, p0.y + h - 2.0f * s);
            ImGui::SetCursorScreenPos(sp0);
            ImGui::PushID(static_cast<int>(i));
            const bool clicked = !disabled && ImGui::InvisibleButton("##seg", ImVec2((std::max)(8.0f, sp1.x - sp0.x), sp1.y - sp0.y));
            ImGui::PopID();
            if (clicked) {
                cur = node.options[i];
                rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                             rctx.surface->id, node.id, node.bind,
                                             JsonValue::make_string(cur), "change");
            }
            const float st = step_anim(nkey + ":s_" + std::to_string(i), sel ? 1.0f : 0.0f, 16.0f, rctx.env.dt);
            if (st > 0.01f) {
                draw_gradient_rect_filled(dl, sp0, sp1, theme.accent, theme.accent_secondary,
                                          (std::max)(2.0f, rad - 2.0f * s), true, st * node_alpha);
            }
            const std::string olbl = shape_str(node.options[i].c_str());
            const ImVec2 osz = ImGui::CalcTextSize(olbl.c_str());
            dl->AddText(ImVec2(sp0.x + ((sp1.x - sp0.x) - osz.x) * 0.5f, sp0.y + ((sp1.y - sp0.y) - osz.y) * 0.5f),
                        lerp_color(theme.text_muted, theme.text, st).to_u32(node_alpha), olbl.c_str());
        }
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + h));
        ImGui::Dummy(ImVec2(target_w, 0.0f));
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Dropdown: {
        std::string cur = node.options.empty() ? "" : node.options[0];
        if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) {
                if (bv->is_string()) cur = bv->str_val;
                else if (bv->is_number()) {
                    const int idx = static_cast<int>(bv->num_val);
                    if (idx >= 0 && idx < static_cast<int>(node.options.size())) cur = node.options[static_cast<size_t>(idx)];
                }
            }
        }
        if (!node.label.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(theme.text_muted, node_alpha));
            ImGui::TextUnformatted(shape_imgui_text(node.label.c_str()).c_str());
            ImGui::PopStyleColor();
        }
        ImGui::SetNextItemWidth(target_w);
        ImGui::BeginDisabled(disabled);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, to_imvec4(theme.surface, node_alpha));
        ImGui::PushStyleColor(ImGuiCol_PopupBg, to_imvec4(theme.bg, 0.98f));
        ImGui::PushStyleColor(ImGuiCol_Border, to_imvec4(theme.border, node_alpha));
        if (ImGui::BeginCombo("##dd", shape_imgui_text(cur.c_str()).c_str())) {
            for (size_t i = 0; i < node.options.size(); ++i) {
                const bool sel = (node.options[i] == cur);
                if (ImGui::Selectable(shape_imgui_text(node.options[i].c_str()).c_str(), sel)) {
                    rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                                 rctx.surface->id, node.id, node.bind,
                                                 JsonValue::make_string(node.options[i]), "change");
                }
                if (sel) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::PopStyleColor(3);
        ImGui::EndDisabled();
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Color: {
        UiColor col = node.fill_color.set ? node.fill_color : theme.accent;
        if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) (void)parse_ui_color(*bv, col);
        }
        float rgba[4]{col.r, col.g, col.b, col.a};
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float sw_w = 42.0f * s;
        const float row_h = 24.0f * s;
        dl->AddText(ImVec2(p0.x, p0.y + (row_h - ImGui::GetTextLineHeight()) * 0.5f),
                    theme.text.to_u32(node_alpha), shape_imgui_text(node.label.c_str()).c_str());
        const ImVec2 sp0(p0.x + target_w - sw_w, p0.y + 2.0f * s);
        const ImVec2 sp1(p0.x + target_w, p0.y + row_h - 2.0f * s);
        dl->AddRectFilled(sp0, sp1, col.to_u32(node_alpha), 4.0f * s);
        dl->AddRect(sp0, sp1, theme.border.to_u32(node_alpha), 4.0f * s, 0, 1.0f * s);
        ImGui::SetCursorScreenPos(sp0);
        if (!disabled && ImGui::InvisibleButton("##swatch", ImVec2(sw_w, row_h - 4.0f * s))) {
            ImGui::OpenPopup("##color_pop");
        }
        if (ImGui::BeginPopup("##color_pop")) {
            if (ImGui::ColorPicker4("##cp4", rgba, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf)) {
                rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                             rctx.surface->id, node.id, node.bind,
                                             JsonValue::make_string(color_to_hex_rgba(rgba)), "change");
            }
            ImGui::EndPopup();
        }
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + row_h));
        ImGui::Dummy(ImVec2(target_w, 0.0f));
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Input: {
        std::string cur = node.text;
        if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) {
                if (bv->is_string()) cur = bv->str_val;
            }
        }
        if (input_synced_[nkey] != cur) {
            input_buffers_[nkey] = cur;
            input_synced_[nkey] = cur;
        }
        char buf[256]{};
        const auto& src = input_buffers_[nkey];
        const size_t n = (std::min)(src.size(), sizeof(buf) - 1);
        if (n) std::memcpy(buf, src.data(), n);
        if (!node.label.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(theme.text_muted, node_alpha));
            ImGui::TextUnformatted(shape_imgui_text(node.label.c_str()).c_str());
            ImGui::PopStyleColor();
        }
        ImGui::SetNextItemWidth(target_w);
        ImGui::BeginDisabled(disabled);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, to_imvec4(theme.surface, node_alpha));
        const bool changed = ImGui::InputTextWithHint("##inp", node.placeholder.c_str(), buf, sizeof(buf));
        ImGui::PopStyleColor();
        ImGui::EndDisabled();
        if (changed) {
            input_buffers_[nkey] = buf;
            input_synced_[nkey] = buf;
            rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                         rctx.surface->id, node.id, node.bind,
                                         JsonValue::make_string(buf), "change");
        }
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Hotkey: {
        std::string cur = node.text;
        if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) {
                if (bv->is_string()) cur = bv->str_val;
            }
        }
        const bool is_cap = (capturing_hotkey_key_ == nkey);
        if (is_cap && !disabled) {
            char out_chord[64]{};
            bool cancelled = false, cleared = false;
            if (poll_imgui_hotkey_capture(ImGui::GetIO(),
                                          [](ImGuiKey k) { return ImGui::IsKeyPressed(k, false); },
                                          out_chord, sizeof(out_chord), &cancelled, &cleared)) {
                capturing_hotkey_key_.clear();
                rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                             rctx.surface->id, node.id, node.bind,
                                             JsonValue::make_string(out_chord), "change");
                cur = out_chord;
            } else if (cancelled) {
                capturing_hotkey_key_.clear();
            } else if (cleared) {
                capturing_hotkey_key_.clear();
                rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                             rctx.surface->id, node.id, node.bind,
                                             JsonValue::make_string(""), "change");
                cur.clear();
            }
        }
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float row_h = 26.0f * s;
        const float btn_w = (std::min)(120.0f * s, target_w * 0.5f);
        dl->AddText(ImVec2(p0.x, p0.y + (row_h - ImGui::GetTextLineHeight()) * 0.5f),
                    theme.text.to_u32(node_alpha), shape_imgui_text(node.label.c_str()).c_str());
        const ImVec2 bp0(p0.x + target_w - btn_w, p0.y);
        const ImVec2 bp1(p0.x + target_w, p0.y + row_h);
        ImGui::SetCursorScreenPos(bp0);
        if (!disabled && ImGui::InvisibleButton("##hk", ImVec2(btn_w, row_h))) {
            capturing_hotkey_key_ = is_cap ? "" : nkey;
        }
        const UiColor bg = is_cap ? theme.accent : theme.surface;
        dl->AddRectFilled(bp0, bp1, bg.to_u32(is_cap ? 0.35f * node_alpha : node_alpha), 4.0f * s);
        dl->AddRect(bp0, bp1, (is_cap ? theme.accent : theme.border).to_u32(node_alpha), 4.0f * s, 0, 1.0f * s);
        const std::string display = is_cap ? "Press key..." : (cur.empty() ? "None" : cur);
        const ImVec2 dsz = ImGui::CalcTextSize(display.c_str());
        dl->AddText(ImVec2(bp0.x + (btn_w - dsz.x) * 0.5f, bp0.y + (row_h - dsz.y) * 0.5f),
                    theme.text.to_u32(node_alpha), display.c_str());
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + row_h));
        ImGui::Dummy(ImVec2(target_w, 0.0f));
        maybe_tooltip();
        break;
    }

    case UiNodeKind::XyPad: {
        const float xlo = node.min_x, xhi = node.max_x > xlo ? node.max_x : (xlo + 1.0f);
        const float ylo = node.min_y, yhi = node.max_y > ylo ? node.max_y : (ylo + 1.0f);
        float vx = (xlo + xhi) * 0.5f;
        float vy = (ylo + yhi) * 0.5f;
        if (!node.bind_x.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind_x)) vx = static_cast<float>(bv->as_number(vx));
        }
        if (!node.bind_y.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind_y)) vy = static_cast<float>(bv->as_number(vy));
        }
        vx = std::clamp(vx, xlo, xhi);
        vy = std::clamp(vy, ylo, yhi);

        if (!node.label.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(theme.text_muted, node_alpha));
            ImGui::TextUnformatted(shape_imgui_text(node.label.c_str()).c_str());
            ImGui::PopStyleColor();
        }
        const float pad_w = node.has_w ? (node.w * s) : target_w;
        const float pad_h = node.has_h ? (node.h * s) : (132.0f * s);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + pad_w, p0.y + pad_h);
        (void)ImGui::InvisibleButton("##xypad", ImVec2(pad_w, pad_h));
        if (!disabled && ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const ImVec2 m = ImGui::GetIO().MousePos;
            const float nx = std::clamp((m.x - p0.x) / (std::max)(1.0f, pad_w), 0.0f, 1.0f);
            const float ny = 1.0f - std::clamp((m.y - p0.y) / (std::max)(1.0f, pad_h), 0.0f, 1.0f);
            const float next_x = xlo + nx * (xhi - xlo);
            const float next_y = ylo + ny * (yhi - ylo);
            if (std::fabs(next_x - vx) > 1e-4f || std::fabs(next_y - vy) > 1e-4f) {
                vx = next_x;
                vy = next_y;
                rctx.store.apply_xy_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                          rctx.surface->id, node.id,
                                          node.bind_x, node.bind_y, vx, vy);
            }
        }
        const float rad = theme.radius * s;
        dl->AddRectFilled(p0, p1, theme.surface.to_u32(node_alpha), rad);
        dl->AddRect(p0, p1, theme.border.to_u32(node_alpha), rad, 0, 1.0f * s);
        // 4x4 grid lines
        for (int g = 1; g <= 3; ++g) {
            const float f = static_cast<float>(g) * 0.25f;
            const float gx = p0.x + pad_w * f;
            const float gy = p0.y + pad_h * f;
            dl->AddLine(ImVec2(gx, p0.y + 2.0f), ImVec2(gx, p1.y - 2.0f), theme.border.to_u32(0.28f * node_alpha), 1.0f);
            dl->AddLine(ImVec2(p0.x + 2.0f, gy), ImVec2(p1.x - 2.0f, gy), theme.border.to_u32(0.28f * node_alpha), 1.0f);
        }
        const float px = p0.x + ((vx - xlo) / (xhi - xlo)) * pad_w;
        const float py = p1.y - ((vy - ylo) / (yhi - ylo)) * pad_h;
        dl->AddLine(ImVec2(px, p0.y + 2.0f), ImVec2(px, p1.y - 2.0f), theme.accent.to_u32(0.35f * node_alpha), 1.0f);
        dl->AddLine(ImVec2(p0.x + 2.0f, py), ImVec2(p1.x - 2.0f, py), theme.accent.to_u32(0.35f * node_alpha), 1.0f);
        dl->AddCircleFilled(ImVec2(px, py), 10.0f * s, theme.accent.to_u32(0.25f * node_alpha));
        dl->AddCircleFilled(ImVec2(px, py), 5.5f * s, UiColor::rgba(0.98f, 0.98f, 1.0f, 1.0f).to_u32(node_alpha));
        dl->AddCircle(ImVec2(px, py), 5.5f * s, theme.accent.to_u32(node_alpha), 0, 1.6f * s);
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Ring: {
        const float lo = node.min_val;
        const float hi = node.max_val > lo ? node.max_val : (lo + 1.0f);
        float val = node.value;
        if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) val = static_cast<float>(bv->as_number(val));
        }
        const float norm = std::clamp((val - lo) / (hi - lo), 0.0f, 1.0f);
        const float r = (std::max)(12.0f, node.radius * s);
        const float th = (std::max)(2.0f, node.thickness * s);
        const float box = (r + th) * 2.0f + 4.0f * s;
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 center(p0.x + box * 0.5f, p0.y + box * 0.5f);
        const float a0 = node.start_angle * (kPi / 180.0f);
        const float a1 = node.end_angle * (kPi / 180.0f);
        const float af = a0 + (a1 - a0) * norm;

        const UiColor tr_col = node.track_color.set ? node.track_color : theme.surface;
        const UiColor f0 = node.fill_color.set ? node.fill_color : theme.accent;
        const UiColor f1 = node.fill_gradient_end.set ? node.fill_gradient_end : f0;

        dl->PathClear();
        dl->PathArcTo(center, r, a0, a1, 40);
        dl->PathStroke(tr_col.to_u32(0.85f * node_alpha), 0, th);

        if (norm > 0.002f) {
            if (node.glow) {
                draw_gradient_arc(dl, center, r, a0, af, th * 1.9f, f0, f1, 0.16f * node_alpha);
                draw_gradient_arc(dl, center, r, a0, af, th * 1.35f, f0, f1, 0.28f * node_alpha);
            }
            draw_gradient_arc(dl, center, r, a0, af, th, f0, f1, node_alpha);
        }

        if (node.show_value) {
            const std::string vstr = node.format.empty()
                ? (std::to_string(static_cast<int>(std::lround(norm * 100.0f))) + "%")
                : format_number_safe(node.format, val);
            const ImVec2 vsz = ImGui::CalcTextSize(vstr.c_str());
            const float yoff = node.label.empty() ? 0.0f : (-vsz.y * 0.45f);
            dl->AddText(ImVec2(center.x - vsz.x * 0.5f, center.y - vsz.y * 0.5f + yoff),
                        theme.text.to_u32(node_alpha), vstr.c_str());
        }
        if (!node.label.empty()) {
            const std::string ll = shape_str(node.label.c_str());
            const ImVec2 lsz = ImGui::CalcTextSize(ll.c_str());
            const float yoff = node.show_value ? (lsz.y * 0.55f) : 0.0f;
            dl->AddText(ImVec2(center.x - lsz.x * 0.5f, center.y - lsz.y * 0.5f + yoff),
                        theme.text_muted.to_u32(node_alpha), ll.c_str());
        }
        ImGui::Dummy(ImVec2(box, box));
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Bar: {
        const float lo = node.min_val;
        const float hi = node.max_val > lo ? node.max_val : (lo + 1.0f);
        float val = node.value;
        if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) val = static_cast<float>(bv->as_number(val));
        }
        const float norm = std::clamp((val - lo) / (hi - lo), 0.0f, 1.0f);
        const float bh = node.has_h ? (node.h * s) : (16.0f * s);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        float y = p0.y;
        if (!node.label.empty() || node.show_value) {
            if (!node.label.empty()) {
                dl->AddText(ImVec2(p0.x, y), theme.text.to_u32(node_alpha), shape_imgui_text(node.label.c_str()).c_str());
            }
            if (node.show_value) {
                const std::string vs = node.format.empty()
                    ? (std::to_string(static_cast<int>(std::lround(norm * 100.0f))) + "%")
                    : format_number_safe(node.format, val);
                const ImVec2 vsz = ImGui::CalcTextSize(vs.c_str());
                dl->AddText(ImVec2(p0.x + target_w - vsz.x, y), theme.text_muted.to_u32(node_alpha), vs.c_str());
            }
            y += ImGui::GetTextLineHeight() + 3.0f * s;
        }
        const ImVec2 bp0(p0.x, y);
        const ImVec2 bp1(p0.x + target_w, y + bh);
        const float rad = (std::min)(theme.radius * s, bh * 0.5f);
        const UiColor tr_col = node.track_color.set ? node.track_color : theme.surface;
        const UiColor f0 = node.fill_color.set ? node.fill_color : theme.accent;
        const UiColor f1 = node.fill_gradient_end.set ? node.fill_gradient_end : theme.accent_secondary;
        dl->AddRectFilled(bp0, bp1, tr_col.to_u32(node_alpha), rad);
        if (norm > 0.002f) {
            const float fw = (std::max)(bh * 0.5f, target_w * norm);
            draw_gradient_rect_filled(dl, bp0, ImVec2(bp0.x + (std::min)(target_w, fw), bp1.y), f0, f1, rad, true, node_alpha);
        }
        if (node.ticks > 1) {
            for (int t = 1; t < node.ticks; ++t) {
                const float tx = bp0.x + target_w * (static_cast<float>(t) / static_cast<float>(node.ticks));
                dl->AddLine(ImVec2(tx, bp0.y + 2.0f), ImVec2(tx, bp1.y - 2.0f),
                            theme.bg.to_u32(0.55f * node_alpha), 1.0f * s);
            }
        }
        dl->AddRect(bp0, bp1, theme.border.to_u32(0.75f * node_alpha), rad, 0, 1.0f * s);
        ImGui::Dummy(ImVec2(target_w, (bp1.y - p0.y) + 2.0f * s));
        maybe_tooltip();
        break;
    }

    case UiNodeKind::RadialMenu: {
        const size_t cnt = node.radial_items.size();
        const float inner_r = (std::max)(12.0f, node.inner_radius * s);
        const float outer_r = (std::max)(inner_r + 16.0f * s, node.outer_radius * s);
        const float box = (outer_r + 16.0f * s) * 2.0f;
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 center(p0.x + box * 0.5f, p0.y + box * 0.5f);

        (void)ImGui::InvisibleButton("##radial", ImVec2(box, box));
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const int hovered = (!disabled && cnt > 0)
            ? hit_test_radial_sector(mouse.x, mouse.y, center.x, center.y, inner_r, outer_r + 10.0f * s, cnt, node.start_angle)
            : -1;

        if (cnt > 0) {
            const float slice_deg = 360.0f / static_cast<float>(cnt);
            const float half_gap = (std::min)(node.gap_deg * 0.5f, slice_deg * 0.25f);
            for (size_t i = 0; i < cnt; ++i) {
                const auto& item = node.radial_items[i];
                const bool is_hov = (static_cast<int>(i) == hovered);
                const float ht = step_anim(nkey + ":r_" + std::to_string(i), is_hov ? 1.0f : 0.0f, 16.0f, rctx.env.dt);
                const float deg0 = node.start_angle + slice_deg * static_cast<float>(i) + half_gap;
                const float deg1 = node.start_angle + slice_deg * static_cast<float>(i + 1) - half_gap;
                const float a0 = deg0 * (kPi / 180.0f);
                const float a1 = deg1 * (kPi / 180.0f);
                const float r_out = outer_r + 7.0f * s * ht;
                const UiColor item_accent = item.color.set ? item.color : theme.accent;
                const UiColor fill = lerp_color(theme.bg, item_accent, 0.22f + 0.58f * ht);
                const UiColor bdr = lerp_color(theme.border, item_accent, 0.4f + 0.6f * ht);
                draw_annular_sector(dl, center, inner_r, r_out, a0, a1,
                                    fill.to_u32(0.92f * node_alpha), bdr.to_u32(node_alpha), (1.2f + 1.2f * ht) * s);

                const float mid_rad = (a0 + a1) * 0.5f;
                const float label_r = (inner_r + r_out) * 0.5f;
                const std::string lbl = shape_str(item.label.c_str());
                const ImVec2 lsz = ImGui::CalcTextSize(lbl.c_str());
                dl->AddText(ImVec2(center.x + std::cos(mid_rad) * label_r - lsz.x * 0.5f,
                                   center.y + std::sin(mid_rad) * label_r - lsz.y * 0.5f),
                            theme.text.to_u32(node_alpha), lbl.c_str());
            }
        }
        // Center hub
        dl->AddCircleFilled(center, inner_r - 3.0f * s, theme.bg.to_u32(0.92f * node_alpha), 40);
        dl->AddCircle(center, inner_r - 3.0f * s, theme.border.to_u32(0.85f * node_alpha), 40, 1.4f * s);
        const std::string center_title = (hovered >= 0 && static_cast<size_t>(hovered) < cnt)
            ? shape_str(node.radial_items[static_cast<size_t>(hovered)].label.c_str())
            : shape_str((!node.label.empty() ? node.label : rctx.surface->title).c_str());
        const std::string center_sub = (hovered >= 0 && static_cast<size_t>(hovered) < cnt)
            ? shape_str(node.radial_items[static_cast<size_t>(hovered)].sublabel.c_str())
            : shape_str(node.sublabel.c_str());
        const ImVec2 ctsz = ImGui::CalcTextSize(center_title.c_str());
        dl->AddText(ImVec2(center.x - ctsz.x * 0.5f, center.y - ctsz.y * (center_sub.empty() ? 0.5f : 0.95f)),
                    theme.text.to_u32(node_alpha), center_title.c_str());
        if (!center_sub.empty()) {
            const ImVec2 cssz = ImGui::CalcTextSize(center_sub.c_str());
            dl->AddText(ImVec2(center.x - cssz.x * 0.5f, center.y + 2.0f * s),
                        theme.text_muted.to_u32(node_alpha), center_sub.c_str());
        }

        if (!disabled && hovered >= 0 && static_cast<size_t>(hovered) < cnt &&
            ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
            const auto& it = node.radial_items[static_cast<size_t>(hovered)];
            JsonValue pay = JsonValue::make_object();
            pay.set("item_id", JsonValue::make_string(it.id));
            pay.set("label", JsonValue::make_string(it.label));
            pay.set("index", JsonValue::make_number(static_cast<double>(hovered)));
            if (!it.action.empty()) pay.set("action", JsonValue::make_string(it.action));
            rctx.store.emit_event(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                  rctx.surface->id, node.id, "select", serialize_json(pay));
        }
        break;
    }

    case UiNodeKind::Image: {
        const float iw = node.has_w ? (node.w * s) : target_w;
        const float ih = node.has_h ? (node.h * s) : (96.0f * s);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + iw, p0.y + ih);
        const std::string path = !node.image_path.empty() ? node.image_path : node.nine_slice.image;
        const CustomUiTextureRef tex = rctx.resolve_asset_texture(path);
        if (tex.id != 0) {
            if (node.nine_slice.active) {
                draw_nine_slice_image(dl, tex.id, tex.width, tex.height, p0, p1, node.nine_slice, node_alpha);
            } else {
                const uint32_t tint = node.fill_color.set ? node.fill_color.to_u32(node_alpha)
                                                          : UiColor::rgba(1.0f, 1.0f, 1.0f, 1.0f).to_u32(node_alpha);
                if (theme.radius > 0.5f) {
                    dl->AddImageRounded(tex.id, p0, p1, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), tint, theme.radius * s);
                } else {
                    dl->AddImage(tex.id, p0, p1, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), tint);
                }
            }
        } else {
            dl->AddRectFilled(p0, p1, theme.surface.to_u32(0.6f * node_alpha), theme.radius * s);
            dl->AddRect(p0, p1, theme.border.to_u32(0.75f * node_alpha), theme.radius * s, 0, 1.0f * s);
            const std::string ph = path.empty() ? "[image]" : path;
            dl->AddText(ImVec2(p0.x + 6.0f * s, p0.y + 6.0f * s), theme.text_muted.to_u32(node_alpha), ph.c_str());
        }
        ImGui::Dummy(ImVec2(iw, ih));
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Shape: {
        const float sw = node.has_w ? (node.w * s) : (node.radius * 2.0f * s);
        const float sh = node.has_h ? (node.h * s) : (node.radius * 2.0f * s);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + sw, p0.y + sh);
        const ImVec2 center((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
        const UiColor f0 = node.fill_color.set ? node.fill_color : theme.accent;
        const UiColor f1 = node.fill_gradient_end.set ? node.fill_gradient_end : f0;
        const UiColor sc = node.stroke_color.set ? node.stroke_color : theme.border;
        const float th = (std::max)(1.0f, node.thickness * s);

        if (node.shape_kind == "circle") {
            const float r = node.radius > 0.0f ? (node.radius * s) : ((std::min)(sw, sh) * 0.5f);
            if (node.filled) dl->AddCircleFilled(center, r, f0.to_u32(node_alpha), 40);
            if (node.stroke_color.set || !node.filled) dl->AddCircle(center, r, sc.to_u32(node_alpha), 40, th);
        } else if (node.shape_kind == "glow_ring") {
            const float r = node.radius > 0.0f ? (node.radius * s) : ((std::min)(sw, sh) * 0.5f);
            dl->AddCircle(center, r, f0.to_u32(0.18f * node_alpha), 48, th * 2.4f);
            dl->AddCircle(center, r, f0.to_u32(0.35f * node_alpha), 48, th * 1.5f);
            dl->AddCircle(center, r, f0.to_u32(node_alpha), 48, th);
        } else if (node.shape_kind == "arc") {
            const float r = node.radius > 0.0f ? (node.radius * s) : ((std::min)(sw, sh) * 0.5f);
            draw_gradient_arc(dl, center, r, node.start_angle * (kPi / 180.0f),
                              node.end_angle * (kPi / 180.0f), th, f0, f1, node_alpha);
        } else if (node.shape_kind == "line") {
            const ImVec2 lp1(p0.x + (node.x2 != 0.0f ? node.x2 * s : sw),
                             p0.y + (node.y2 != 0.0f ? node.y2 * s : 0.0f));
            dl->AddLine(p0, lp1, (node.stroke_color.set ? sc : f0).to_u32(node_alpha), th);
        } else if (node.shape_kind == "polygon" && node.points.size() >= 3) {
            std::vector<ImVec2> pts;
            pts.reserve(node.points.size());
            for (const auto& pt : node.points) pts.emplace_back(p0.x + pt.first * s, p0.y + pt.second * s);
            if (node.filled) dl->AddConvexPolyFilled(pts.data(), static_cast<int>(pts.size()), f0.to_u32(node_alpha));
            if (node.stroke_color.set || !node.filled) {
                dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), sc.to_u32(node_alpha), ImDrawFlags_Closed, th);
            }
        } else {
            // rect
            const float rad = theme.radius * s;
            if (node.filled) {
                draw_gradient_rect_filled(dl, p0, p1, f0, f1, rad, false, node_alpha);
            }
            if (node.stroke_color.set || !node.filled) {
                dl->AddRect(p0, p1, sc.to_u32(node_alpha), rad, 0, th);
            }
        }
        ImGui::Dummy(ImVec2((std::max)(4.0f, sw), (std::max)(4.0f, sh)));
        maybe_tooltip();
        break;
    }
    }

    ImGui::PopID();
    if (node_font) ImGui::PopFont();
}

} // namespace bsx::overlay
