// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "host.hpp"
#include <string>
#include <vector>

namespace bsx::lua::text_override_runtime {

bool publish(const std::vector<TextOverrideEntry>& entries, std::string& error);
bool status(TextOverrideStatus& out);

} // namespace bsx::lua::text_override_runtime
