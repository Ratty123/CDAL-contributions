// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "model.hpp"
#include "ui_skin.hpp"
#include "bidi_arabic.hpp"
#include <imgui.h>
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace bsx::overlay {

struct BsxPalette {
    ImVec4 text;
    ImVec4 text_disabled;
    ImVec4 window_bg;
    ImVec4 child_bg;
    ImVec4 popup_bg;
    ImVec4 border;
    ImVec4 frame_bg;
    ImVec4 frame_bg_hovered;
    ImVec4 frame_bg_active;
    ImVec4 title_bg;
    ImVec4 title_bg_active;
    ImVec4 title_bg_collapsed;
    ImVec4 scrollbar_bg;
    ImVec4 scrollbar_grab;
    ImVec4 scrollbar_grab_hovered;
    ImVec4 scrollbar_grab_active;
    ImVec4 check_mark;
    ImVec4 slider_grab;
    ImVec4 slider_grab_active;
    ImVec4 button;
    ImVec4 button_hovered;
    ImVec4 button_active;
    ImVec4 header;
    ImVec4 header_hovered;
    ImVec4 header_active;
    ImVec4 separator;
    ImVec4 separator_hovered;
    ImVec4 separator_active;
    ImVec4 resize_grip;
    ImVec4 resize_grip_hovered;
    ImVec4 resize_grip_active;
    ImVec4 tab;
    ImVec4 tab_hovered;
    ImVec4 tab_selected;
    ImVec4 tab_dimmed;
    ImVec4 tab_dimmed_selected;
    ImVec4 table_header_bg;
    ImVec4 table_border_strong;
    ImVec4 table_border_light;
    ImVec4 table_row_bg;
    ImVec4 table_row_bg_alt;
    ImVec4 plot_histogram;
    ImVec4 nav_highlight;
    ImVec4 accent_text;
    ImVec4 muted_text;
    ImVec4 ok_text;
    ImVec4 warn_text;
    ImVec4 err_text;
    ImVec4 native_text;
    float window_rounding;
    float child_rounding;
    float frame_rounding;
    float popup_rounding;
    float scrollbar_rounding;
    float grab_rounding;
    float tab_rounding;
    float window_border_size;
    float child_border_size;
    float frame_border_size;
    ImVec2 window_padding;
    ImVec2 frame_padding;
    ImVec2 item_spacing;
    ImVec2 item_inner_spacing;
    float scrollbar_size;
    float grab_min_size;
};

inline BsxPalette bsx_palette(OverlayTheme theme) noexcept {
    BsxPalette p{};
    p.window_rounding = 8.0f;
    p.child_rounding = 6.0f;
    p.frame_rounding = 5.0f;
    p.popup_rounding = 6.0f;
    p.scrollbar_rounding = 6.0f;
    p.grab_rounding = 4.0f;
    p.tab_rounding = 5.0f;
    p.window_border_size = 1.0f;
    p.child_border_size = 1.0f;
    p.frame_border_size = 1.0f;
    p.window_padding = ImVec2(12.0f, 10.0f);
    p.frame_padding = ImVec2(8.0f, 5.0f);
    p.item_spacing = ImVec2(8.0f, 6.0f);
    p.item_inner_spacing = ImVec2(6.0f, 4.0f);
    p.scrollbar_size = 12.0f;
    p.grab_min_size = 10.0f;

    switch (theme) {
    case OverlayTheme::SlateNeutral:
        p.text = ImVec4(0.930f, 0.945f, 0.965f, 1.00f);
        p.text_disabled = ImVec4(0.725f, 0.776f, 0.839f, 1.00f);
        p.window_bg = ImVec4(0.082f, 0.092f, 0.110f, 0.96f);
        p.child_bg = ImVec4(0.102f, 0.114f, 0.136f, 0.94f);
        p.popup_bg = ImVec4(0.095f, 0.106f, 0.128f, 0.98f);
        p.border = ImVec4(0.353f, 0.416f, 0.494f, 1.00f);
        p.frame_bg = ImVec4(0.153f, 0.192f, 0.243f, 1.00f);
        p.frame_bg_hovered = ImVec4(0.204f, 0.275f, 0.353f, 1.00f);
        p.frame_bg_active = ImVec4(0.200f, 0.306f, 0.412f, 1.00f);
        p.title_bg = ImVec4(0.062f, 0.070f, 0.086f, 1.00f);
        p.title_bg_active = ImVec4(0.110f, 0.155f, 0.215f, 1.00f);
        p.title_bg_collapsed = ImVec4(0.062f, 0.070f, 0.086f, 0.80f);
        p.scrollbar_bg = ImVec4(0.065f, 0.075f, 0.090f, 0.60f);
        p.scrollbar_grab = ImVec4(0.396f, 0.486f, 0.580f, 1.00f);
        p.scrollbar_grab_hovered = ImVec4(0.522f, 0.604f, 0.702f, 1.00f);
        p.scrollbar_grab_active = ImVec4(0.320f, 0.540f, 0.760f, 1.00f);
        p.check_mark = ImVec4(0.360f, 0.680f, 0.940f, 1.00f);
        p.slider_grab = ImVec4(0.320f, 0.620f, 0.880f, 1.00f);
        p.slider_grab_active = ImVec4(0.450f, 0.750f, 0.980f, 1.00f);
        p.button = ImVec4(0.224f, 0.282f, 0.349f, 1.00f);
        p.button_hovered = ImVec4(0.282f, 0.384f, 0.494f, 1.00f);
        p.button_active = ImVec4(0.200f, 0.357f, 0.510f, 1.00f);
        p.header = ImVec4(0.173f, 0.224f, 0.282f, 1.00f);
        p.header_hovered = ImVec4(0.227f, 0.294f, 0.380f, 1.00f);
        p.header_active = ImVec4(0.212f, 0.325f, 0.443f, 1.00f);
        p.separator = ImVec4(0.260f, 0.290f, 0.345f, 0.65f);
        p.separator_hovered = ImVec4(0.340f, 0.580f, 0.820f, 0.85f);
        p.separator_active = ImVec4(0.420f, 0.680f, 0.940f, 1.00f);
        p.resize_grip = ImVec4(0.300f, 0.340f, 0.410f, 0.45f);
        p.resize_grip_hovered = ImVec4(0.340f, 0.600f, 0.850f, 0.80f);
        p.resize_grip_active = ImVec4(0.420f, 0.700f, 0.960f, 1.00f);
        p.tab = ImVec4(0.153f, 0.200f, 0.259f, 1.00f);
        p.tab_hovered = ImVec4(0.231f, 0.314f, 0.408f, 1.00f);
        p.tab_selected = ImVec4(0.188f, 0.306f, 0.420f, 1.00f);
        p.tab_dimmed = ImVec4(0.105f, 0.118f, 0.142f, 1.00f);
        p.tab_dimmed_selected = ImVec4(0.165f, 0.260f, 0.370f, 1.00f);
        p.table_header_bg = ImVec4(0.140f, 0.156f, 0.186f, 1.00f);
        p.table_border_strong = ImVec4(0.260f, 0.290f, 0.350f, 0.85f);
        p.table_border_light = ImVec4(0.220f, 0.245f, 0.295f, 0.45f);
        p.table_row_bg = ImVec4(0.000f, 0.000f, 0.000f, 0.00f);
        p.table_row_bg_alt = ImVec4(1.000f, 1.000f, 1.000f, 0.03f);
        p.plot_histogram = ImVec4(0.320f, 0.620f, 0.880f, 1.00f);
        p.nav_highlight = ImVec4(0.420f, 0.700f, 0.960f, 1.00f);
        p.accent_text = ImVec4(0.460f, 0.760f, 0.980f, 1.00f);
        p.muted_text = ImVec4(0.725f, 0.776f, 0.839f, 1.00f);
        p.ok_text = ImVec4(0.360f, 0.860f, 0.540f, 1.00f);
        p.warn_text = ImVec4(0.960f, 0.730f, 0.280f, 1.00f);
        p.err_text = ImVec4(0.950f, 0.380f, 0.420f, 1.00f);
        p.native_text = ImVec4(0.540f, 0.820f, 0.980f, 1.00f);
        break;
    case OverlayTheme::HighContrast:
        p.window_border_size = 1.5f;
        p.child_border_size = 1.0f;
        p.text = ImVec4(1.000f, 1.000f, 1.000f, 1.00f);
        p.text_disabled = ImVec4(0.820f, 0.839f, 0.878f, 1.00f);
        p.window_bg = ImVec4(0.025f, 0.025f, 0.032f, 0.98f);
        p.child_bg = ImVec4(0.045f, 0.045f, 0.058f, 0.98f);
        p.popup_bg = ImVec4(0.035f, 0.035f, 0.048f, 0.99f);
        p.border = ImVec4(0.706f, 0.733f, 0.784f, 1.00f);
        p.frame_bg = ImVec4(0.137f, 0.149f, 0.188f, 1.00f);
        p.frame_bg_hovered = ImVec4(0.224f, 0.247f, 0.314f, 1.00f);
        p.frame_bg_active = ImVec4(0.329f, 0.271f, 0.133f, 1.00f);
        p.title_bg = ImVec4(0.020f, 0.020f, 0.028f, 1.00f);
        p.title_bg_active = ImVec4(0.140f, 0.110f, 0.020f, 1.00f);
        p.title_bg_collapsed = ImVec4(0.020f, 0.020f, 0.028f, 0.90f);
        p.scrollbar_bg = ImVec4(0.040f, 0.040f, 0.050f, 0.90f);
        p.scrollbar_grab = ImVec4(0.725f, 0.753f, 0.800f, 1.00f);
        p.scrollbar_grab_hovered = ImVec4(0.949f, 0.780f, 0.141f, 1.00f);
        p.scrollbar_grab_active = ImVec4(1.000f, 0.860f, 0.250f, 1.00f);
        p.check_mark = ImVec4(1.000f, 0.840f, 0.160f, 1.00f);
        p.slider_grab = ImVec4(1.000f, 0.800f, 0.120f, 1.00f);
        p.slider_grab_active = ImVec4(1.000f, 0.910f, 0.360f, 1.00f);
        p.button = ImVec4(0.235f, 0.259f, 0.306f, 1.00f);
        p.button_hovered = ImVec4(0.333f, 0.373f, 0.439f, 1.00f);
        p.button_active = ImVec4(0.412f, 0.318f, 0.071f, 1.00f);
        p.header = ImVec4(0.184f, 0.204f, 0.247f, 1.00f);
        p.header_hovered = ImVec4(0.271f, 0.306f, 0.380f, 1.00f);
        p.header_active = ImVec4(0.373f, 0.290f, 0.102f, 1.00f);
        p.separator = ImVec4(0.720f, 0.720f, 0.760f, 0.90f);
        p.separator_hovered = ImVec4(1.000f, 0.840f, 0.160f, 1.00f);
        p.separator_active = ImVec4(1.000f, 0.920f, 0.400f, 1.00f);
        p.resize_grip = ImVec4(0.780f, 0.780f, 0.820f, 0.75f);
        p.resize_grip_hovered = ImVec4(1.000f, 0.840f, 0.160f, 1.00f);
        p.resize_grip_active = ImVec4(1.000f, 0.920f, 0.400f, 1.00f);
        p.tab = ImVec4(0.141f, 0.161f, 0.204f, 1.00f);
        p.tab_hovered = ImVec4(0.271f, 0.306f, 0.380f, 1.00f);
        p.tab_selected = ImVec4(0.337f, 0.263f, 0.090f, 1.00f);
        p.tab_dimmed = ImVec4(0.080f, 0.080f, 0.100f, 1.00f);
        p.tab_dimmed_selected = ImVec4(0.380f, 0.290f, 0.030f, 1.00f);
        p.table_header_bg = ImVec4(0.130f, 0.130f, 0.160f, 1.00f);
        p.table_border_strong = ImVec4(0.880f, 0.880f, 0.920f, 0.95f);
        p.table_border_light = ImVec4(0.580f, 0.580f, 0.640f, 0.75f);
        p.table_row_bg = ImVec4(0.000f, 0.000f, 0.000f, 0.00f);
        p.table_row_bg_alt = ImVec4(1.000f, 1.000f, 1.000f, 0.06f);
        p.plot_histogram = ImVec4(1.000f, 0.800f, 0.120f, 1.00f);
        p.nav_highlight = ImVec4(1.000f, 0.860f, 0.200f, 1.00f);
        p.accent_text = ImVec4(1.000f, 0.860f, 0.240f, 1.00f);
        p.muted_text = ImVec4(0.820f, 0.839f, 0.878f, 1.00f);
        p.ok_text = ImVec4(0.450f, 1.000f, 0.580f, 1.00f);
        p.warn_text = ImVec4(1.000f, 0.820f, 0.250f, 1.00f);
        p.err_text = ImVec4(1.000f, 0.440f, 0.440f, 1.00f);
        p.native_text = ImVec4(0.520f, 0.880f, 1.000f, 1.00f);
        break;
    case OverlayTheme::ObsidianGold:
        p.window_rounding = 6.0f;
        p.child_rounding = 5.0f;
        p.frame_rounding = 4.0f;
        p.popup_rounding = 5.0f;
        p.scrollbar_rounding = 4.0f;
        p.grab_rounding = 3.0f;
        p.tab_rounding = 4.0f;
        p.window_border_size = 1.0f;
        p.child_border_size = 1.0f;
        p.window_padding = ImVec2(14.0f, 12.0f);
        p.frame_padding = ImVec2(9.0f, 6.0f);
        p.item_spacing = ImVec2(8.0f, 7.0f);
        p.item_inner_spacing = ImVec2(6.0f, 4.0f);
        p.text = ImVec4(0.935f, 0.925f, 0.900f, 1.00f);
        p.text_disabled = ImVec4(0.780f, 0.749f, 0.686f, 1.00f);
        p.window_bg = ImVec4(0.070f, 0.070f, 0.066f, 0.94f);
        p.child_bg = ImVec4(0.090f, 0.088f, 0.082f, 0.92f);
        p.popup_bg = ImVec4(0.082f, 0.080f, 0.075f, 0.98f);
        p.border = ImVec4(0.384f, 0.357f, 0.298f, 1.00f);
        p.frame_bg = ImVec4(0.169f, 0.161f, 0.145f, 1.00f);
        p.frame_bg_hovered = ImVec4(0.231f, 0.220f, 0.188f, 1.00f);
        p.frame_bg_active = ImVec4(0.302f, 0.259f, 0.188f, 1.00f);
        p.title_bg = ImVec4(0.058f, 0.056f, 0.052f, 1.00f);
        p.title_bg_active = ImVec4(0.115f, 0.105f, 0.082f, 1.00f);
        p.title_bg_collapsed = ImVec4(0.058f, 0.056f, 0.052f, 0.80f);
        p.scrollbar_bg = ImVec4(0.055f, 0.054f, 0.050f, 0.55f);
        p.scrollbar_grab = ImVec4(0.494f, 0.459f, 0.392f, 1.00f);
        p.scrollbar_grab_hovered = ImVec4(0.643f, 0.588f, 0.498f, 1.00f);
        p.scrollbar_grab_active = ImVec4(0.890f, 0.690f, 0.250f, 1.00f);
        p.check_mark = ImVec4(0.910f, 0.705f, 0.245f, 1.00f);
        p.slider_grab = ImVec4(0.890f, 0.680f, 0.230f, 1.00f);
        p.slider_grab_active = ImVec4(0.980f, 0.785f, 0.340f, 1.00f);
        p.button = ImVec4(0.271f, 0.255f, 0.216f, 1.00f);
        p.button_hovered = ImVec4(0.365f, 0.333f, 0.259f, 1.00f);
        p.button_active = ImVec4(0.380f, 0.286f, 0.137f, 1.00f);
        p.header = ImVec4(0.196f, 0.184f, 0.161f, 1.00f);
        p.header_hovered = ImVec4(0.278f, 0.255f, 0.204f, 1.00f);
        p.header_active = ImVec4(0.325f, 0.275f, 0.184f, 1.00f);
        p.separator = ImVec4(0.255f, 0.238f, 0.205f, 0.62f);
        p.separator_hovered = ImVec4(0.700f, 0.540f, 0.210f, 0.85f);
        p.separator_active = ImVec4(0.910f, 0.705f, 0.250f, 1.00f);
        p.resize_grip = ImVec4(0.340f, 0.310f, 0.245f, 0.45f);
        p.resize_grip_hovered = ImVec4(0.750f, 0.580f, 0.220f, 0.82f);
        p.resize_grip_active = ImVec4(0.920f, 0.720f, 0.260f, 1.00f);
        p.tab = ImVec4(0.176f, 0.165f, 0.145f, 1.00f);
        p.tab_hovered = ImVec4(0.275f, 0.247f, 0.200f, 1.00f);
        p.tab_selected = ImVec4(0.314f, 0.271f, 0.188f, 1.00f);
        p.tab_dimmed = ImVec4(0.095f, 0.092f, 0.085f, 1.00f);
        p.tab_dimmed_selected = ImVec4(0.225f, 0.185f, 0.105f, 1.00f);
        p.table_header_bg = ImVec4(0.125f, 0.120f, 0.110f, 1.00f);
        p.table_border_strong = ImVec4(0.265f, 0.245f, 0.205f, 0.85f);
        p.table_border_light = ImVec4(0.210f, 0.195f, 0.165f, 0.45f);
        p.table_row_bg = ImVec4(0.000f, 0.000f, 0.000f, 0.00f);
        p.table_row_bg_alt = ImVec4(1.000f, 0.960f, 0.860f, 0.03f);
        p.plot_histogram = ImVec4(0.890f, 0.680f, 0.230f, 1.00f);
        p.nav_highlight = ImVec4(0.920f, 0.720f, 0.260f, 1.00f);
        p.accent_text = ImVec4(0.930f, 0.735f, 0.295f, 1.00f);
        p.muted_text = ImVec4(0.780f, 0.749f, 0.686f, 1.00f);
        p.ok_text = ImVec4(0.420f, 0.850f, 0.540f, 1.00f);
        p.warn_text = ImVec4(0.960f, 0.750f, 0.280f, 1.00f);
        p.err_text = ImVec4(0.940f, 0.410f, 0.390f, 1.00f);
        p.native_text = ImVec4(0.560f, 0.800f, 0.960f, 1.00f);
        break;
    case OverlayTheme::CrimsonDark:
    default:
        // Official CDAL brand dark palette ("0xCD" / look A "Cursor", docs/brand/tokens.json + studio/app/src/app.css):
        // Cool ink surfaces (#0D1015 / #11151B), lifted controls with a crisp 1px edge,
        // small radii (4px / 3px), status colours only for status, and CDAL crimson (#F04B60 / #D7263D)
        // reserved for active navigation, selection indicators, and primary actions.
        p.window_rounding = 4.0f;
        p.child_rounding = 4.0f;
        p.frame_rounding = 3.0f;
        p.popup_rounding = 4.0f;
        p.scrollbar_rounding = 3.0f;
        p.grab_rounding = 3.0f;
        p.tab_rounding = 3.0f;
        p.window_border_size = 1.0f;
        p.child_border_size = 1.0f;
        p.window_padding = ImVec2(14.0f, 12.0f);
        p.frame_padding = ImVec2(8.0f, 5.0f);
        p.item_spacing = ImVec2(8.0f, 6.0f);
        p.item_inner_spacing = ImVec2(6.0f, 4.0f);
        p.text = ImVec4(0.945f, 0.949f, 0.957f, 1.00f);              // #F1F2F4
        p.text_disabled = ImVec4(0.686f, 0.722f, 0.776f, 1.00f);        // #AFB8C6
        p.window_bg = ImVec4(0.051f, 0.063f, 0.082f, 0.97f);         // #0D1015
        p.child_bg = ImVec4(0.067f, 0.082f, 0.106f, 0.96f);          // #11151B
        p.popup_bg = ImVec4(0.067f, 0.082f, 0.106f, 0.99f);          // #11151B
        p.border = ImVec4(0.302f, 0.345f, 0.408f, 1.00f);               // #4D5868
        p.frame_bg = ImVec4(0.125f, 0.153f, 0.192f, 1.00f);             // #202731
        p.frame_bg_hovered = ImVec4(0.188f, 0.235f, 0.298f, 1.00f);     // #303C4C
        p.frame_bg_active = ImVec4(0.212f, 0.259f, 0.325f, 1.00f);      // #364253
        p.title_bg = ImVec4(0.067f, 0.082f, 0.106f, 1.00f);          // #11151B
        p.title_bg_active = ImVec4(0.067f, 0.082f, 0.106f, 1.00f);   // #11151B
        p.title_bg_collapsed = ImVec4(0.051f, 0.063f, 0.082f, 0.90f);// #0D1015
        p.scrollbar_bg = ImVec4(0.051f, 0.063f, 0.082f, 0.65f);      // #0D1015
        p.scrollbar_grab = ImVec4(0.349f, 0.404f, 0.475f, 1.00f);       // #596779
        p.scrollbar_grab_hovered = ImVec4(0.463f, 0.525f, 0.600f, 1.00f);// #768699
        p.scrollbar_grab_active = ImVec4(0.941f, 0.294f, 0.376f, 1.00f); // #F04B60
        p.check_mark = ImVec4(0.941f, 0.294f, 0.376f, 1.00f);        // #F04B60
        p.slider_grab = ImVec4(0.941f, 0.294f, 0.376f, 1.00f);       // #F04B60
        p.slider_grab_active = ImVec4(0.843f, 0.149f, 0.239f, 1.00f);// #D7263D
        p.button = ImVec4(0.196f, 0.235f, 0.294f, 1.00f);               // #323C4B
        p.button_hovered = ImVec4(0.271f, 0.325f, 0.408f, 1.00f);       // #455368
        p.button_active = ImVec4(0.376f, 0.200f, 0.267f, 1.00f);        // #603344
        p.header = ImVec4(0.145f, 0.176f, 0.224f, 1.00f);               // #252D39
        p.header_hovered = ImVec4(0.204f, 0.247f, 0.314f, 1.00f);       // #343F50
        p.header_active = ImVec4(0.255f, 0.298f, 0.365f, 1.00f);        // #414C5D
        p.separator = ImVec4(0.137f, 0.157f, 0.192f, 1.00f);         // #232831
        p.separator_hovered = ImVec4(0.184f, 0.208f, 0.251f, 1.00f); // #2F3540
        p.separator_active = ImVec4(0.941f, 0.294f, 0.376f, 1.00f);  // #F04B60
        p.resize_grip = ImVec4(0.184f, 0.208f, 0.251f, 0.55f);       // #2F3540
        p.resize_grip_hovered = ImVec4(0.941f, 0.294f, 0.376f, 0.85f);
        p.resize_grip_active = ImVec4(0.843f, 0.149f, 0.239f, 1.00f);
        p.tab = ImVec4(0.129f, 0.157f, 0.200f, 1.00f);                  // #212833
        p.tab_hovered = ImVec4(0.208f, 0.259f, 0.325f, 1.00f);          // #354253
        p.tab_selected = ImVec4(0.239f, 0.275f, 0.337f, 1.00f);         // #3D4656
        p.tab_dimmed = ImVec4(0.051f, 0.063f, 0.082f, 1.00f);        // #0D1015
        p.tab_dimmed_selected = ImVec4(0.110f, 0.129f, 0.161f, 1.00f);
        p.table_header_bg = ImVec4(0.090f, 0.106f, 0.133f, 1.00f);   // #171B22
        p.table_border_strong = ImVec4(0.165f, 0.184f, 0.220f, 1.00f);
        p.table_border_light = ImVec4(0.137f, 0.157f, 0.192f, 0.70f);
        p.table_row_bg = ImVec4(0.000f, 0.000f, 0.000f, 0.00f);
        p.table_row_bg_alt = ImVec4(1.000f, 1.000f, 1.000f, 0.02f);
        p.plot_histogram = ImVec4(0.941f, 0.294f, 0.376f, 1.00f);    // #F04B60
        p.nav_highlight = ImVec4(0.941f, 0.294f, 0.376f, 1.00f);     // #F04B60
        p.accent_text = ImVec4(0.941f, 0.294f, 0.376f, 1.00f);       // #F04B60
        p.muted_text = ImVec4(0.690f, 0.729f, 0.788f, 1.00f);           // #B0BAC9
        p.ok_text = ImVec4(0.424f, 0.753f, 0.541f, 1.00f);           // #6CC08A
        p.warn_text = ImVec4(0.851f, 0.663f, 0.169f, 1.00f);         // #D9A92B
        p.err_text = ImVec4(0.941f, 0.478f, 0.416f, 1.00f);          // #F07A6A
        p.native_text = ImVec4(0.627f, 0.655f, 0.698f, 1.00f);       // #A0A7B2
        break;
    }
    return p;
}

inline float clamp_ui_scale(float s) noexcept {
    if (!std::isfinite(s) || s <= 0.0f) return 1.0f;
    return std::clamp(s, 0.85f, 2.0f);
}

inline float resolve_ui_scale(int configured_pct, UINT dpi, float viewport_h) noexcept {
    if (configured_pct >= 85 && configured_pct <= 175) {
        return static_cast<float>(configured_pct) / 100.0f;
    }
    const float dpi_scale = (dpi > 0u) ? (static_cast<float>(dpi) / 96.0f) : 1.0f;
    const float res_scale = (std::isfinite(viewport_h) && viewport_h > 0.0f)
        ? (1.0f + (viewport_h / 1080.0f - 1.0f) * 0.75f)
        : 1.0f;
    const float raw = (std::max)(dpi_scale, res_scale);
    const float snapped = std::round(raw * 20.0f) / 20.0f;
    return std::clamp(snapped, 0.85f, 2.0f);
}

inline int ui_font_pixel_size(float ui_scale) noexcept {
    const float px = std::round(16.0f * clamp_ui_scale(ui_scale));
    return static_cast<int>(std::clamp(px, 13.0f, 32.0f));
}

inline UINT get_window_dpi_safe(HWND hwnd) noexcept {
    using GetDpiForWindowFn = UINT (WINAPI*)(HWND);
    static GetDpiForWindowFn fn = []() -> GetDpiForWindowFn {
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        if (!u32) return nullptr;
        return reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(u32, "GetDpiForWindow"));
    }();
    if (fn && hwnd) {
        const UINT dpi = fn(hwnd);
        if (dpi >= 48u && dpi <= 480u) return dpi;
    }
    return 96u;
}

inline WindowGeometry default_window_geometry(float vw, float vh, float ui_scale) noexcept {
    const float s = clamp_ui_scale(ui_scale);
    const float safe_w = (std::isfinite(vw) && vw > 0.0f) ? vw : 1920.0f;
    const float safe_h = (std::isfinite(vh) && vh > 0.0f) ? vh : 1080.0f;
    const float w = (std::min)(1160.0f * s, (std::max)((std::min)(420.0f, safe_w), safe_w * 0.82f));
    const float h = (std::min)(720.0f * s, (std::max)((std::min)(300.0f, safe_h), safe_h * 0.84f));
    const float x = (std::max)(0.0f, (safe_w - w) * 0.5f);
    const float y = (std::max)(0.0f, (safe_h - h) * 0.5f);
    return {true, x, y, w, h};
}

inline WindowGeometry default_solo_drawer_geometry(float vw, float vh, float ui_scale, int slot_index = 0) noexcept {
    const float s = clamp_ui_scale(ui_scale);
    const float safe_w = (std::isfinite(vw) && vw > 0.0f) ? vw : 1920.0f;
    const float safe_h = (std::isfinite(vh) && vh > 0.0f) ? vh : 1080.0f;
    const float margin = std::round(24.0f * s);
    const float w = (std::min)(std::round(440.0f * s), (std::max)((std::min)(320.0f, safe_w), safe_w * 0.38f));
    const float h = (std::min)((std::max)(std::round(460.0f * s), safe_h * 0.78f), (std::max)(240.0f, safe_h - margin * 2.0f));
    const float stagger = static_cast<float>((slot_index % 4) * 32) * s;
    const float x = std::clamp(safe_w - w - margin - stagger, 0.0f, (std::max)(0.0f, safe_w - w));
    const float y = std::clamp((safe_h - h) * 0.5f, 0.0f, (std::max)(0.0f, safe_h - h));
    return {true, x, y, w, h};
}

inline WindowGeometry clamp_window_geometry(WindowGeometry g, float vw, float vh, float ui_scale) noexcept {
    const float safe_w = (std::isfinite(vw) && vw > 0.0f) ? vw : 1920.0f;
    const float safe_h = (std::isfinite(vh) && vh > 0.0f) ? vh : 1080.0f;
    if (!g.valid || !std::isfinite(g.x) || !std::isfinite(g.y) ||
        !std::isfinite(g.w) || !std::isfinite(g.h) || g.w < 260.0f || g.h < 180.0f) {
        return default_window_geometry(safe_w, safe_h, ui_scale);
    }
    const float min_w = (std::min)(360.0f, safe_w);
    const float min_h = (std::min)(240.0f, safe_h);
    g.w = std::clamp(g.w, min_w, safe_w);
    g.h = std::clamp(g.h, min_h, safe_h);
    g.x = std::clamp(g.x, 0.0f, (std::max)(0.0f, safe_w - g.w));
    g.y = std::clamp(g.y, 0.0f, (std::max)(0.0f, safe_h - g.h));
    g.valid = true;
    return g;
}

inline ImGuiCol map_overlay_style_color(int kind) noexcept {
    switch (kind) {
    case 1: return ImGuiCol_Button;
    case 2: return ImGuiCol_ChildBg;
    case 3: return ImGuiCol_FrameBg;
    case 4: return ImGuiCol_Header;
    case 5: return ImGuiCol_TextDisabled;
    case 6: return ImGuiCol_ButtonHovered;
    case 7: return ImGuiCol_ButtonActive;
    case 8: return ImGuiCol_HeaderHovered;
    case 9: return ImGuiCol_HeaderActive;
    case 10: return ImGuiCol_Border;
    case 11: return ImGuiCol_WindowBg;
    case 12: return ImGuiCol_TitleBgActive;
    case 13: return ImGuiCol_CheckMark;
    case 14: return ImGuiCol_SliderGrab;
    case 15: return ImGuiCol_SliderGrabActive;
    case 16: return ImGuiCol_Tab;
    case 17: return ImGuiCol_TabHovered;
    case 18: return ImGuiCol_TabSelected;
    case kOverlayColorTitleBg: return ImGuiCol_TitleBg;
    case kOverlayColorFrameBgHovered: return ImGuiCol_FrameBgHovered;
    case kOverlayColorFrameBgActive: return ImGuiCol_FrameBgActive;
    case kOverlayColorPopupBg: return ImGuiCol_PopupBg;
    case kOverlayColorSeparator: return ImGuiCol_Separator;
    case kOverlayColorPlotHistogram: return ImGuiCol_PlotHistogram;
    default: return ImGuiCol_Text;
    }
}

inline ImGuiStyleVar map_overlay_style_var(int kind) noexcept {
    switch (static_cast<OverlayStyleVar>(kind)) {
    case OverlayStyleVar::WindowRounding: return ImGuiStyleVar_WindowRounding;
    case OverlayStyleVar::ChildRounding: return ImGuiStyleVar_ChildRounding;
    case OverlayStyleVar::FrameRounding: return ImGuiStyleVar_FrameRounding;
    case OverlayStyleVar::PopupRounding: return ImGuiStyleVar_PopupRounding;
    case OverlayStyleVar::GrabRounding: return ImGuiStyleVar_GrabRounding;
    case OverlayStyleVar::TabRounding: return ImGuiStyleVar_TabRounding;
    case OverlayStyleVar::ScrollbarRounding: return ImGuiStyleVar_ScrollbarRounding;
    case OverlayStyleVar::WindowBorderSize: return ImGuiStyleVar_WindowBorderSize;
    case OverlayStyleVar::ChildBorderSize: return ImGuiStyleVar_ChildBorderSize;
    case OverlayStyleVar::FrameBorderSize: return ImGuiStyleVar_FrameBorderSize;
    case OverlayStyleVar::WindowPadding: return ImGuiStyleVar_WindowPadding;
    case OverlayStyleVar::FramePadding: return ImGuiStyleVar_FramePadding;
    case OverlayStyleVar::ItemSpacing: return ImGuiStyleVar_ItemSpacing;
    default: return ImGuiStyleVar_FrameRounding;
    }
}

// Idempotent style application for BSX-owned ImGui contexts (DX12 and Detached D3D11).
// Assigns every metric from base constants * ui_scale so repeated live updates never compound.
inline void apply_bsx_style(ImGuiStyle& st, OverlayTheme theme, float ui_scale = 1.0f, float bg_alpha = 0.96f) noexcept {
    const BsxPalette p = bsx_palette(theme);
    const float s = clamp_ui_scale(ui_scale);
    const float alpha = std::isfinite(bg_alpha) ? std::clamp(bg_alpha, 0.20f, 1.0f) : 0.96f;

    st.WindowRounding = std::round(p.window_rounding * s);
    st.ChildRounding = std::round(p.child_rounding * s);
    st.FrameRounding = std::round(p.frame_rounding * s);
    st.PopupRounding = std::round(p.popup_rounding * s);
    st.ScrollbarRounding = std::round(p.scrollbar_rounding * s);
    st.GrabRounding = std::round(p.grab_rounding * s);
    st.TabRounding = std::round(p.tab_rounding * s);
    st.WindowBorderSize = p.window_border_size;
    st.ChildBorderSize = p.child_border_size;
    st.FrameBorderSize = p.frame_border_size;
    st.WindowPadding = ImVec2(std::round(p.window_padding.x * s), std::round(p.window_padding.y * s));
    st.FramePadding = ImVec2(std::round(p.frame_padding.x * s), std::round(p.frame_padding.y * s));
    st.ItemSpacing = ImVec2(std::round(p.item_spacing.x * s), std::round(p.item_spacing.y * s));
    st.ItemInnerSpacing = ImVec2(std::round(p.item_inner_spacing.x * s), std::round(p.item_inner_spacing.y * s));
    st.ScrollbarSize = std::round(p.scrollbar_size * s);
    st.GrabMinSize = std::round(p.grab_min_size * s);

    auto* c = st.Colors;
    c[ImGuiCol_Text] = p.text;
    c[ImGuiCol_TextDisabled] = p.text_disabled;
    c[ImGuiCol_WindowBg] = ImVec4(p.window_bg.x, p.window_bg.y, p.window_bg.z, alpha);
    c[ImGuiCol_ChildBg] = ImVec4(p.child_bg.x, p.child_bg.y, p.child_bg.z, alpha * 0.98f);
    c[ImGuiCol_PopupBg] = p.popup_bg;
    c[ImGuiCol_Border] = p.border;
    c[ImGuiCol_FrameBg] = p.frame_bg;
    c[ImGuiCol_FrameBgHovered] = p.frame_bg_hovered;
    c[ImGuiCol_FrameBgActive] = p.frame_bg_active;
    c[ImGuiCol_TitleBg] = p.title_bg;
    c[ImGuiCol_TitleBgActive] = p.title_bg_active;
    c[ImGuiCol_TitleBgCollapsed] = p.title_bg_collapsed;
    c[ImGuiCol_ScrollbarBg] = p.scrollbar_bg;
    c[ImGuiCol_ScrollbarGrab] = p.scrollbar_grab;
    c[ImGuiCol_ScrollbarGrabHovered] = p.scrollbar_grab_hovered;
    c[ImGuiCol_ScrollbarGrabActive] = p.scrollbar_grab_active;
    c[ImGuiCol_CheckMark] = p.check_mark;
    c[ImGuiCol_SliderGrab] = p.slider_grab;
    c[ImGuiCol_SliderGrabActive] = p.slider_grab_active;
    c[ImGuiCol_Button] = p.button;
    c[ImGuiCol_ButtonHovered] = p.button_hovered;
    c[ImGuiCol_ButtonActive] = p.button_active;
    c[ImGuiCol_Header] = p.header;
    c[ImGuiCol_HeaderHovered] = p.header_hovered;
    c[ImGuiCol_HeaderActive] = p.header_active;
    c[ImGuiCol_Separator] = p.separator;
    c[ImGuiCol_SeparatorHovered] = p.separator_hovered;
    c[ImGuiCol_SeparatorActive] = p.separator_active;
    c[ImGuiCol_ResizeGrip] = p.resize_grip;
    c[ImGuiCol_ResizeGripHovered] = p.resize_grip_hovered;
    c[ImGuiCol_ResizeGripActive] = p.resize_grip_active;
    c[ImGuiCol_Tab] = p.tab;
    c[ImGuiCol_TabHovered] = p.tab_hovered;
    c[ImGuiCol_TabSelected] = p.tab_selected;
    c[ImGuiCol_TabDimmed] = p.tab_dimmed;
    c[ImGuiCol_TabDimmedSelected] = p.tab_dimmed_selected;
    c[ImGuiCol_TableHeaderBg] = p.table_header_bg;
    c[ImGuiCol_TableBorderStrong] = p.table_border_strong;
    c[ImGuiCol_TableBorderLight] = p.table_border_light;
    c[ImGuiCol_TableRowBg] = p.table_row_bg;
    c[ImGuiCol_TableRowBgAlt] = p.table_row_bg_alt;
    c[ImGuiCol_PlotHistogram] = p.plot_histogram;
    c[ImGuiCol_NavHighlight] = p.nav_highlight;
}

// RAII style guard for ReShade's shared ImGui context (imgui_function_table_19191 or mock table).
// Pushes the full BSX palette and rounding/padding vars with null-checks and pops exact counts.
template <typename ImGuiTable>
class ScopedReShadeTheme {
public:
    ScopedReShadeTheme(const ImGuiTable* tbl, OverlayTheme theme,
                       float ui_scale = 1.0f, float bg_alpha = 0.96f) noexcept
        : table_(tbl) {
        if (!table_) return;
        const BsxPalette p = bsx_palette(theme);
        const float s = clamp_ui_scale(ui_scale);
        const float alpha = std::isfinite(bg_alpha) ? std::clamp(bg_alpha, 0.20f, 1.0f) : 0.96f;

        if (table_->PushStyleColor2 && table_->PopStyleColor) {
            auto push_c = [&](ImGuiCol idx, const ImVec4& col) noexcept {
                table_->PushStyleColor2(idx, col);
                ++colors_pushed_;
            };
            push_c(ImGuiCol_Text, p.text);
            push_c(ImGuiCol_TextDisabled, p.text_disabled);
            push_c(ImGuiCol_WindowBg, ImVec4(p.window_bg.x, p.window_bg.y, p.window_bg.z, alpha));
            push_c(ImGuiCol_ChildBg, ImVec4(p.child_bg.x, p.child_bg.y, p.child_bg.z, alpha * 0.98f));
            push_c(ImGuiCol_PopupBg, p.popup_bg);
            push_c(ImGuiCol_Border, p.border);
            push_c(ImGuiCol_FrameBg, p.frame_bg);
            push_c(ImGuiCol_FrameBgHovered, p.frame_bg_hovered);
            push_c(ImGuiCol_FrameBgActive, p.frame_bg_active);
            push_c(ImGuiCol_TitleBg, p.title_bg);
            push_c(ImGuiCol_TitleBgActive, p.title_bg_active);
            push_c(ImGuiCol_TitleBgCollapsed, p.title_bg_collapsed);
            push_c(ImGuiCol_ScrollbarBg, p.scrollbar_bg);
            push_c(ImGuiCol_ScrollbarGrab, p.scrollbar_grab);
            push_c(ImGuiCol_ScrollbarGrabHovered, p.scrollbar_grab_hovered);
            push_c(ImGuiCol_ScrollbarGrabActive, p.scrollbar_grab_active);
            push_c(ImGuiCol_CheckMark, p.check_mark);
            push_c(ImGuiCol_SliderGrab, p.slider_grab);
            push_c(ImGuiCol_SliderGrabActive, p.slider_grab_active);
            push_c(ImGuiCol_Button, p.button);
            push_c(ImGuiCol_ButtonHovered, p.button_hovered);
            push_c(ImGuiCol_ButtonActive, p.button_active);
            push_c(ImGuiCol_Header, p.header);
            push_c(ImGuiCol_HeaderHovered, p.header_hovered);
            push_c(ImGuiCol_HeaderActive, p.header_active);
            push_c(ImGuiCol_Separator, p.separator);
            push_c(ImGuiCol_SeparatorHovered, p.separator_hovered);
            push_c(ImGuiCol_SeparatorActive, p.separator_active);
            push_c(ImGuiCol_ResizeGrip, p.resize_grip);
            push_c(ImGuiCol_ResizeGripHovered, p.resize_grip_hovered);
            push_c(ImGuiCol_ResizeGripActive, p.resize_grip_active);
            push_c(ImGuiCol_Tab, p.tab);
            push_c(ImGuiCol_TabHovered, p.tab_hovered);
            push_c(ImGuiCol_TabSelected, p.tab_selected);
            push_c(ImGuiCol_TabDimmed, p.tab_dimmed);
            push_c(ImGuiCol_TabDimmedSelected, p.tab_dimmed_selected);
            push_c(ImGuiCol_TableHeaderBg, p.table_header_bg);
            push_c(ImGuiCol_TableBorderStrong, p.table_border_strong);
            push_c(ImGuiCol_TableBorderLight, p.table_border_light);
            push_c(ImGuiCol_TableRowBg, p.table_row_bg);
            push_c(ImGuiCol_TableRowBgAlt, p.table_row_bg_alt);
            push_c(ImGuiCol_PlotHistogram, p.plot_histogram);
            push_c(ImGuiCol_NavHighlight, p.nav_highlight);
        }

        if (table_->PopStyleVar) {
            if (table_->PushStyleVar) {
                auto push_f = [&](ImGuiStyleVar idx, float val) noexcept {
                    table_->PushStyleVar(idx, val);
                    ++vars_pushed_;
                };
                push_f(ImGuiStyleVar_WindowRounding, std::round(p.window_rounding * s));
                push_f(ImGuiStyleVar_ChildRounding, std::round(p.child_rounding * s));
                push_f(ImGuiStyleVar_FrameRounding, std::round(p.frame_rounding * s));
                push_f(ImGuiStyleVar_PopupRounding, std::round(p.popup_rounding * s));
                push_f(ImGuiStyleVar_ScrollbarRounding, std::round(p.scrollbar_rounding * s));
                push_f(ImGuiStyleVar_GrabRounding, std::round(p.grab_rounding * s));
                push_f(ImGuiStyleVar_TabRounding, std::round(p.tab_rounding * s));
                push_f(ImGuiStyleVar_WindowBorderSize, p.window_border_size);
                push_f(ImGuiStyleVar_ChildBorderSize, p.child_border_size);
                push_f(ImGuiStyleVar_FrameBorderSize, p.frame_border_size);
                push_f(ImGuiStyleVar_ScrollbarSize, std::round(p.scrollbar_size * s));
                push_f(ImGuiStyleVar_GrabMinSize, std::round(p.grab_min_size * s));
            }
            if (table_->PushStyleVar2) {
                auto push_v = [&](ImGuiStyleVar idx, const ImVec2& val) noexcept {
                    table_->PushStyleVar2(idx, val);
                    ++vars_pushed_;
                };
                push_v(ImGuiStyleVar_WindowPadding,
                       ImVec2(std::round(p.window_padding.x * s), std::round(p.window_padding.y * s)));
                push_v(ImGuiStyleVar_FramePadding,
                       ImVec2(std::round(p.frame_padding.x * s), std::round(p.frame_padding.y * s)));
                push_v(ImGuiStyleVar_ItemSpacing,
                       ImVec2(std::round(p.item_spacing.x * s), std::round(p.item_spacing.y * s)));
                push_v(ImGuiStyleVar_ItemInnerSpacing,
                       ImVec2(std::round(p.item_inner_spacing.x * s), std::round(p.item_inner_spacing.y * s)));
            }
        }
    }

    ~ScopedReShadeTheme() noexcept {
        if (!table_) return;
        if (vars_pushed_ > 0 && table_->PopStyleVar) {
            table_->PopStyleVar(vars_pushed_);
        }
        if (colors_pushed_ > 0 && table_->PopStyleColor) {
            table_->PopStyleColor(colors_pushed_);
        }
    }

    ScopedReShadeTheme(const ScopedReShadeTheme&) = delete;
    ScopedReShadeTheme& operator=(const ScopedReShadeTheme&) = delete;

    int colors_pushed() const noexcept { return colors_pushed_; }
    int vars_pushed() const noexcept { return vars_pushed_; }

private:
    const ImGuiTable* table_ = nullptr;
    int colors_pushed_ = 0;
    int vars_pushed_ = 0;
};

// Render the official CDAL 0xCD brand lockup ("cd" + crimson block cursor in a light tile,
// followed by "cdal / bsx" in lowercase, docs/brand/README.md) with zero shadows or gradients.
// Shared by Detached, DX12 and the offscreen designer. Keep all geometry relative to
// the active font so a player's display scale also scales the artwork.
inline void draw_player_header(void* title_font, const char* title, const char* caption, const char* emblem,
                               const float* accent) {
    const auto name = shape_imgui_text(title);
    const auto sub = shape_imgui_text(caption);
    const std::string_view mark(emblem);
    const float s = ImGui::GetFontSize() / 16.0f;
    const auto p = ImGui::GetCursorScreenPos();
    const float w = (std::max)(1.0f, ImGui::GetContentRegionAvail().x);
    const float h = (caption[0] ? 64.0f : 52.0f) * s;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec4 ink(accent[0], accent[1], accent[2], 1.0f);
    const auto col = ImGui::GetColorU32(ink);
    const auto wash = ImGui::GetColorU32(ImVec4(ink.x, ink.y, ink.z, 0.13f));
    const auto clear = ImGui::GetColorU32(ImVec4(ink.x, ink.y, ink.z, 0.015f));
    dl->PushClipRect(p, {p.x + w, p.y + h}, true);
    dl->AddRectFilledMultiColor(p, {p.x + w, p.y + h}, wash, clear, clear, wash);
    dl->AddRectFilled(p, {p.x + 3*s, p.y + h}, col);
    const ImVec2 c(p.x + 31*s, p.y + h/2);
    auto at = [&](float x, float y) { return ImVec2(c.x + x*s, c.y + y*s); };
    if (mark == "camera") {
        dl->AddRect(at(-14,-9), at(14,11), col, 3*s, 0, 2*s);
        dl->AddCircle(at(0,1), 6*s, col, 24, 2*s);
        dl->AddLine(at(-6,-12), at(6,-12), col, 2*s);
        dl->AddCircleFilled(at(10,-5), 1.4f*s, col);
    } else if (mark == "compass") {
        dl->AddCircle(c, 13*s, col, 40, 1.6f*s);
        dl->AddTriangleFilled(at(7,-9), at(2,3), at(-3,-2), col);
        dl->AddTriangle(at(-7,9), at(2,3), at(-3,-2), col, 1.4f*s);
    } else if (mark == "spark") {
        dl->AddQuadFilled(at(0,-15), at(4,0), at(0,15), at(-4,0), col);
        dl->AddQuadFilled(at(-14,0), at(0,-4), at(14,0), at(0,4), col);
        dl->AddCircleFilled(at(9,-9), 2*s, col);
    } else {
        for (int i = -1; i <= 1; ++i) {
            const float y = i * 8.0f;
            dl->AddLine(at(-12,y), at(12,y), col, 1.8f*s);
            dl->AddCircleFilled(at(i == 0 ? 6.0f : -5.0f,y), 3.2f*s, col);
        }
    }
    const float x = p.x + 58*s;
    if (x < p.x + w) {
        const std::string_view text(name.c_str());
        const bool latin = std::all_of(text.begin(), text.end(), [](unsigned char ch) { return ch < 128; });
        ImFont* f = latin && title_font ? static_cast<ImFont*>(title_font) : ImGui::GetFont();
        float px = latin && title_font ? f->FontSize : ImGui::GetFontSize();
        const float tw = f->CalcTextSizeA(px, FLT_MAX, 0, name.c_str()).x;
        if (tw > w - 68*s) px = (std::max)(16*s, px * (w - 68*s) / tw);
        dl->AddText(f, px, {x, c.y - px/2 - (caption[0] ? 10*s : 0)}, ImGui::GetColorU32(ImGuiCol_Text), name.c_str());
        if (caption[0]) dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), {x, c.y + 3*s}, ImGui::GetColorU32(ImGuiCol_TextDisabled), sub.c_str());
    }
    dl->PopClipRect();
    ImGui::Dummy({w,h});
}

inline void draw_cdal_brand_header(float ui_scale, const char* version_hint = nullptr, const char* wordmark = nullptr) noexcept {
    const float s = clamp_ui_scale(ui_scale);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (!dl) return;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float tile = std::round(22.0f * s);
    const float rx = std::round(3.0f * s);
    const ImU32 col_tile = IM_COL32(0xF1, 0xF2, 0xF4, 0xFF);
    const ImU32 col_ink_dark = IM_COL32(0x0D, 0x10, 0x15, 0xFF);
    const ImU32 col_primary = IM_COL32(0xF0, 0x4B, 0x60, 0xFF);
    const ImU32 col_word = IM_COL32(0xF1, 0xF2, 0xF4, 0xFF);
    const ImU32 col_slash = IM_COL32(0x8A, 0x91, 0x9C, 0xFF);
    const ImU32 col_muted = IM_COL32(0xA0, 0xA7, 0xB2, 0xFF);
    const ImU32 col_rule = IM_COL32(0x23, 0x28, 0x31, 0xFF);

    const float avail_w = ImGui::GetContentRegionAvail().x;
    // 0xCD mark tile (#F1F2F4 with #0D1015 "cd" and #F04B60 block cursor)
    const ImVec2 tile_min = p0;
    const ImVec2 tile_max(p0.x + tile, p0.y + tile);
    dl->AddRectFilled(tile_min, tile_max, col_tile, rx);
    ImFont* font = ImGui::GetFont();
    const float tile_font_px = std::round(11.5f * s);
    const ImVec2 cd_sz = font ? font->CalcTextSizeA(tile_font_px, FLT_MAX, 0.0f, "cd") : ImVec2(10.0f * s, tile_font_px);
    const float cur_w = (std::max)(2.0f, std::round(2.8f * s));
    const float cur_h = (std::max)(6.0f, std::round(9.5f * s));
    const float inner_w = cd_sz.x + std::round(1.5f * s) + cur_w;
    const float text_x = p0.x + (tile - inner_w) * 0.5f;
    const float text_y = p0.y + (tile - cd_sz.y) * 0.5f - 0.5f;
    if (font) {
        dl->AddText(font, tile_font_px, ImVec2(text_x, text_y), col_ink_dark, "cd");
    }
    const float cur_x = text_x + cd_sz.x + std::round(1.5f * s);
    const float cur_y = p0.y + (tile - cur_h) * 0.5f;
    dl->AddRectFilled(ImVec2(cur_x, cur_y), ImVec2(cur_x + cur_w, cur_y + cur_h), col_primary);

    // Lowercase lockup: "cdal / bsx"
    const float word_px = std::round(15.5f * s);
    float x = tile_max.x + std::round(9.0f * s);
    const float word_y = p0.y + (tile - word_px) * 0.5f;
    if (font && wordmark && *wordmark) {
        dl->AddText(font, word_px, ImVec2(x, word_y), col_word, wordmark);
    } else if (font) {
        dl->AddText(font, word_px, ImVec2(x, word_y), col_word, "cdal");
        x += font->CalcTextSizeA(word_px, FLT_MAX, 0.0f, "cdal").x + std::round(6.0f * s);
        dl->AddText(font, word_px, ImVec2(x, word_y), col_slash, "/");
        x += font->CalcTextSizeA(word_px, FLT_MAX, 0.0f, "/").x + std::round(6.0f * s);
        dl->AddText(font, word_px, ImVec2(x, word_y), col_word, "bsx");
        if (version_hint && version_hint[0]) {
            const float hint_px = std::round(12.0f * s);
            const ImVec2 hsz = font->CalcTextSizeA(hint_px, FLT_MAX, 0.0f, version_hint);
            const float hx = p0.x + avail_w - hsz.x;
            if (hx > x + std::round(48.0f * s)) {
                dl->AddText(font, hint_px, ImVec2(hx, p0.y + (tile - hsz.y) * 0.5f), col_muted, version_hint);
            }
        }
    }
    const float line_y = tile_max.y + std::round(6.0f * s);
    dl->AddLine(ImVec2(p0.x, line_y), ImVec2(p0.x + (std::max)(avail_w, tile + 120.0f * s), line_y), col_rule, 1.0f);
    ImGui::Dummy(ImVec2((std::max)(avail_w, 1.0f), tile + std::round(10.0f * s)));
}

} // namespace bsx::overlay
