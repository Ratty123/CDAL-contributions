-- CDAL Custom UI Showcase (bsx.ui/1)
-- Safe read-only demo: no gameplay hooks or changes approval required.

local DOC_ID = "showcase"

local function default_state()
    return {
        hud_enabled = false,
        animate_ring = true,
        mode = "Balanced",
        ring_charge = 0.72,
        glow_strength = 0.65,
        highlight_color = "#F04B60FF",
        pad_x = 0.0,
        pad_y = 0.0,
    }
end

local state = default_state()
local mounted = false
local frame_counter = 0

local function push_state()
    if mounted and bsx.custom_ui and bsx.custom_ui.available() then
        bsx.custom_ui.set_state(DOC_ID, state)
    end
end

local function set_hud(enabled)
    state.hud_enabled = enabled
    push_state()
    if enabled then
        bsx.custom_ui.show(DOC_ID, "telemetry_ring_hud")
    else
        bsx.custom_ui.hide(DOC_ID, "telemetry_ring_hud")
    end
end

local function apply_profile(mode_name)
    state.mode = mode_name
    if mode_name == "Cinematic" then
        state.glow_strength = 0.90
        state.highlight_color = "#D9825BFF"
    elseif mode_name == "Tactical" then
        state.glow_strength = 0.45
        state.highlight_color = "#5CA4A9FF"
    else
        state.glow_strength = 0.65
        state.highlight_color = "#F04B60FF"
    end
    push_state()
    bsx.log("Profile switched to " .. mode_name)
end

local function handle_action(action)
    if action == "toggle_wheel" then
        bsx.custom_ui.toggle(DOC_ID, "quick_wheel")
    elseif action == "toggle_drawer" then
        bsx.custom_ui.toggle(DOC_ID, "studio_drawer")
        bsx.custom_ui.hide(DOC_ID, "quick_wheel")
    elseif action == "toggle_hud" then
        set_hud(not state.hud_enabled)
        bsx.custom_ui.hide(DOC_ID, "quick_wheel")
    elseif action == "mode_balanced" then
        apply_profile("Balanced")
        bsx.custom_ui.hide(DOC_ID, "quick_wheel")
    elseif action == "mode_cinematic" then
        apply_profile("Cinematic")
        bsx.custom_ui.hide(DOC_ID, "quick_wheel")
    elseif action == "mode_tactical" then
        apply_profile("Tactical")
        bsx.custom_ui.hide(DOC_ID, "quick_wheel")
    elseif action == "reset_state" then
        state = default_state()
        set_hud(false)
        bsx.custom_ui.hide(DOC_ID, "quick_wheel")
        bsx.log("Custom UI showcase state reset to defaults")
    end
end

local function on_ui_event(ev)
    if not ev then return end
    local raw = type(ev.raw) == "table" and ev.raw or nil

    if ev.action and ev.action ~= "" then
        handle_action(ev.action)
        return
    end

    if ev.node_id == "offset_pad" or ev.kind == "xy" then
        if type(ev.x) == "number" then state.pad_x = ev.x end
        if type(ev.y) == "number" then state.pad_y = ev.y end
        push_state()
        return
    end

    if ev.kind == "change" then
        local bind = raw and raw.bind or nil
        if bind == "hud_enabled" or ev.node_id == "toggle_hud" then
            set_hud(ev.value == true)
            return
        elseif bind == "animate_ring" or ev.node_id == "toggle_pulse" then
            state.animate_ring = ev.value and true or false
        elseif bind == "mode" or ev.node_id == "mode_select" then
            if type(ev.value) == "string" then
                apply_profile(ev.value)
                return
            end
        elseif bind == "ring_charge" or ev.node_id == "slider_charge" then
            if type(ev.value) == "number" then
                state.ring_charge = ev.value
                state.animate_ring = false
            end
        elseif bind == "glow_strength" or ev.node_id == "slider_glow" then
            if type(ev.value) == "number" then
                state.glow_strength = ev.value
            end
        elseif bind == "highlight_color" or ev.node_id == "accent_color" then
            if type(ev.value) == "string" then
                state.highlight_color = ev.value
            end
        end
        push_state()
    end
end

local function init_custom_ui()
    if not (bsx.custom_ui and bsx.custom_ui.available()) then
        bsx.log("CUSTOM_UI_SHOWCASE_STANDBY (BSX.CustomUI/1 unavailable; enable BSX Overlay in game)")
        return
    end

    local ok, err = bsx.custom_ui.mount_file(DOC_ID, "ui.json")
    if not ok then
        bsx.log("Failed to mount ui.json: " .. tostring(err))
        return
    end

    mounted = true
    push_state()
    bsx.custom_ui.on_event(DOC_ID, on_ui_event)

    -- Surface hotkeys ("ctrl+alt+u" on studio_drawer and "ctrl+alt+r" on quick_wheel)
    -- are auto-bound by BSX.Overlay from ui.json via BSX.Hotkeys/1.
    bsx.log("CUSTOM_UI_SHOWCASE_READY")
end

bsx.on("frame", function()
    if not mounted or not state.hud_enabled or not state.animate_ring then return end
    frame_counter = frame_counter + 1
    if frame_counter % 6 ~= 0 then return end
    local phase = (frame_counter * 0.03) % (math.pi * 2)
    state.ring_charge = 0.5 + 0.45 * math.sin(phase)
    push_state()
end)

init_custom_ui()
