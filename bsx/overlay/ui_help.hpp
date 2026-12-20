// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "bidi_arabic.hpp"
#include "imgui.h"
#include <algorithm>

namespace bsx::overlay {

// A tooltip sizes itself from its contents. Wrapping to the available
// width of that same window can leave just one glyph per line.
inline void show_help_text(const char* text) {
    if (!text || !*text || !ImGui::BeginTooltip()) return;
    const auto& style = ImGui::GetStyle();
    const float room = ImGui::GetMainViewport()->WorkSize.x -
        2.0f * (style.WindowPadding.x + style.DisplaySafeAreaPadding.x) - 32.0f;
    const float wrap = (std::max)(1.0f, (std::min)(25.0f * ImGui::GetFontSize(), room));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
    ImGui::TextUnformatted(shape_imgui_text(text).c_str());
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

} // namespace bsx::overlay
