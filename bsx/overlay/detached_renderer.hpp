// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <bsx/bsx.h>
#include <Windows.h>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>

namespace bsx::overlay {
struct App;

// Distinct name avoids colliding with model.hpp's OverlayBackend across parallel branches.
enum class DetachedBackendChoice {
    Auto,
    Detached,
    Dx12,
    Reshade
};

inline DetachedBackendChoice parse_detached_backend_choice(std::string_view value) noexcept {
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t' ||
                              value.front() == '\r' || value.front() == '\n')) {
        value.remove_prefix(1);
    }
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t' ||
                              value.back() == '\r' || value.back() == '\n')) {
        value.remove_suffix(1);
    }
    std::string lower;
    lower.reserve(value.size());
    for (unsigned char c : value) {
        lower.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : static_cast<char>(c));
    }
    if (lower == "detached" || lower == "dcomp" || lower == "directcomposition") {
        return DetachedBackendChoice::Detached;
    }
    if (lower == "dx12" || lower == "d3d12" || lower == "dxgi") {
        return DetachedBackendChoice::Dx12;
    }
    if (lower == "reshade") {
        return DetachedBackendChoice::Reshade;
    }
    return DetachedBackendChoice::Auto;
}

inline const char* detached_backend_choice_name(DetachedBackendChoice backend) noexcept {
    switch (backend) {
    case DetachedBackendChoice::Detached: return "detached";
    case DetachedBackendChoice::Dx12: return "dx12";
    case DetachedBackendChoice::Reshade: return "reshade";
    case DetachedBackendChoice::Auto:
    default: return "auto";
    }
}

std::string read_overlay_ini_key(const bsx_interface& api, std::string_view key);

inline DetachedBackendChoice read_detached_backend_choice(const bsx_interface& api) {
    constexpr const char* kMissing = "\x01__bsx_missing__";
    if (api.config_string) {
        char buf[32]{};
        const auto n = api.config_string(api.self, "Overlay", "Backend", kMissing, buf, sizeof buf);
        if (n <= sizeof buf && std::string_view(buf) != kMissing) {
            return parse_detached_backend_choice(buf);
        }
    }
    const std::string fallback = read_overlay_ini_key(api, "Backend");
    if (!fallback.empty()) {
        return parse_detached_backend_choice(fallback);
    }
    return DetachedBackendChoice::Auto;
}

// Start the Detached DirectComposition backend on a dedicated thread.
// Zero DXGI/DX12/ID-76 hooks; resolves System32 d3d11.dll and dcomp.dll dynamically.
// Returns true once active and registered on game_hwnd via BSX.WindowInput/1;
// returns false without disabling App when preflight/DWM/D3D11/DComp is unavailable
// so Backend=auto can fall back cleanly to ReShade or DX12.
bool start_detached_renderer(App& a, HMODULE module);

// Non-blocking notification from App::frame() to wake DetachedOverlayThread when
// overlay surfaces are active or transitioning back to idle.
void detached_renderer_frame(App& a);

// Non-blocking notification when the user explicitly toggles the overlay or a solo
// drawer open. Clears any stale focus_lost latch while the target window is foreground,
// requests an immediate Z-order/DComp sync, and wakes DetachedOverlayThread.
void detached_renderer_notify_user_open(App& a);

// Stop DetachedOverlayThread cleanly and release all D3D11/DComp/Win32 resources.
// Must not be called while holding a.mutex.
void detached_renderer_shutdown(App& a);

// True while the detached DirectComposition backend is active for App.
bool detached_renderer_active(const App& a) noexcept;

// Optional test/diagnostic hooks for offline unit tests (untouched in production).
struct DetachedTestConfig {
    bool (*is_dwm_enabled)() = nullptr;
    HWND (*foreground_window)() = nullptr;
    bool (*is_iconic)(HWND) = nullptr;
    bool (*is_exclusive_fullscreen)() = nullptr;
    bool force_warp = false;
    bool simulate_d3d11_failure = false;
    bool simulate_dcomp_failure = false;
    bool simulate_swapchain_failure = false;
};

struct DetachedDiagnostics {
    HWND overlay_hwnd = nullptr;
    HWND target_hwnd = nullptr;
    int rect_x = 0, rect_y = 0;
    int rect_width = 0, rect_height = 0;
    uint32_t swap_width = 0, swap_height = 0;
    bool visible = false;
    bool using_warp = false;
    bool font_mouse_cursor_valid = false;
    bool exclusive_fullscreen = false;
    int32_t last_present_hr = 0;
    uint64_t rendered_frames = 0;
    uint64_t resize_count = 0;
    uint64_t device_recoveries = 0;
    size_t uploaded_textures = 0;
};

void set_detached_test_config_for_tests(const DetachedTestConfig* cfg) noexcept;
bool detached_renderer_diagnostics(const App& a, DetachedDiagnostics& out) noexcept;
bool detached_renderer_inject_device_removed_for_tests(App& a) noexcept;
void detached_renderer_wake_for_tests(App& a) noexcept;
} // namespace bsx::overlay
