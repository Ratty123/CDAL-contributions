-- {{NAME}}: BSX Custom UI starter ("bsx.ui/1" via BSX.CustomUI/1)
-- Edit ui.json visually in CDAL Studio -> Lua Scripter (UI Builder).

local DOC_ID = "{{KEY}}"
local UI_FILE = "ui.json"

local state = {
  enabled = true,
  intensity = 72,
  profile = "Balanced",
}

local function push_state()
  if bsx.custom_ui and bsx.custom_ui.available() then
    bsx.custom_ui.set_state(DOC_ID, state)
  end
end

local function handle_action(action)
  if action == "apply" then
    bsx.log("{{NAME}}: applied profile=" .. tostring(state.profile) .. " intensity=" .. tostring(state.intensity))
  elseif action == "reset" then
    state.enabled = true
    state.intensity = 72
    state.profile = "Balanced"
    push_state()
  end
end

local function mount_ui()
  if not (bsx.custom_ui and bsx.custom_ui.available()) then
    bsx.log("{{NAME}}: BSX.CustomUI/1 unavailable (enable [Overlay] Enabled=1 in BSX.Overlay.dll.ini)")
    return
  end

  local ok, err = bsx.custom_ui.mount_file(DOC_ID, UI_FILE)
  if not ok then
    bsx.log("{{NAME}}: failed to mount " .. UI_FILE .. ": " .. tostring(err))
    return
  end

  push_state()

  local NODE_BINDS = {
    tgl_enabled = "enabled",
    sld_intensity = "intensity",
    seg_profile = "profile",
  }

  bsx.custom_ui.on_event(DOC_ID, function(ev)
    if not ev then return end
    if ev.kind == "change" then
      local key = NODE_BINDS[ev.node_id]
      if key then
        state[key] = ev.value
        push_state()
      end
    elseif ev.action and ev.action ~= "" then
      handle_action(ev.action)
    end
  end)
end

-- BSX.Overlay automatically binds surface hotkeys declared in ui.json
-- (such as "hotkey": "f8" on "main_drawer") via BSX.Hotkeys/1.
-- Use bsx.custom_ui.toggle(DOC_ID, "main_drawer") only for manual programmatic toggles.

bsx.on("world_ready", function()
  mount_ui()
end)

function on_unload()
  if bsx.custom_ui and bsx.custom_ui.available() then
    bsx.custom_ui.unmount(DOC_ID)
  end
end
