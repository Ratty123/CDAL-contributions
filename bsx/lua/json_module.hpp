// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
extern "C" {
#include <lua.h>
}
#include <string>
#include <string_view>

namespace bsx::lua {
void setup_json_module(lua_State* L);
bool encode_lua_to_json(lua_State* L, int idx, std::string& out, std::string& err,
                        bool pretty = false, int max_depth = 16);
bool decode_json_to_lua(lua_State* L, std::string_view json, std::string& err,
                        int max_depth = 16);
} // namespace bsx::lua
