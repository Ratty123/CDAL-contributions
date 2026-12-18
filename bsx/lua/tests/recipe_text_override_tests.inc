// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
void recipe_text_overrides_tests(const fs::path& root) {
    struct MockState {
        std::map<uint16_t, RecipeTweakFields> recipes;
        std::map<uint32_t, uint16_t> key_to_row;
        std::vector<TextOverrideEntry> published_text;
        bool text_hook_installed = false;
        int publish_calls = 0;

        const std::string* find_text(uint8_t cat, uint64_t key) const {
            for (const auto& e : published_text) {
                if (e.category == cat && e.key == key) return &e.text;
            }
            return nullptr;
        }
    };

    auto wire_requirements = [](MockState& st) -> Requirements {
        Requirements req{};
        req.user = &st;
        req.require_ids = [](void*, const std::vector<std::string>&) { return std::string{}; };
        req.address = [](void*, std::string_view) -> Address { return {0x1000u, "resolved"}; };
        req.value = [](void*, std::string_view) -> Value { return {true, 0u, "resolved"}; };
        req.exact_build = [](void*) -> uint32_t { return 4090u; };
        req.find_recipe_row_by_key = [](void* p, uint32_t key, uint16_t& out_row, std::string& err) -> bool {
            const auto& m = *static_cast<MockState*>(p);
            const auto it = m.key_to_row.find(key);
            if (it == m.key_to_row.end()) {
                err = "recipe key not found";
                return false;
            }
            out_row = it->second;
            return true;
        };
        req.read_recipe_tweak = [](void* p, uint16_t row, RecipeTweakFields& out, std::string& err) -> bool {
            const auto& m = *static_cast<MockState*>(p);
            const auto it = m.recipes.find(row);
            if (it == m.recipes.end()) {
                err = "recipe row not found";
                return false;
            }
            out = it->second;
            return true;
        };
        req.write_recipe_tweak = [](void* p, uint16_t row, const RecipeTweakFields& in,
                                    const std::vector<int64_t>* orig_counts, std::string& err) -> bool {
            auto& m = *static_cast<MockState*>(p);
            auto it = m.recipes.find(row);
            if (it == m.recipes.end()) {
                err = "recipe row not found";
                return false;
            }
            auto& cur = it->second;
            if (in.set_craft_tool_row) cur.craft_tool_row = in.craft_tool_row;
            if (in.set_required_knowledge_row) cur.required_knowledge_row = in.required_knowledge_row;
            if (in.set_apply_enchant_level) cur.apply_enchant_level = in.apply_enchant_level;
            if (orig_counts && !orig_counts->empty() &&
                (in.set_material_count_scale || !in.fixed_material_counts.empty())) {
                cur.material_counts = *orig_counts;
                if (in.set_material_count_scale) {
                    for (auto& c : cur.material_counts) {
                        if (c > 0) c = static_cast<int64_t>(std::llround(static_cast<double>(c) * in.material_count_scale));
                    }
                }
            }
            for (const auto& [slot, cnt] : in.fixed_material_counts) {
                if (slot >= cur.material_counts.size()) {
                    err = "recipe material slot index out of range";
                    return false;
                }
                cur.material_counts[slot] = cnt;
            }
            if (in.restore_group_counts && !in.group_material_orig_counts.empty()) {
                cur.group_material_orig_counts = in.group_material_orig_counts;
            }
            for (const auto& [slot, cnt] : in.group_material_counts) {
                if (slot >= cur.group_material_orig_counts.size()) {
                    err = "recipe material slot index out of range";
                    return false;
                }
                cur.group_material_orig_counts[slot] = cnt;
            }
            return true;
        };
        req.publish_text_overrides = [](void* p, const std::vector<TextOverrideEntry>& entries, std::string&) -> bool {
            auto& m = *static_cast<MockState*>(p);
            ++m.publish_calls;
            m.published_text = entries;
            if (!entries.empty()) m.text_hook_installed = true;
            return true;
        };
        req.text_override_status = [](void* p, TextOverrideStatus& out) -> bool {
            const auto& m = *static_cast<MockState*>(p);
            out = {};
            out.available = true;
            out.hook_installed = m.text_hook_installed;
            out.active_count = static_cast<uint32_t>(m.published_text.size());
            return true;
        };
        return req;
    };

    auto put_file = [](const fs::path& p, const std::string& content) {
        fs::create_directories(p.parent_path());
        std::ofstream out(p, std::ios::binary | std::ios::trunc);
        CHECK(out.good());
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        CHECK(out.good());
    };

    // 1. Per-slot fixed & group recipe overrides, key:<u32> lookup, pause/resume, and unload revert.
    {
        const auto dir = root / "recipe_slots";
        fs::create_directories(dir / "fair_pack");
        put_file(dir / "fair_pack" / "script.json",
              R"({"name":"Fair Pack","version":"1.0","lua_api":9,"changes":true,"data_only":true})");
        put_file(dir / "fair_pack" / "tweaks.json", R"json({
            "schema_version": 7,
            "description": "Recipe slot overrides by MultiChangeInfo._key",
            "recipes": {
                "key:58": {
                    "fixed_material_counts": {"0": 1},
                    "group_material_counts": {"1": 4, "2": 2}
                }
            }
        })json");

        script(dir, "recipe_lua", R"lua(
            local row, err = game.recipes.find_by_key(58)
            assert(row == 12, "expected row 12, got " .. tostring(row) .. " / " .. tostring(err))
            local miss, merr = game.recipes.find_by_key(99999)
            assert(miss == nil and merr ~= nil)
            bsx.on("world_ready", function()
                local ok, serr = game.tweaks.set_recipe(row, { group_material_counts = { [0] = 3 } })
                assert(ok == true, tostring(serr))
                local list = game.tweaks.recipe_list()
                assert(#list == 1 and list[1].row == 12)
                assert(list[1].group_material_counts[0] == 3 and list[1].group_material_counts[1] == 4)
                bsx.log("RECIPE_LUA_OK")
            end)
        )lua", R"({"name":"Recipe Lua","version":"1.0","lua_api":9,"changes":true})");

        MockState st;
        st.key_to_row[58u] = 12u;
        st.recipes[12u] = RecipeTweakFields{
            true, 5u, true, 0u, true, false, false, 1.0f,
            {6, 3}, {}, {}, {9, 8, 7}, false
        };

        Fake fake;
        fake.settings["HotReload"] = 0;
        fake.settings["ServerCommands"] = 1;
        approve(fake, dir, "fair_pack");
        approve(fake, dir, "recipe_lua");

        {
            Host host(fake.api, dir, wire_requirements(st), configured_limits(fake.api));
            CHECK(host.start());
            fake.frame(1);
            bsx_world_ready_event wr{sizeof wr, 1, reinterpret_cast<void*>(0x100000ULL), 1, 0};
            fake.send(BSX_EVENT_WORLD_READY, &wr);
            fake.frame(2);

            CHECK(fake.logged("RECIPE_LUA_OK"));
            CHECK(st.recipes[12u].material_counts == (std::vector<int64_t>{1, 3}));
            CHECK(st.recipes[12u].group_material_orig_counts == (std::vector<int64_t>{3, 4, 2}));

            auto* con = host.console_service();
            CHECK(con != nullptr);
            CHECK(con->submit(con->context, ":pause fair_pack", 16) == 1);
            fake.frame(3);
            // fair_pack paused: slot 0 fixed reverts to 6; group slots 1 & 2 revert to 8 & 7; recipe_lua slot 0 stays 3.
            CHECK(st.recipes[12u].material_counts == (std::vector<int64_t>{6, 3}));
            CHECK(st.recipes[12u].group_material_orig_counts == (std::vector<int64_t>{3, 8, 7}));

            CHECK(con->submit(con->context, ":resume fair_pack", 17) == 1);
            fake.frame(4);
            CHECK(st.recipes[12u].material_counts == (std::vector<int64_t>{1, 3}));
            CHECK(st.recipes[12u].group_material_orig_counts == (std::vector<int64_t>{3, 4, 2}));
        }
        // Host shutdown reverts all recipe edits back to original game values.
        CHECK(st.recipes[12u].material_counts == (std::vector<int64_t>{6, 3}));
        CHECK(st.recipes[12u].group_material_orig_counts == (std::vector<int64_t>{9, 8, 7}));
    }

    // 2. Large (>64 KiB) tweaks.json "strings" pack works with ServerCommands=0 before world_ready,
    //    handles BOM + \uXXXX escapes, follows BSX.Locale/1 language switches, and reverts on pause/unload.
    {
        const auto dir = root / "text_overrides";
        fs::create_directories(dir / "seal_pack");
        put_file(dir / "seal_pack" / "script.json",
              R"({"name":"Seal Pack","version":"1.0","lua_api":9,"changes":true,"data_only":true})");

        std::string large_json = "\xEF\xBB\xBF{\n\"schema_version\": 7,\n\"strings\": {\n";
        large_json += "\"*\": {\"7\": {\"4296423289913456\": \"Fallback Seal\", \"9999999999999\": \"Wildcard Only\"}},\n";
        large_json += "\"ENG\": {\"7\": {\"4296423289913456\": \"[Seal 003] Flawless \\u0026 Pure\", ";
        for (int i = 0; i < 650; ++i) {
            large_json += "\"" + std::to_string(700000000000ULL + static_cast<uint64_t>(i)) +
                          "\": \"Extended English description text padding to exceed sixty four kilobytes cleanly #" +
                          std::to_string(i) + "\"";
            if (i + 1 < 650) large_json += ",";
        }
        large_json += "}, \"9\": {\"555123456789\": \"Knowledge Linked\"}},\n";
        large_json += "\"KOR\": {\"7\": {\"4296423289913456\": \"\\uBD09\\uC778 003\"}}\n";
        large_json += "}\n}\n";
        CHECK(large_json.size() > 65536u);
        put_file(dir / "seal_pack" / "tweaks.json", large_json);

        script(dir, "text_lua", R"lua(
            local ok, err = game.text.set(7, "4296423289913457", "Lua Override", "ENG")
            assert(ok == true, tostring(err))
            local st = game.text.status()
            assert(st.available == true and st.hook_installed == true and st.language == "ENG")
            local items, next_c = game.text.list(50, 0)
            assert(type(items) == "table" and #items == 50 and next_c == 50)
            local rev, rerr = game.text.revert(7, "4296423289913457", "ENG")
            assert(rev == true and rerr == nil)
            assert(game.text.set(7, "4296423289913457", "Lua Kept", "*") == true)
            bsx.log("TEXT_LUA_OK")
        )lua", R"({"name":"Text Lua","version":"1.0","lua_api":9,"changes":true})");

        MockState st;
        Fake fake;
        fake.settings["HotReload"] = 0;
        fake.settings["ServerCommands"] = 0; // Explicitly OFF: localized text must still apply!
        FakeLocaleService locale("ENG");
        locale.attach(fake);
        approve(fake, dir, "seal_pack");
        approve(fake, dir, "text_lua");

        {
            Host host(fake.api, dir, wire_requirements(st), configured_limits(fake.api));
            CHECK(host.start());
            fake.frame(1); // No world_ready sent yet!
            CHECK(fake.logged("TEXT_LUA_OK"));

            // Verify seal_pack does not demand ServerCommands capability.
            const auto* app = host.approval_v2_service();
            CHECK(app != nullptr);
            bsx_lua_pending_approval_v2 pending_buf[4]{};
            CHECK(app->list_pending(app->context, pending_buf, 4) == 0);

            // ENG active: ENG overrides '*', plus wildcard-only and Lua override are active.
            const std::string* eng_seal = st.find_text(7u, 4296423289913456ULL);
            CHECK(eng_seal && *eng_seal == "[Seal 003] Flawless & Pure");
            const std::string* wc = st.find_text(7u, 9999999999999ULL);
            CHECK(wc && *wc == "Wildcard Only");
            const std::string* know = st.find_text(9u, 555123456789ULL);
            CHECK(know && *know == "Knowledge Linked");
            const std::string* lua_kept = st.find_text(7u, 4296423289913457ULL);
            CHECK(lua_kept && *lua_kept == "Lua Kept");
            CHECK(st.published_text.size() == 654u);

            // Switch game language to KOR via BSX.Locale/1: overrides switch automatically!
            locale.set("KOR");
            fake.frame(2);
            const std::string* kor_seal = st.find_text(7u, 4296423289913456ULL);
            CHECK(kor_seal && *kor_seal == "\xEB\xB4\x89\xEC\x9D\xB8 003");
            CHECK(st.find_text(9u, 555123456789ULL) == nullptr);
            CHECK(st.find_text(7u, 9999999999999ULL) != nullptr);
            CHECK(st.find_text(7u, 4296423289913457ULL) != nullptr);

            // Pause seal_pack: only text_lua's single override remains active.
            auto* con = host.console_service();
            CHECK(con != nullptr);
            CHECK(con->submit(con->context, ":pause seal_pack", 16) == 1);
            fake.frame(3);
            CHECK(st.published_text.size() == 1u);
            CHECK(st.find_text(7u, 4296423289913456ULL) == nullptr);

            // Resume seal_pack: KOR overrides come back immediately.
            CHECK(con->submit(con->context, ":resume seal_pack", 17) == 1);
            fake.frame(4);
            CHECK(st.find_text(7u, 4296423289913456ULL) != nullptr);
        }
        // Host shutdown clears all published text overrides.
        CHECK(st.published_text.empty());
    }
}
