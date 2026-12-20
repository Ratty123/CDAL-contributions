// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
namespace {
struct FakeCustomUi {
    struct Doc {
        std::string owner;
        std::string doc_id;
        std::string json;
        std::string asset_root;
        std::string last_state;
        std::map<std::string, bool> surfaces;
    };
    struct QueuedEvent {
        std::string owner;
        std::string doc_id;
        std::string surface_id;
        std::string node_id;
        std::string kind;
        std::string payload_json;
        bool payload_as_string = false;
    };

    std::mutex mu;
    std::vector<Doc> docs;
    std::vector<QueuedEvent> events;
    std::vector<std::string> unmount_owner_calls;
    std::string reject_substring;
    bool simulate_growth_once = false;
    bsx_custom_ui_service_v1 svc{};

    FakeCustomUi() {
        svc.struct_size = sizeof(bsx_custom_ui_service_v1);
        svc.api_version = BSX_CUSTOM_UI_API_VERSION;
        svc.context = this;
        svc.mount_json = &FakeCustomUi::s_mount_json;
        svc.unmount = &FakeCustomUi::s_unmount;
        svc.unmount_owner = &FakeCustomUi::s_unmount_owner;
        svc.set_state_json = &FakeCustomUi::s_set_state_json;
        svc.set_surface_visible = &FakeCustomUi::s_set_surface_visible;
        svc.get_surface_visible = &FakeCustomUi::s_get_surface_visible;
        svc.poll_events_json = &FakeCustomUi::s_poll_events_json;
        svc.snapshot_docs_json = &FakeCustomUi::s_snapshot_docs_json;
    }

    static std::string esc(std::string_view s) {
        std::string out;
        for (char c : s) {
            if (c == '"') out += "\\\"";
            else if (c == '\\') out += "\\\\";
            else if (c == '\n') out += "\\n";
            else out.push_back(c);
        }
        return out;
    }

    Doc* find_doc_locked(const char* owner, const char* doc_id) {
        if (!owner || !doc_id) return nullptr;
        for (auto& d : docs) {
            if (d.owner == owner && d.doc_id == doc_id) return &d;
        }
        return nullptr;
    }

    static int s_mount_json(void* ctx, const char* owner, const char* doc_id, const char* json_utf8,
                            const char* asset_root_utf8, bsx_custom_ui_event_fn, void*,
                            char* err_buf, size_t err_cap) {
        auto& self = *static_cast<FakeCustomUi*>(ctx);
        std::lock_guard<std::mutex> lock(self.mu);
        if (!owner || !doc_id || !json_utf8 || !json_utf8[0]) {
            if (err_buf && err_cap) std::snprintf(err_buf, err_cap, "empty mount arguments");
            return 0;
        }
        const std::string j(json_utf8);
        if (!self.reject_substring.empty() && j.find(self.reject_substring) != std::string::npos) {
            if (err_buf && err_cap) std::snprintf(err_buf, err_cap, "schema validation rejected payload");
            return 0;
        }
        if (j.find("bsx.ui/1") == std::string::npos) {
            if (err_buf && err_cap) std::snprintf(err_buf, err_cap, "missing schema bsx.ui/1");
            return 0;
        }
        Doc* existing = self.find_doc_locked(owner, doc_id);
        if (!existing) {
            self.docs.push_back({});
            existing = &self.docs.back();
        }
        existing->owner = owner;
        existing->doc_id = doc_id;
        existing->json = j;
        existing->asset_root = asset_root_utf8 ? asset_root_utf8 : "";
        existing->surfaces.clear();
        // Register common surface IDs mentioned in the JSON for visibility tests.
        for (const char* sid : {"drawer", "hud", "wheel", "studio_drawer", "telemetry_ring_hud", "quick_wheel", "panel_a"}) {
            if (j.find(std::string("\"") + sid + "\"") != std::string::npos) {
                existing->surfaces[sid] = false;
            }
        }
        return 1;
    }

    static int s_unmount(void* ctx, const char* owner, const char* doc_id) {
        auto& self = *static_cast<FakeCustomUi*>(ctx);
        std::lock_guard<std::mutex> lock(self.mu);
        const auto before = self.docs.size();
        self.docs.erase(std::remove_if(self.docs.begin(), self.docs.end(), [&](const Doc& d) {
            return d.owner == owner && d.doc_id == doc_id;
        }), self.docs.end());
        return self.docs.size() != before ? 1 : 0;
    }

    static int s_unmount_owner(void* ctx, const char* owner) {
        auto& self = *static_cast<FakeCustomUi*>(ctx);
        std::lock_guard<std::mutex> lock(self.mu);
        if (owner) self.unmount_owner_calls.emplace_back(owner);
        const auto before = self.docs.size();
        self.docs.erase(std::remove_if(self.docs.begin(), self.docs.end(), [&](const Doc& d) {
            return owner && d.owner == owner;
        }), self.docs.end());
        return static_cast<int>(before - self.docs.size());
    }

    static int s_set_state_json(void* ctx, const char* owner, const char* doc_id, const char* state_json_utf8) {
        auto& self = *static_cast<FakeCustomUi*>(ctx);
        std::lock_guard<std::mutex> lock(self.mu);
        Doc* d = self.find_doc_locked(owner, doc_id);
        if (!d || !state_json_utf8 || state_json_utf8[0] != '{') return 0;
        d->last_state = state_json_utf8;
        return 1;
    }

    static int s_set_surface_visible(void* ctx, const char* owner, const char* doc_id,
                                     const char* surface_id, uint8_t visible) {
        auto& self = *static_cast<FakeCustomUi*>(ctx);
        std::lock_guard<std::mutex> lock(self.mu);
        Doc* d = self.find_doc_locked(owner, doc_id);
        if (!d || !surface_id) return 0;
        auto it = d->surfaces.find(surface_id);
        if (it == d->surfaces.end()) return 0;
        it->second = (visible != 0);
        return 1;
    }

    static int s_get_surface_visible(void* ctx, const char* owner, const char* doc_id,
                                     const char* surface_id) {
        auto& self = *static_cast<FakeCustomUi*>(ctx);
        std::lock_guard<std::mutex> lock(self.mu);
        Doc* d = self.find_doc_locked(owner, doc_id);
        if (!d || !surface_id) return -1;
        auto it = d->surfaces.find(surface_id);
        if (it == d->surfaces.end()) return -1;
        return it->second ? 1 : 0;
    }

    static size_t s_poll_events_json(void* ctx, const char* owner, char* out_json, size_t cap) {
        auto& self = *static_cast<FakeCustomUi*>(ctx);
        std::lock_guard<std::mutex> lock(self.mu);
        std::string arr = "[";
        bool any = false;
        for (const auto& ev : self.events) {
            if (owner && owner[0] && ev.owner != owner) continue;
            if (any) arr += ',';
            any = true;
            arr += "{\"owner\":\"" + esc(ev.owner) +
                   "\",\"doc\":\"" + esc(ev.doc_id) +
                   "\",\"surface\":\"" + esc(ev.surface_id) +
                   "\",\"node\":\"" + esc(ev.node_id) +
                   "\",\"kind\":\"" + esc(ev.kind) +
                   "\",\"payload\":";
            if (ev.payload_as_string) {
                arr += "\"" + esc(ev.payload_json) + "\"";
            } else {
                arr += ev.payload_json.empty() ? "{}" : ev.payload_json;
            }
            arr += "}";
        }
        arr += "]";
        if (!any) {
            if (out_json && cap > 0) out_json[0] = 0;
            return 0;
        }
        const size_t need = arr.size() + 1;
        if (!out_json || cap < need) {
            if (self.simulate_growth_once && !out_json) {
                self.simulate_growth_once = false;
                // Insert an extra event before stop_listening so both growth-retry and h1:off() are exercised.
                self.events.insert(self.events.begin(), {owner ? owner : "", "tbl_doc", "drawer", "extra_btn", "click",
                                                         R"({"action":"extra_ping"})", false});
            }
            return need;
        }
        std::memcpy(out_json, arr.c_str(), need);
        self.events.erase(std::remove_if(self.events.begin(), self.events.end(), [&](const QueuedEvent& ev) {
            return !(owner && owner[0]) || ev.owner == owner;
        }), self.events.end());
        return need;
    }

    static size_t s_snapshot_docs_json(void* ctx, char* out_json, size_t cap) {
        auto& self = *static_cast<FakeCustomUi*>(ctx);
        std::lock_guard<std::mutex> lock(self.mu);
        std::string arr = "[";
        for (std::size_t i = 0; i < self.docs.size(); ++i) {
            const auto& d = self.docs[i];
            if (i > 0) arr += ',';
            arr += "{\"owner\":\"" + esc(d.owner) + "\",\"doc_id\":\"" + esc(d.doc_id) + "\"}";
        }
        arr += "]";
        const size_t need = arr.size() + 1;
        if (out_json && cap > 0) {
            const size_t copy = (std::min)(arr.size(), cap - 1);
            if (copy) std::memcpy(out_json, arr.data(), copy);
            out_json[copy] = 0;
        }
        return need;
    }
};
} // namespace

void custom_ui_test(const fs::path& root) {
    // 1. Unavailable when BSX.Overlay / BSX.CustomUI/1 is absent; absent on lua_api 3 and console.
    {
        const auto dir = root / "unavailable";
        script(dir, "old3", R"lua(
            assert(bsx.custom_ui == nil)
            bsx.log('cui_absent_old3')
        )lua", R"({"name":"Old3","version":"1","lua_api":3})");
        script(dir, "off_mod", R"lua(
            assert(type(bsx.custom_ui) == 'table')
            assert(bsx.custom_ui.available() == false)
            local ok, err = bsx.custom_ui.mount('d1', '{"schema":"bsx.ui/1","id":"d1","surfaces":[]}')
            assert(ok == false and type(err) == 'string' and err:find('unavailable'))
            local ok2, err2 = bsx.custom_ui.mount_file('d1')
            assert(ok2 == false and type(err2) == 'string')
            local ok3 = bsx.custom_ui.set_state('d1', { a = 1 })
            assert(ok3 == false)
            assert(bsx.custom_ui.show('d1', 'drawer') == false)
            assert(bsx.custom_ui.hide('d1', 'drawer') == false)
            assert(bsx.custom_ui.is_visible('d1', 'drawer') == false)
            local vis, terr = bsx.custom_ui.toggle('d1', 'drawer')
            assert(vis == false and type(terr) == 'string')
            assert(bsx.custom_ui.unmount('d1') == false)
            bsx.log('cui_unavailable_ok')
        )lua", R"({"name":"OffMod","version":"1","lua_api":4,"uses":["ui"]})");

        Fake fake;
        Host host(fake.api, dir);
        CHECK(host.start());
        fake.frame(1);
        on(host, 2);
        CHECK(fake.logged("cui_absent_old3"));
        CHECK(fake.logged("cui_unavailable_ok"));
        auto* con = host.console_service();
        CHECK(con->submit(con->context, "return bsx.custom_ui == nil", 27) == 1);
        fake.frame(2);
        std::array<char, 1024> buf{};
        con->output(con->context, buf.data(), buf.size());
        CHECK(std::string(buf.data()).find("true") != std::string::npos);
    }

    // 2. mount (JSON + table), mount_file + path confinement + size limit, set_state, show/hide/toggle/is_visible, on_event on FRAME, handle:off().
    {
        const auto dir = root / "full";
        put(dir / "outside.json", R"({"schema":"bsx.ui/1","id":"out","surfaces":[]})");
        script(dir, "cui_mod", R"lua(
            assert(bsx.custom_ui.available() == true)

            -- Invalid doc_id rejections.
            local ok, err = bsx.custom_ui.mount('', '{"schema":"bsx.ui/1"}')
            assert(not ok and err:find('doc_id'))
            ok, err = bsx.custom_ui.mount('../bad', '{"schema":"bsx.ui/1"}')
            assert(not ok and err:find('doc_id'))
            ok, err = bsx.custom_ui.mount('bad/slash', '{"schema":"bsx.ui/1"}')
            assert(not ok and err:find('doc_id'))

            -- Mount via raw JSON string.
            ok, err = bsx.custom_ui.mount('str_doc', '{"schema":"bsx.ui/1","id":"str_doc","surfaces":[{"id":"drawer"}]}')
            assert(ok == true and err == nil)

            -- Mount via Lua table serialized to JSON.
            ok, err = bsx.custom_ui.mount('tbl_doc', {
                schema = 'bsx.ui/1',
                id = 'tbl_doc',
                title = 'Table UI',
                surfaces = {
                    { id = 'drawer', kind = 'drawer', title = 'Main' },
                    { id = 'hud', kind = 'hud', title = 'HUD' },
                }
            })
            assert(ok == true and err == nil)

            -- Service validation error propagation.
            ok, err = bsx.custom_ui.mount('bad_schema', '{"id":"missing_schema"}')
            assert(ok == false and type(err) == 'string' and err:find('bsx.ui/1'))

            -- mount_file default ("ui.json") and nested subfolder.
            ok, err = bsx.custom_ui.mount_file('file_doc')
            assert(ok == true and err == nil)
            ok, err = bsx.custom_ui.mount_file('sub_doc', 'panels/sub.json')
            assert(ok == true and err == nil)

            -- mount_file strict path confinement & size limit (> 256 KiB).
            ok, err = bsx.custom_ui.mount_file('esc1', '../outside.json')
            assert(ok == false and type(err) == 'string')
            ok, err = bsx.custom_ui.mount_file('esc2', 'panels/../../outside.json')
            assert(ok == false and type(err) == 'string')
            ok, err = bsx.custom_ui.mount_file('esc3', 'C:\\Windows\\win.ini')
            assert(ok == false and type(err) == 'string')
            ok, err = bsx.custom_ui.mount_file('big_doc', 'oversize.json')
            assert(ok == false and type(err) == 'string' and err:find('size'))

            -- set_state via table and JSON string, rejecting non-object JSON.
            assert(bsx.custom_ui.set_state('tbl_doc', { speed = 1.75, enabled = true }) == true)
            assert(bsx.custom_ui.set_state('tbl_doc', '{"mode":"tactical","rank":3}') == true)
            local sok, serr = bsx.custom_ui.set_state('tbl_doc', '[1,2,3]')
            assert(sok == false and type(serr) == 'string')

            -- show / hide / toggle / is_visible.
            assert(bsx.custom_ui.is_visible('tbl_doc', 'drawer') == false)
            assert(bsx.custom_ui.show('tbl_doc', 'drawer') == true)
            assert(bsx.custom_ui.is_visible('tbl_doc', 'drawer') == true)
            assert(bsx.custom_ui.hide('tbl_doc', 'drawer') == true)
            assert(bsx.custom_ui.is_visible('tbl_doc', 'drawer') == false)
            assert(bsx.custom_ui.toggle('tbl_doc', 'drawer') == true)
            assert(bsx.custom_ui.is_visible('tbl_doc', 'drawer') == true)
            assert(bsx.custom_ui.toggle('tbl_doc', 'drawer') == false)
            assert(bsx.custom_ui.is_visible('tbl_doc', 'drawer') == false)

            -- unmount removes doc.
            assert(bsx.custom_ui.unmount('str_doc') == true)
            assert(bsx.custom_ui.unmount('str_doc') == false)

            -- on_event receives decoded fields + raw table on FRAME; handle:off cancels.
            local h1
            h1 = bsx.custom_ui.on_event('tbl_doc', function(ev)
                if ev.kind == 'change' then
                    bsx.log(string.format('ev_chg:%s:%s:%.2f:%s', ev.surface_id, ev.node_id, ev.value, ev.raw.bind or ''))
                elseif ev.kind == 'xy' then
                    bsx.log(string.format('ev_xy:%.2f:%.2f:%s', ev.x, ev.y, ev.raw.bind_x or ''))
                elseif ev.action == 'stop_listening' then
                    bsx.log('ev_act:' .. ev.action .. ':' .. tostring(ev.raw.item_id))
                    h1:off()
                elseif ev.action == 'extra_ping' then
                    bsx.log('ev_extra_ping')
                elseif ev.action == 'after_off' then
                    bsx.log('ev_should_not_fire')
                end
            end)
            assert(h1:active() == true)
            bsx.log('cui_full_ready')
        )lua", R"({"name":"CuiMod","version":"1","lua_api":4,"uses":["ui"]})");
        put(dir / "cui_mod" / "ui.json", R"({"schema":"bsx.ui/1","id":"file_doc","surfaces":[{"id":"panel_a"}]})");
        put(dir / "cui_mod" / "panels" / "sub.json", R"({"schema":"bsx.ui/1","id":"sub_doc","surfaces":[{"id":"hud"}]})");
        put(dir / "cui_mod" / "oversize.json", std::string(BSX_CUSTOM_UI_MAX_JSON_BYTES + 16, ' '));

        Fake fake;
        FakeCustomUi cui;
        fake.services[BSX_CUSTOM_UI_SERVICE_V1] = &cui.svc;
        Host host(fake.api, dir);
        CHECK(host.start());
        fake.frame(1);
        on(host);
        CHECK(fake.logged("cui_full_ready"));

        // Verify asset_root_utf8 matches script folder and table JSON reached mount_json.
        {
            std::lock_guard<std::mutex> lock(cui.mu);
            const auto expected_root = fs::absolute(dir / "cui_mod").u8string();
            auto* tbl = cui.find_doc_locked("cui_mod", "tbl_doc");
            auto* fdoc = cui.find_doc_locked("cui_mod", "file_doc");
            CHECK(tbl != nullptr && fdoc != nullptr);
            CHECK(tbl->asset_root == expected_root);
            CHECK(fdoc->asset_root == expected_root);
            CHECK(tbl->json.find("\"Table UI\"") != std::string::npos);
            CHECK(tbl->last_state.find("\"tactical\"") != std::string::npos);
            CHECK(cui.find_doc_locked("cui_mod", "str_doc") == nullptr);
        }

        // Queue events (including stringified payload + simulated buffer growth on retry) and pump FRAME.
        {
            std::lock_guard<std::mutex> lock(cui.mu);
            cui.simulate_growth_once = true;
            cui.events.push_back({"cui_mod", "tbl_doc", "drawer", "sl_speed", "change",
                                  R"({"value":2.5,"bind":"speed"})", false});
            cui.events.push_back({"cui_mod", "tbl_doc", "drawer", "pad1", "xy",
                                  R"({"x":0.25,"y":-0.75,"bind_x":"px","bind_y":"py"})", true});
            cui.events.push_back({"cui_mod", "tbl_doc", "wheel", "rad1", "select",
                                  R"({"action":"stop_listening","item_id":"stop_1"})", false});
        }
        // Events must not fire before FRAME.
        CHECK(!fake.logged("ev_chg:drawer:sl_speed:2.50:speed"));
        fake.frame(2);
        CHECK(fake.logged("ev_chg:drawer:sl_speed:2.50:speed"));
        CHECK(fake.logged("ev_xy:0.25:-0.75:px"));
        CHECK(fake.logged("ev_act:stop_listening:stop_1"));
        CHECK(fake.logged("ev_extra_ping"));

        // Handler was cancelled via h1:off(); subsequent event must not fire.
        {
            std::lock_guard<std::mutex> lock(cui.mu);
            cui.events.push_back({"cui_mod", "tbl_doc", "drawer", "btn2", "click",
                                  R"({"action":"after_off"})", false});
        }
        fake.frame(3);
        CHECK(!fake.logged("ev_should_not_fire"));
    }

    // 3. Auto-cleanup: unmount_owner called on pause, reload, disable (script error), and host unload.
    {
        const auto dir = root / "lifecycle";
        script(dir, "life_mod", R"lua(
            assert(bsx.custom_ui.mount('d1', '{"schema":"bsx.ui/1","id":"d1","surfaces":[{"id":"drawer"}]}'))
            bsx.log('life_v1')
        )lua", R"({"name":"LifeMod","version":"1","lua_api":4,"uses":["ui"]})");
        script(dir, "err_mod", R"lua(
            assert(bsx.custom_ui.mount('d2', '{"schema":"bsx.ui/1","id":"d2","surfaces":[{"id":"hud"}]}'))
            bsx.on('frame', function(e)
                if e.frame >= 3 then error('boom_disable') end
            end)
            bsx.log('err_ready')
        )lua", R"({"name":"ErrMod","version":"1","lua_api":4,"uses":["ui"]})");

        Fake fake;
        FakeCustomUi cui;
        fake.services[BSX_CUSTOM_UI_SERVICE_V1] = &cui.svc;
        {
            Limits lim;
            lim.hot_reload = false;
            Host host(fake.api, dir, {}, lim);
            CHECK(host.start());
            fake.frame(1);
            CHECK(fake.logged("life_v1") && fake.logged("err_ready"));
            CHECK(cui.find_doc_locked("life_mod", "d1") != nullptr);
            CHECK(cui.find_doc_locked("err_mod", "d2") != nullptr);

            // Reload life_mod while d1 is mounted -> unmount_owner called during reload, new v2 mounted.
            cui.unmount_owner_calls.clear();
            put(dir / "life_mod" / "main.lua", R"lua(
                assert(bsx.custom_ui.mount('d1_v2', '{"schema":"bsx.ui/1","id":"d1_v2","surfaces":[{"id":"drawer"}]}'))
                bsx.log('life_v2')
            )lua");
            CHECK(HostTestAccess::runtime(host).reload_scripts({"life_mod"}, true) == 1);
            CHECK(fake.logged("life_v2"));
            CHECK(std::find(cui.unmount_owner_calls.begin(), cui.unmount_owner_calls.end(), "life_mod") !=
                  cui.unmount_owner_calls.end());
            CHECK(cui.find_doc_locked("life_mod", "d1") == nullptr);
            CHECK(cui.find_doc_locked("life_mod", "d1_v2") != nullptr);

            // Pause unmounts life_mod's custom UI surfaces immediately.
            cui.unmount_owner_calls.clear();
            CHECK(HostTestAccess::set_paused(host, "life_mod", true));
            CHECK(cui.find_doc_locked("life_mod", "d1_v2") == nullptr);
            CHECK(std::find(cui.unmount_owner_calls.begin(), cui.unmount_owner_calls.end(), "life_mod") !=
                  cui.unmount_owner_calls.end());

            // Unpause and reload so life_mod has an active doc again for host teardown test.
            CHECK(HostTestAccess::set_paused(host, "life_mod", false));
            CHECK(HostTestAccess::runtime(host).reload_scripts({"life_mod"}, true) == 1);
            CHECK(cui.find_doc_locked("life_mod", "d1_v2") != nullptr);

            // Disable via runtime error in err_mod -> unmount_owner("err_mod") called automatically.
            cui.unmount_owner_calls.clear();
            fake.frame(3);
            CHECK(cui.find_doc_locked("err_mod", "d2") == nullptr);
            CHECK(std::find(cui.unmount_owner_calls.begin(), cui.unmount_owner_calls.end(), "err_mod") !=
                  cui.unmount_owner_calls.end());
            cui.unmount_owner_calls.clear();
        }
        // Host destruction unmounts remaining live script docs.
        CHECK(cui.docs.empty());
        CHECK(std::find(cui.unmount_owner_calls.begin(), cui.unmount_owner_calls.end(), "life_mod") !=
              cui.unmount_owner_calls.end());
    }

    // 4. Showcase example mod end-to-end with fake BSX.CustomUI/1.
    {
        const auto dir = root / "showcase_e2e";
        fs::create_directories(dir);
        fs::copy(fs::u8path(BSX_LUA_EXAMPLES_DIR) / "custom_ui_showcase",
                 dir / "custom_ui_showcase", fs::copy_options::recursive);
        Fake fake;
        FakeCustomUi cui;
        fake.services[BSX_CUSTOM_UI_SERVICE_V1] = &cui.svc;
        Host host(fake.api, dir);
        CHECK(host.start());
        fake.frame(1);
        on(host);
        CHECK(fake.logged("CUSTOM_UI_SHOWCASE_READY"));
        {
            std::lock_guard<std::mutex> lock(cui.mu);
            auto* d = cui.find_doc_locked("custom_ui_showcase", "showcase");
            CHECK(d != nullptr);
            CHECK(!d->surfaces.at("studio_drawer"));
            CHECK(!d->surfaces.at("telemetry_ring_hud"));
            CHECK(!d->surfaces.at("quick_wheel"));
            CHECK(d->last_state.find("\"hud_enabled\":false") != std::string::npos);
            CHECK(d->last_state.find("\"Balanced\"") != std::string::npos);
            cui.events.push_back({"custom_ui_showcase", "showcase", "quick_wheel", "action_wheel", "select",
                                  R"({"action":"toggle_hud"})", false});
            cui.events.push_back({"custom_ui_showcase", "showcase", "quick_wheel", "action_wheel", "select",
                                  R"({"action":"mode_cinematic"})", false});
            cui.events.push_back({"custom_ui_showcase", "showcase", "studio_drawer", "offset_pad", "xy",
                                  R"({"x":0.5,"y":-0.25,"bind_x":"pad_x","bind_y":"pad_y"})", false});
        }
        fake.frame(2);
        CHECK(fake.logged("Profile switched to Cinematic"));
        {
            std::lock_guard<std::mutex> lock(cui.mu);
            auto* d = cui.find_doc_locked("custom_ui_showcase", "showcase");
            CHECK(d && d->last_state.find("\"Cinematic\"") != std::string::npos);
            CHECK(d->last_state.find("\"pad_x\":0.5") != std::string::npos);
            CHECK(d->surfaces.at("telemetry_ring_hud"));
            CHECK(d->last_state.find("\"hud_enabled\":true") != std::string::npos);
            cui.events.push_back({"custom_ui_showcase", "showcase", "studio_drawer", "btn_reset", "click",
                                  R"({"action":"reset_state"})", false});
        }
        fake.frame(3);
        {
            std::lock_guard<std::mutex> lock(cui.mu);
            auto* d = cui.find_doc_locked("custom_ui_showcase", "showcase");
            CHECK(d && !d->surfaces.at("telemetry_ring_hud"));
            CHECK(d->last_state.find("\"hud_enabled\":false") != std::string::npos);
        }
    }

    // 5. DevBridge custom_ui_push, custom_ui_state, custom_ui_status (with & without service).
    {
        const std::wstring pipe_name =
            L"\\\\.\\pipe\\BSX.Lua.DevBridge.custom_ui." + std::to_wstring(::GetCurrentProcessId());
        const wchar_t* kPipe = pipe_name.c_str();
        const auto dir = root / "bridge";
        script(dir, "studio_mod", "bsx.log('bridge_mod_on')",
               R"({"name":"StudioMod","version":"1","lua_api":4,"uses":["ui"]})");

        Fake fake;
        FakeCustomUi cui;
        Limits lim;
        lim.hot_reload = false;
        lim.dev_mode = true;
        lim.dev_bridge_pipe = pipe_name;

        {
            Host host(fake.api, dir, {}, lim);
            CHECK(host.start());
            fake.frame(1);

            auto roundtrip = [&](const std::string& req_json) -> std::string {
                std::atomic<bool> done{false};
                std::string resp, err;
                std::thread client([&] {
                    HANDLE h = INVALID_HANDLE_VALUE;
                    for (int attempt = 0; attempt < 50; ++attempt) {
                        h = ::CreateFileW(kPipe, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
                        if (h != INVALID_HANDLE_VALUE) break;
                        const DWORD e = ::GetLastError();
                        if (e == ERROR_PIPE_BUSY) ::WaitNamedPipeW(kPipe, 50);
                        else std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    }
                    if (h == INVALID_HANDLE_VALUE) { err = "cannot open pipe"; done = true; return; }
                    const std::string wire = req_json + "\n";
                    DWORD wrote = 0;
                    ::WriteFile(h, wire.data(), static_cast<DWORD>(wire.size()), &wrote, nullptr);
                    char buf[2048];
                    DWORD got = 0;
                    while (::ReadFile(h, buf, sizeof buf, &got, nullptr) && got > 0) {
                        resp.append(buf, got);
                        if (resp.find('\n') != std::string::npos) break;
                    }
                    ::CloseHandle(h);
                    done = true;
                });
                for (int tick = 0; tick < 200 && !done; ++tick) {
                    fake.frame();
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                client.join();
                CHECK(done && err.empty());
                return resp;
            };

            // Service absent: custom_ui_status reports available:false, push reports error.
            const std::string st_off = roundtrip(R"({"op":"custom_ui_status"})");
            CHECK(st_off.find("\"ok\":true") != std::string::npos);
            CHECK(st_off.find("\"available\":false") != std::string::npos);
            const std::string push_off = roundtrip(
                R"json({"op":"custom_ui_push","owner":"studio_mod","doc_id":"live","ui_json":"{\"schema\":\"bsx.ui/1\"}"})json");
            CHECK(push_off.find("\"ok\":false") != std::string::npos);

            // Register fake BSX.CustomUI/1 dynamically (tests lazy lookup!).
            fake.services[BSX_CUSTOM_UI_SERVICE_V1] = &cui.svc;

            // Push with canonical "op", string ui_json, state object, and show_surface.
            const std::string push1 = roundtrip(
                R"json({"op":"custom_ui_push","owner":"studio_mod","doc_id":"live","ui_json":"{\"schema\":\"bsx.ui/1\",\"id\":\"live\",\"surfaces\":[{\"id\":\"drawer\"}]}","state":{"alpha":0.8},"show_surface":"drawer"})json");
            CHECK(push1.find("\"ok\":true") != std::string::npos);
            CHECK(push1.find("\"surface_shown\":true") != std::string::npos);
            {
                std::lock_guard<std::mutex> lock(cui.mu);
                auto* d = cui.find_doc_locked("studio_mod", "live");
                CHECK(d != nullptr);
                CHECK(d->asset_root == fs::absolute(dir / "studio_mod").u8string());
                CHECK(d->last_state.find("\"alpha\":0.8") != std::string::npos);
                CHECK(d->surfaces["drawer"] == true);
            }

            // Push with "cmd" alias + inline JSON object ui_json + default preview owner.
            const std::string push2 = roundtrip(
                R"json({"cmd":"custom_ui_push","doc_id":"draft","ui_json":{"schema":"bsx.ui/1","id":"draft","surfaces":[{"id":"hud"}]}})json");
            CHECK(push2.find("\"ok\":true") != std::string::npos);
            CHECK(push2.find("\"owner\":\"__studio_preview__\"") != std::string::npos);
            CHECK(cui.find_doc_locked("__studio_preview__", "draft") != nullptr);

            // Live state update via custom_ui_state.
            const std::string st_upd = roundtrip(
                R"json({"op":"custom_ui_state","owner":"studio_mod","doc_id":"live","state":{"alpha":0.42,"active":true}})json");
            CHECK(st_upd.find("\"ok\":true") != std::string::npos);
            {
                std::lock_guard<std::mutex> lock(cui.mu);
                auto* d = cui.find_doc_locked("studio_mod", "live");
                CHECK(d && d->last_state.find("\"alpha\":0.42") != std::string::npos);
            }

            // custom_ui_status returns available:true + docs array from snapshot_docs_json.
            const std::string st_on = roundtrip(R"({"op":"custom_ui_status"})");
            CHECK(st_on.find("\"ok\":true") != std::string::npos);
            CHECK(st_on.find("\"available\":true") != std::string::npos);
            CHECK(st_on.find("\"doc_id\":\"live\"") != std::string::npos);
            CHECK(st_on.find("\"doc_id\":\"draft\"") != std::string::npos);
        }
        // Host teardown unmounts tracked preview owners too.
        CHECK(cui.find_doc_locked("__studio_preview__", "draft") == nullptr);
        CHECK(cui.find_doc_locked("studio_mod", "live") == nullptr);
    }
}
