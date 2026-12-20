//! Client for the live game's BSX Lua Dev Bridge named pipe (`\\.\pipe\BSX.Lua.DevBridge.v1`).

use serde::{Deserialize, Serialize};
use std::io::{BufRead, BufReader, Write};
use std::time::Duration;

pub const PIPE_PATH: &str = r"\\.\pipe\BSX.Lua.DevBridge.v1";

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct DevBridgeScript {
    pub folder: String,
    pub name: String,
    pub state: String,
    pub display_state: String,
    #[serde(default)]
    pub lua_api: u32,
    #[serde(default)]
    pub errors: u32,
    #[serde(default)]
    pub paused: bool,
    #[serde(default)]
    pub last_error: String,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct DevBridgeStatus {
    pub connected: bool,
    pub build: String,
    pub scripts: Vec<DevBridgeScript>,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct DevBridgeReloadOutcome {
    pub connected: bool,
    pub ok: bool,
    pub reloaded: usize,
    pub folder: Option<String>,
    pub state: Option<String>,
    pub display_state: Option<String>,
    pub last_error: Option<String>,
    pub approval_lines: Option<String>,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct DevBridgeEvalOutcome {
    pub connected: bool,
    pub ok: bool,
    pub output: Vec<String>,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct InspectPlayerState {
    #[serde(default)]
    pub controlled_key: u32,
    pub in_safe_zone: Option<bool>,
    pub in_town: Option<bool>,
    pub in_battle: Option<bool>,
    pub weapon_out: Option<bool>,
    pub in_cc_state: Option<bool>,
    pub weight_level: Option<i32>,
    pub x: Option<f64>,
    pub y: Option<f64>,
    pub z: Option<f64>,
    pub yaw_deg: Option<f64>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct InspectCameraPose {
    #[serde(default)]
    pub x: f64,
    #[serde(default)]
    pub y: f64,
    #[serde(default)]
    pub z: f64,
    #[serde(default)]
    pub fov: f64,
    #[serde(default)]
    pub roll_deg: f64,
    #[serde(default)]
    pub fwd_x: f64,
    #[serde(default)]
    pub fwd_y: f64,
    #[serde(default)]
    pub fwd_z: f64,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct InspectUiState {
    #[serde(default)]
    pub available: bool,
    #[serde(default)]
    pub world_map_open: bool,
    #[serde(default)]
    pub main_menu_open: bool,
    #[serde(default)]
    pub menu_open: bool,
    #[serde(default)]
    pub menu_time_scale: f64,
    #[serde(default)]
    pub active_control_count: u32,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct InspectInputBlockFlags {
    #[serde(default)]
    pub move_blocked: i32,
    #[serde(default)]
    pub mode: i32,
    #[serde(default)]
    pub capture_keyboard: bool,
    #[serde(default)]
    pub capture_mouse: bool,
    #[serde(default)]
    pub capture_camera: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct InspectActor {
    #[serde(default)]
    pub key: u32,
    #[serde(default)]
    pub controlled: bool,
    #[serde(default)]
    pub distance: f64,
    #[serde(default)]
    pub name: String,
    pub x: Option<f64>,
    pub y: Option<f64>,
    pub z: Option<f64>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct HookConflictEntry {
    #[serde(default)]
    pub script_id: String,
    #[serde(default)]
    pub priority: i32,
    #[serde(default)]
    pub effective_priority: i32,
    #[serde(default)]
    pub muted: bool,
    #[serde(default = "default_true")]
    pub enabled: bool,
    #[serde(default = "default_one")]
    pub mult: f64,
    #[serde(default)]
    pub add: f64,
    #[serde(default)]
    pub has_override: bool,
}

fn default_true() -> bool {
    true
}

fn default_one() -> f64 {
    1.0
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct HookConflictChannel {
    #[serde(default)]
    pub channel: String,
    #[serde(default)]
    pub base_channel: String,
    #[serde(default)]
    pub target: String,
    #[serde(default = "default_one")]
    pub effective_value: f64,
    #[serde(default)]
    pub winner: String,
    #[serde(default)]
    pub conflict: bool,
    #[serde(default)]
    pub entries: Vec<HookConflictEntry>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct HookConflictOverrideRow {
    #[serde(default)]
    pub channel: String,
    #[serde(default)]
    pub script_id: String,
    #[serde(default)]
    pub has_priority: bool,
    #[serde(default)]
    pub priority: i32,
    #[serde(default)]
    pub muted: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct HookConflictsSnapshot {
    #[serde(default)]
    pub channels: Vec<HookConflictChannel>,
    #[serde(default)]
    pub overrides: Vec<HookConflictOverrideRow>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct DevBridgeInspectOutcome {
    pub connected: bool,
    pub ok: bool,
    #[serde(default)]
    pub build: String,
    #[serde(default)]
    pub world_ready: bool,
    #[serde(default)]
    pub snapshot_provider: bool,
    #[serde(default)]
    pub server_commands: bool,
    pub player_state: Option<InspectPlayerState>,
    pub camera_pose: Option<InspectCameraPose>,
    pub input_block_flags: Option<InspectInputBlockFlags>,
    pub ui_state: Option<InspectUiState>,
    #[serde(default)]
    pub actors: Vec<InspectActor>,
    pub conflicts: Option<HookConflictsSnapshot>,
    #[serde(default)]
    pub scripts: Vec<DevBridgeScript>,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct ItemSearchHit {
    #[serde(default)]
    pub row: u16,
    #[serde(default)]
    pub key: u32,
    #[serde(default)]
    pub internal_name: String,
    #[serde(default)]
    pub display_name: String,
    #[serde(default)]
    pub max_stack: i64,
    #[serde(default)]
    pub max_durability: u16,
    #[serde(default)]
    pub dyeable: bool,
    #[serde(default)]
    pub cooldown_ms: i64,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct DevBridgeItemSearchOutcome {
    pub connected: bool,
    pub ok: bool,
    #[serde(default)]
    pub items: Vec<ItemSearchHit>,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct TableRowHit {
    #[serde(default)]
    pub row: u32,
    #[serde(default)]
    pub key: u32,
    #[serde(default)]
    pub internal_name: String,
    #[serde(default)]
    pub display_name: String,
    #[serde(default)]
    pub max_stack: Option<i64>,
    #[serde(default)]
    pub max_durability: Option<u16>,
    #[serde(default)]
    pub dyeable: Option<bool>,
    #[serde(default)]
    pub cooldown_ms: Option<i64>,
    #[serde(default)]
    pub is_farm_animal: Option<bool>,
    #[serde(default)]
    pub status_group_row: Option<u16>,
    #[serde(default)]
    pub apply_type: Option<u8>,
    #[serde(default)]
    pub use_global_timer: Option<bool>,
    #[serde(default)]
    pub min_level: Option<i32>,
    #[serde(default)]
    pub max_level: Option<i32>,
    #[serde(default)]
    pub is_blocked: Option<bool>,
    #[serde(default)]
    pub fixed_price: Option<bool>,
    #[serde(default)]
    pub store_type: Option<u8>,
    #[serde(default)]
    pub reduce_price_by_looted_dead_body: Option<bool>,
    #[serde(default)]
    pub reset_day: Option<i32>,
    #[serde(default)]
    pub reset_hour: Option<i32>,
    #[serde(default)]
    pub sellable_stock_count: Option<i32>,
    #[serde(default)]
    pub buyable_stock_count: Option<i32>,
    #[serde(default)]
    pub sell_percents: Option<i64>,
    #[serde(default)]
    pub craft_tool_group_row: Option<u16>,
    #[serde(default)]
    pub fail_item_row: Option<u16>,
    #[serde(default)]
    pub craft_tool_row: Option<u16>,
    #[serde(default)]
    pub required_knowledge_row: Option<u16>,
    #[serde(default)]
    pub item_consume_type: Option<u8>,
    #[serde(default)]
    pub apply_enchant_level: Option<bool>,
    #[serde(default)]
    pub fixed_material_count: Option<u32>,
    #[serde(default)]
    pub event_id: Option<u32>,
    #[serde(default)]
    pub obj_id: Option<u64>,
    #[serde(default)]
    pub count: Option<u32>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct DevBridgeTableSearchOutcome {
    pub connected: bool,
    pub ok: bool,
    #[serde(default)]
    pub table: String,
    #[serde(default)]
    pub rows: Vec<TableRowHit>,
    pub next_cursor: Option<u32>,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct DevBridgeTweaksPreviewOutcome {
    pub connected: bool,
    pub ok: bool,
    #[serde(default)]
    pub applied: usize,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct DevBridgeTweaksRevertOutcome {
    pub connected: bool,
    pub ok: bool,
    #[serde(default)]
    pub reverted: bool,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct DevBridgeHooksOverrideOutcome {
    pub connected: bool,
    pub ok: bool,
    pub conflicts: Option<HookConflictsSnapshot>,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct DevBridgeApproveOutcome {
    pub connected: bool,
    pub ok: bool,
    #[serde(default)]
    pub folder: String,
    #[serde(default)]
    pub restart_required: bool,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct EventSpyEntry {
    #[serde(default)]
    pub seq: u64,
    #[serde(default)]
    pub ts_ms: u64,
    #[serde(default)]
    pub name: String,
    #[serde(default)]
    pub summary: String,
    #[serde(default)]
    pub subscribers: u32,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct DevBridgeEventSpyOutcome {
    pub connected: bool,
    pub ok: bool,
    #[serde(default)]
    pub dev_mode: bool,
    #[serde(default)]
    pub latest_seq: u64,
    #[serde(default)]
    pub events: Vec<EventSpyEntry>,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct DevBridgeCustomUiPushOutcome {
    pub connected: bool,
    pub ok: bool,
    #[serde(default)]
    pub owner: String,
    #[serde(default)]
    pub doc_id: String,
    #[serde(default)]
    pub surface_shown: bool,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct DevBridgeCustomUiStateOutcome {
    pub connected: bool,
    pub ok: bool,
    #[serde(default)]
    pub owner: String,
    #[serde(default)]
    pub doc_id: String,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct DevBridgeCustomUiStatusOutcome {
    pub connected: bool,
    pub ok: bool,
    #[serde(default)]
    pub available: bool,
    #[serde(default)]
    pub docs: serde_json::Value,
    pub error: Option<String>,
}

impl Default for DevBridgeCustomUiStatusOutcome {
    fn default() -> Self {
        Self {
            connected: false,
            ok: false,
            available: false,
            docs: serde_json::Value::Array(Vec::new()),
            error: None,
        }
    }
}

pub fn game_launch_uri() -> &'static str {
    "steam://rungameid/3321460"
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct AsiHookOverlap {
    pub site: String,
    pub id: Option<u32>,
    pub kind: String,
    pub owners: Vec<String>,
    pub detail: String,
    pub advice: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct AsiHookOverlapsReport {
    pub path: String,
    pub exists: bool,
    pub overlaps: Vec<AsiHookOverlap>,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Deserialize)]
struct WireStatus {
    ok: bool,
    #[serde(default)]
    build: String,
    #[serde(default)]
    scripts: Vec<DevBridgeScript>,
    #[serde(default)]
    error: Option<String>,
}

#[derive(Debug, Clone, Deserialize)]
struct WireReload {
    ok: bool,
    #[serde(default)]
    reloaded: usize,
    #[serde(default)]
    folder: Option<String>,
    #[serde(default)]
    state: Option<String>,
    #[serde(default)]
    display_state: Option<String>,
    #[serde(default)]
    last_error: Option<String>,
    #[serde(default)]
    approval_lines: Option<String>,
    #[serde(default)]
    error: Option<String>,
}

#[derive(Debug, Clone, Deserialize)]
struct WireEval {
    ok: bool,
    #[serde(default)]
    output: Vec<String>,
    #[serde(default)]
    error: Option<String>,
}

#[derive(Debug, Clone, Deserialize)]
struct WireInspect {
    ok: bool,
    #[serde(default)]
    build: String,
    #[serde(default)]
    world_ready: bool,
    #[serde(default)]
    snapshot_provider: bool,
    #[serde(default)]
    server_commands: bool,
    #[serde(default)]
    player_state: Option<InspectPlayerState>,
    #[serde(default)]
    camera_pose: Option<InspectCameraPose>,
    #[serde(default)]
    input_block_flags: Option<InspectInputBlockFlags>,
    #[serde(default)]
    ui_state: Option<InspectUiState>,
    #[serde(default)]
    actors: Vec<InspectActor>,
    #[serde(default)]
    conflicts: Option<HookConflictsSnapshot>,
    #[serde(default)]
    scripts: Vec<DevBridgeScript>,
    #[serde(default)]
    error: Option<String>,
}

#[derive(Debug, Clone, Deserialize)]
struct WireItemSearch {
    ok: bool,
    #[serde(default)]
    items: Vec<ItemSearchHit>,
    #[serde(default)]
    error: Option<String>,
}

#[derive(Debug, Clone, Deserialize)]
struct WireTableSearch {
    ok: bool,
    #[serde(default)]
    table: String,
    #[serde(default)]
    rows: Vec<TableRowHit>,
    #[serde(default)]
    next_cursor: Option<u32>,
    #[serde(default)]
    error: Option<String>,
}

#[derive(Debug, Clone, Deserialize)]
struct WireTweaksPreview {
    ok: bool,
    #[serde(default)]
    applied: usize,
    #[serde(default)]
    error: Option<String>,
}

#[derive(Debug, Clone, Deserialize)]
struct WireTweaksRevert {
    ok: bool,
    #[serde(default)]
    reverted: bool,
    #[serde(default)]
    error: Option<String>,
}

#[derive(Debug, Clone, Deserialize)]
struct WireHooksOverride {
    ok: bool,
    #[serde(default)]
    conflicts: Option<HookConflictsSnapshot>,
    #[serde(default)]
    error: Option<String>,
}

#[derive(Debug, Clone, Deserialize)]
struct WireApproveScript {
    ok: bool,
    #[serde(default)]
    folder: String,
    #[serde(default)]
    restart_required: bool,
    #[serde(default)]
    error: Option<String>,
}

#[derive(Debug, Clone, Deserialize)]
struct WireEventSpy {
    ok: bool,
    #[serde(default)]
    dev_mode: bool,
    #[serde(default)]
    latest_seq: u64,
    #[serde(default)]
    events: Vec<EventSpyEntry>,
    #[serde(default)]
    error: Option<String>,
}

#[derive(Debug, Clone, Deserialize)]
struct WireCustomUiPush {
    ok: bool,
    #[serde(default)]
    owner: String,
    #[serde(default)]
    doc_id: String,
    #[serde(default)]
    surface_shown: bool,
    #[serde(default)]
    error: Option<String>,
}

#[derive(Debug, Clone, Deserialize)]
struct WireCustomUiState {
    ok: bool,
    #[serde(default)]
    owner: String,
    #[serde(default)]
    doc_id: String,
    #[serde(default)]
    error: Option<String>,
}

#[derive(Debug, Clone, Deserialize)]
struct WireCustomUiStatus {
    ok: bool,
    #[serde(default)]
    available: bool,
    #[serde(default)]
    docs: Option<serde_json::Value>,
    #[serde(default)]
    error: Option<String>,
}

enum PipeCall {
    Reply(String),
    Offline(String),
}

fn roundtrip_pipe(pipe_path: &str, request_json: &str) -> PipeCall {
    #[cfg(not(windows))]
    {
        let _ = (pipe_path, request_json);
        PipeCall::Offline("BSX Lua Dev Bridge is only supported on Windows.".to_string())
    }
    #[cfg(windows)]
    {
        const ERROR_FILE_NOT_FOUND: i32 = 2;
        const ERROR_PIPE_BUSY: i32 = 231;
        let mut last_err = None;
        for attempt in 0..8 {
            match std::fs::OpenOptions::new().read(true).write(true).open(pipe_path) {
                Ok(mut file) => {
                    let wire = format!("{request_json}\n");
                    if let Err(e) = file.write_all(wire.as_bytes()).and_then(|_| file.flush()) {
                        return PipeCall::Offline(format!("dev bridge write failed: {e}"));
                    }
                    let mut reader = BufReader::new(file);
                    let mut line = String::new();
                    match reader.read_line(&mut line) {
                        Ok(0) => {
                            return PipeCall::Offline("dev bridge closed before replying".to_string());
                        }
                        Ok(_) => return PipeCall::Reply(line),
                        Err(e) => {
                            return PipeCall::Offline(format!("dev bridge read failed: {e}"));
                        }
                    }
                }
                Err(e) => {
                    let code = e.raw_os_error();
                    if code == Some(ERROR_PIPE_BUSY) && attempt < 7 {
                        std::thread::sleep(Duration::from_millis(20));
                        continue;
                    }
                    if code == Some(ERROR_FILE_NOT_FOUND) || e.kind() == std::io::ErrorKind::NotFound {
                        return PipeCall::Offline(crate::i18n::tr(
                            "Game Dev Bridge offline (launch the game with [Lua] DevMode=1 in BSX.Lua.dll.ini)",
                            &[],
                        ));
                    }
                    last_err = Some(e.to_string());
                    break;
                }
            }
        }
        PipeCall::Offline(last_err.unwrap_or_else(|| "cannot reach BSX Lua Dev Bridge".to_string()))
    }
}

pub fn parse_status_line(line: &str) -> DevBridgeStatus {
    match serde_json::from_str::<WireStatus>(line.trim()) {
        Ok(w) => DevBridgeStatus {
            connected: w.ok,
            build: w.build,
            scripts: w.scripts,
            error: if w.ok { None } else { w.error.or_else(|| Some("bridge error".to_string())) },
        },
        Err(e) => DevBridgeStatus {
            connected: false,
            build: String::new(),
            scripts: Vec::new(),
            error: Some(format!("invalid bridge response: {e}")),
        },
    }
}

pub fn parse_reload_line(line: &str) -> DevBridgeReloadOutcome {
    match serde_json::from_str::<WireReload>(line.trim()) {
        Ok(w) => DevBridgeReloadOutcome {
            connected: true,
            ok: w.ok,
            reloaded: w.reloaded,
            folder: w.folder,
            state: w.state,
            display_state: w.display_state,
            last_error: w.last_error,
            approval_lines: w.approval_lines,
            error: w.error,
        },
        Err(e) => DevBridgeReloadOutcome {
            connected: false,
            ok: false,
            reloaded: 0,
            error: Some(format!("invalid bridge response: {e}")),
            ..Default::default()
        },
    }
}

pub fn parse_eval_line(line: &str) -> DevBridgeEvalOutcome {
    match serde_json::from_str::<WireEval>(line.trim()) {
        Ok(w) => DevBridgeEvalOutcome {
            connected: true,
            ok: w.ok,
            output: w.output,
            error: w.error,
        },
        Err(e) => DevBridgeEvalOutcome {
            connected: false,
            ok: false,
            output: Vec::new(),
            error: Some(format!("invalid bridge response: {e}")),
        },
    }
}

pub fn status() -> DevBridgeStatus {
    match roundtrip_pipe(PIPE_PATH, r#"{"op":"status"}"#) {
        PipeCall::Reply(line) => parse_status_line(&line),
        PipeCall::Offline(reason) => DevBridgeStatus {
            connected: false,
            build: String::new(),
            scripts: Vec::new(),
            error: Some(reason),
        },
    }
}

pub fn reload(folder: Option<&str>) -> DevBridgeReloadOutcome {
    let payload = match folder.map(str::trim).filter(|f| !f.is_empty()) {
        Some(f) => serde_json::json!({ "op": "reload", "folder": f }),
        None => serde_json::json!({ "op": "reload" }),
    };
    match roundtrip_pipe(PIPE_PATH, &payload.to_string()) {
        PipeCall::Reply(line) => parse_reload_line(&line),
        PipeCall::Offline(reason) => DevBridgeReloadOutcome {
            connected: false,
            ok: false,
            reloaded: 0,
            error: Some(reason),
            ..Default::default()
        },
    }
}

pub fn eval(code: &str) -> DevBridgeEvalOutcome {
    let trimmed = code.trim();
    if trimmed.is_empty() {
        return DevBridgeEvalOutcome {
            connected: false,
            ok: false,
            output: Vec::new(),
            error: Some("Enter a Lua snippet or console command first.".to_string()),
        };
    }
    let payload = serde_json::json!({ "op": "eval", "code": trimmed });
    match roundtrip_pipe(PIPE_PATH, &payload.to_string()) {
        PipeCall::Reply(line) => parse_eval_line(&line),
        PipeCall::Offline(reason) => DevBridgeEvalOutcome {
            connected: false,
            ok: false,
            output: Vec::new(),
            error: Some(reason),
        },
    }
}

pub fn parse_inspect_line(line: &str) -> DevBridgeInspectOutcome {
    match serde_json::from_str::<WireInspect>(line.trim()) {
        Ok(w) => DevBridgeInspectOutcome {
            connected: true,
            ok: w.ok,
            build: w.build,
            world_ready: w.world_ready,
            snapshot_provider: w.snapshot_provider,
            server_commands: w.server_commands,
            player_state: w.player_state,
            camera_pose: w.camera_pose,
            input_block_flags: w.input_block_flags,
            ui_state: w.ui_state,
            actors: w.actors,
            conflicts: w.conflicts,
            scripts: w.scripts,
            error: w.error,
        },
        Err(e) => DevBridgeInspectOutcome {
            connected: false,
            ok: false,
            error: Some(format!("invalid bridge response: {e}")),
            ..Default::default()
        },
    }
}

pub fn parse_item_search_line(line: &str) -> DevBridgeItemSearchOutcome {
    match serde_json::from_str::<WireItemSearch>(line.trim()) {
        Ok(w) => DevBridgeItemSearchOutcome {
            connected: true,
            ok: w.ok,
            items: w.items,
            error: w.error,
        },
        Err(e) => DevBridgeItemSearchOutcome {
            connected: false,
            ok: false,
            error: Some(format!("invalid bridge response: {e}")),
            ..Default::default()
        },
    }
}

pub fn parse_table_search_line(line: &str) -> DevBridgeTableSearchOutcome {
    match serde_json::from_str::<WireTableSearch>(line.trim()) {
        Ok(w) => DevBridgeTableSearchOutcome {
            connected: true,
            ok: w.ok,
            table: w.table,
            rows: w.rows,
            next_cursor: w.next_cursor,
            error: w.error,
        },
        Err(e) => DevBridgeTableSearchOutcome {
            connected: false,
            ok: false,
            error: Some(format!("invalid bridge response: {e}")),
            ..Default::default()
        },
    }
}

pub fn parse_tweaks_preview_line(line: &str) -> DevBridgeTweaksPreviewOutcome {
    match serde_json::from_str::<WireTweaksPreview>(line.trim()) {
        Ok(w) => DevBridgeTweaksPreviewOutcome {
            connected: true,
            ok: w.ok,
            applied: w.applied,
            error: w.error,
        },
        Err(e) => DevBridgeTweaksPreviewOutcome {
            connected: false,
            ok: false,
            applied: 0,
            error: Some(format!("invalid bridge response: {e}")),
        },
    }
}

pub fn parse_tweaks_revert_line(line: &str) -> DevBridgeTweaksRevertOutcome {
    match serde_json::from_str::<WireTweaksRevert>(line.trim()) {
        Ok(w) => DevBridgeTweaksRevertOutcome {
            connected: true,
            ok: w.ok,
            reverted: w.reverted,
            error: w.error,
        },
        Err(e) => DevBridgeTweaksRevertOutcome {
            connected: false,
            ok: false,
            reverted: false,
            error: Some(format!("invalid bridge response: {e}")),
        },
    }
}

pub fn parse_hooks_override_line(line: &str) -> DevBridgeHooksOverrideOutcome {
    match serde_json::from_str::<WireHooksOverride>(line.trim()) {
        Ok(w) => DevBridgeHooksOverrideOutcome {
            connected: true,
            ok: w.ok,
            conflicts: w.conflicts,
            error: w.error,
        },
        Err(e) => DevBridgeHooksOverrideOutcome {
            connected: false,
            ok: false,
            conflicts: None,
            error: Some(format!("invalid bridge response: {e}")),
        },
    }
}

pub fn parse_approve_script_line(line: &str) -> DevBridgeApproveOutcome {
    match serde_json::from_str::<WireApproveScript>(line.trim()) {
        Ok(w) => DevBridgeApproveOutcome {
            connected: true,
            ok: w.ok,
            folder: w.folder,
            restart_required: w.restart_required,
            error: w.error,
        },
        Err(e) => DevBridgeApproveOutcome {
            connected: false,
            ok: false,
            error: Some(format!("invalid bridge response: {e}")),
            ..Default::default()
        },
    }
}

pub fn parse_event_spy_line(line: &str) -> DevBridgeEventSpyOutcome {
    match serde_json::from_str::<WireEventSpy>(line.trim()) {
        Ok(w) => DevBridgeEventSpyOutcome {
            connected: true,
            ok: w.ok,
            dev_mode: w.dev_mode,
            latest_seq: w.latest_seq,
            events: w.events,
            error: w.error,
        },
        Err(e) => DevBridgeEventSpyOutcome {
            connected: false,
            ok: false,
            error: Some(format!("invalid bridge response: {e}")),
            ..Default::default()
        },
    }
}

pub fn parse_custom_ui_push_line(line: &str) -> DevBridgeCustomUiPushOutcome {
    match serde_json::from_str::<WireCustomUiPush>(line.trim()) {
        Ok(w) => DevBridgeCustomUiPushOutcome {
            connected: true,
            ok: w.ok,
            owner: w.owner,
            doc_id: w.doc_id,
            surface_shown: w.surface_shown,
            error: w.error,
        },
        Err(e) => DevBridgeCustomUiPushOutcome {
            connected: false,
            ok: false,
            error: Some(format!("invalid bridge response: {e}")),
            ..Default::default()
        },
    }
}

pub fn parse_custom_ui_state_line(line: &str) -> DevBridgeCustomUiStateOutcome {
    match serde_json::from_str::<WireCustomUiState>(line.trim()) {
        Ok(w) => DevBridgeCustomUiStateOutcome {
            connected: true,
            ok: w.ok,
            owner: w.owner,
            doc_id: w.doc_id,
            error: w.error,
        },
        Err(e) => DevBridgeCustomUiStateOutcome {
            connected: false,
            ok: false,
            error: Some(format!("invalid bridge response: {e}")),
            ..Default::default()
        },
    }
}

pub fn parse_custom_ui_status_line(line: &str) -> DevBridgeCustomUiStatusOutcome {
    match serde_json::from_str::<WireCustomUiStatus>(line.trim()) {
        Ok(w) => DevBridgeCustomUiStatusOutcome {
            connected: true,
            ok: w.ok,
            available: w.available,
            docs: match w.docs {
                Some(serde_json::Value::Null) | None => serde_json::Value::Array(Vec::new()),
                Some(v) => v,
            },
            error: w.error,
        },
        Err(e) => DevBridgeCustomUiStatusOutcome {
            connected: false,
            ok: false,
            error: Some(format!("invalid bridge response: {e}")),
            ..Default::default()
        },
    }
}

pub fn inspect() -> DevBridgeInspectOutcome {
    match roundtrip_pipe(PIPE_PATH, r#"{"op":"inspect"}"#) {
        PipeCall::Reply(line) => parse_inspect_line(&line),
        PipeCall::Offline(reason) => DevBridgeInspectOutcome {
            connected: false,
            ok: false,
            error: Some(reason),
            ..Default::default()
        },
    }
}

pub fn item_search(query: &str, limit: Option<u32>) -> DevBridgeItemSearchOutcome {
    let payload = serde_json::json!({
        "op": "item_search",
        "query": query.trim(),
        "limit": limit.unwrap_or(50).clamp(1, 100),
    });
    match roundtrip_pipe(PIPE_PATH, &payload.to_string()) {
        PipeCall::Reply(line) => parse_item_search_line(&line),
        PipeCall::Offline(reason) => DevBridgeItemSearchOutcome {
            connected: false,
            ok: false,
            error: Some(reason),
            ..Default::default()
        },
    }
}

pub fn table_search(
    table: &str,
    query: &str,
    limit: Option<u32>,
    cursor: Option<u32>,
) -> DevBridgeTableSearchOutcome {
    let payload = serde_json::json!({
        "op": "table_search",
        "table": table.trim(),
        "query": query.trim(),
        "limit": limit.unwrap_or(50).clamp(1, 100),
        "cursor": cursor.unwrap_or(0),
    });
    match roundtrip_pipe(PIPE_PATH, &payload.to_string()) {
        PipeCall::Reply(line) => parse_table_search_line(&line),
        PipeCall::Offline(reason) => DevBridgeTableSearchOutcome {
            connected: false,
            ok: false,
            table: table.trim().to_string(),
            error: Some(reason),
            ..Default::default()
        },
    }
}

pub fn tweaks_preview(tweaks_json: &str) -> DevBridgeTweaksPreviewOutcome {
    if tweaks_json.trim().is_empty() {
        return DevBridgeTweaksPreviewOutcome {
            connected: false,
            ok: false,
            applied: 0,
            error: Some("tweaks.json payload is empty".to_string()),
        };
    }
    let payload = serde_json::json!({
        "op": "tweaks_preview",
        "tweaks_json": tweaks_json,
    });
    match roundtrip_pipe(PIPE_PATH, &payload.to_string()) {
        PipeCall::Reply(line) => parse_tweaks_preview_line(&line),
        PipeCall::Offline(reason) => DevBridgeTweaksPreviewOutcome {
            connected: false,
            ok: false,
            applied: 0,
            error: Some(reason),
        },
    }
}

pub fn tweaks_revert() -> DevBridgeTweaksRevertOutcome {
    match roundtrip_pipe(PIPE_PATH, r#"{"op":"tweaks_revert"}"#) {
        PipeCall::Reply(line) => parse_tweaks_revert_line(&line),
        PipeCall::Offline(reason) => DevBridgeTweaksRevertOutcome {
            connected: false,
            ok: false,
            reverted: false,
            error: Some(reason),
        },
    }
}

pub fn hooks_override(
    channel: Option<&str>,
    script_id: Option<&str>,
    priority: Option<i32>,
    muted: Option<bool>,
    clear: bool,
) -> DevBridgeHooksOverrideOutcome {
    let mut obj = serde_json::Map::new();
    obj.insert("op".into(), serde_json::json!("hooks_override"));
    if clear {
        obj.insert("clear".into(), serde_json::json!(true));
    } else {
        let ch = channel.unwrap_or("").trim();
        let sid = script_id.unwrap_or("").trim();
        if ch.is_empty() || sid.is_empty() {
            return DevBridgeHooksOverrideOutcome {
                connected: false,
                ok: false,
                conflicts: None,
                error: Some("channel and script_id are required".to_string()),
            };
        }
        obj.insert("channel".into(), serde_json::json!(ch));
        obj.insert("script_id".into(), serde_json::json!(sid));
        if let Some(p) = priority {
            obj.insert("has_priority".into(), serde_json::json!(true));
            obj.insert("priority".into(), serde_json::json!(p.clamp(-1000, 1000)));
        }
        if let Some(m) = muted {
            obj.insert("has_muted".into(), serde_json::json!(true));
            obj.insert("muted".into(), serde_json::json!(m));
        }
    }
    let payload = serde_json::Value::Object(obj).to_string();
    match roundtrip_pipe(PIPE_PATH, &payload) {
        PipeCall::Reply(line) => parse_hooks_override_line(&line),
        PipeCall::Offline(reason) => DevBridgeHooksOverrideOutcome {
            connected: false,
            ok: false,
            conflicts: None,
            error: Some(reason),
        },
    }
}

pub fn approve_script(folder: &str, caps_mask: u32) -> DevBridgeApproveOutcome {
    let trimmed = folder.trim();
    if trimmed.is_empty() {
        return DevBridgeApproveOutcome {
            connected: false,
            ok: false,
            error: Some("folder is required".to_string()),
            ..Default::default()
        };
    }
    let payload = serde_json::json!({
        "op": "approve_script",
        "folder": trimmed,
        "caps_mask": caps_mask,
    });
    match roundtrip_pipe(PIPE_PATH, &payload.to_string()) {
        PipeCall::Reply(line) => parse_approve_script_line(&line),
        PipeCall::Offline(reason) => DevBridgeApproveOutcome {
            connected: false,
            ok: false,
            error: Some(reason),
            ..Default::default()
        },
    }
}

pub fn event_spy(since_seq: Option<u64>, limit: Option<u32>, filter: Option<&str>) -> DevBridgeEventSpyOutcome {
    let mut obj = serde_json::Map::new();
    obj.insert("op".into(), serde_json::json!("event_spy"));
    obj.insert("since_seq".into(), serde_json::json!(since_seq.unwrap_or(0)));
    obj.insert("limit".into(), serde_json::json!(limit.unwrap_or(50).clamp(1, 200)));
    if let Some(f) = filter.map(str::trim).filter(|s| !s.is_empty()) {
        obj.insert("filter".into(), serde_json::json!(f));
    }
    let payload = serde_json::Value::Object(obj).to_string();
    match roundtrip_pipe(PIPE_PATH, &payload) {
        PipeCall::Reply(line) => parse_event_spy_line(&line),
        PipeCall::Offline(reason) => DevBridgeEventSpyOutcome {
            connected: false,
            ok: false,
            error: Some(reason),
            ..Default::default()
        },
    }
}

pub const DEFAULT_CUSTOM_UI_OWNER: &str = "__studio_preview__";
pub const MAX_CUSTOM_UI_JSON_BYTES: usize = 256 * 1024;

fn valid_custom_ui_doc_id(doc_id: &str) -> bool {
    !doc_id.is_empty()
        && doc_id.len() <= 64
        && !doc_id.starts_with('.')
        && !doc_id.ends_with('.')
        && !doc_id.contains("..")
        && doc_id
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'_' | b'.' | b'-'))
}

pub fn build_custom_ui_push_request(
    owner: Option<&str>,
    doc_id: &str,
    ui_json: &str,
    state: Option<&serde_json::Value>,
    show_surface: Option<&str>,
) -> std::result::Result<serde_json::Value, String> {
    let clean_doc = doc_id.trim();
    if !valid_custom_ui_doc_id(clean_doc) {
        return Err("doc_id must be 1..64 ASCII characters [A-Za-z0-9_.-]".to_string());
    }
    if ui_json.trim().is_empty() {
        return Err("ui.json payload is empty".to_string());
    }
    if ui_json.len() > MAX_CUSTOM_UI_JSON_BYTES {
        return Err(format!(
            "ui.json payload exceeds {} KiB limit",
            MAX_CUSTOM_UI_JSON_BYTES / 1024
        ));
    }
    let clean_owner = owner
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .unwrap_or(DEFAULT_CUSTOM_UI_OWNER);
    let mut obj = serde_json::Map::new();
    obj.insert("op".into(), serde_json::json!("custom_ui_push"));
    obj.insert("owner".into(), serde_json::json!(clean_owner));
    obj.insert("doc_id".into(), serde_json::json!(clean_doc));
    obj.insert("ui_json".into(), serde_json::json!(ui_json));
    if let Some(st) = state.filter(|v| !v.is_null()) {
        obj.insert("state".into(), st.clone());
    }
    if let Some(surf) = show_surface.map(str::trim).filter(|s| !s.is_empty()) {
        obj.insert("show_surface".into(), serde_json::json!(surf));
    }
    Ok(serde_json::Value::Object(obj))
}

pub fn build_custom_ui_state_request(
    owner: Option<&str>,
    doc_id: &str,
    state: &serde_json::Value,
) -> std::result::Result<serde_json::Value, String> {
    let clean_doc = doc_id.trim();
    if !valid_custom_ui_doc_id(clean_doc) {
        return Err("doc_id must be 1..64 ASCII characters [A-Za-z0-9_.-]".to_string());
    }
    match state {
        serde_json::Value::Object(_) => {}
        serde_json::Value::String(s) if !s.trim().is_empty() => {}
        _ => return Err("state must be a JSON object or non-empty JSON string".to_string()),
    }
    let clean_owner = owner
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .unwrap_or(DEFAULT_CUSTOM_UI_OWNER);
    Ok(serde_json::json!({
        "op": "custom_ui_state",
        "owner": clean_owner,
        "doc_id": clean_doc,
        "state": state,
    }))
}

pub fn custom_ui_push(
    owner: Option<&str>,
    doc_id: &str,
    ui_json: &str,
    state: Option<&serde_json::Value>,
    show_surface: Option<&str>,
) -> DevBridgeCustomUiPushOutcome {
    let payload = match build_custom_ui_push_request(owner, doc_id, ui_json, state, show_surface) {
        Ok(v) => v,
        Err(msg) => {
            return DevBridgeCustomUiPushOutcome {
                connected: false,
                ok: false,
                error: Some(msg),
                ..Default::default()
            };
        }
    };
    match roundtrip_pipe(PIPE_PATH, &payload.to_string()) {
        PipeCall::Reply(line) => parse_custom_ui_push_line(&line),
        PipeCall::Offline(reason) => DevBridgeCustomUiPushOutcome {
            connected: false,
            ok: false,
            error: Some(reason),
            ..Default::default()
        },
    }
}

pub fn custom_ui_state(
    owner: Option<&str>,
    doc_id: &str,
    state: &serde_json::Value,
) -> DevBridgeCustomUiStateOutcome {
    let payload = match build_custom_ui_state_request(owner, doc_id, state) {
        Ok(v) => v,
        Err(msg) => {
            return DevBridgeCustomUiStateOutcome {
                connected: false,
                ok: false,
                error: Some(msg),
                ..Default::default()
            };
        }
    };
    match roundtrip_pipe(PIPE_PATH, &payload.to_string()) {
        PipeCall::Reply(line) => parse_custom_ui_state_line(&line),
        PipeCall::Offline(reason) => DevBridgeCustomUiStateOutcome {
            connected: false,
            ok: false,
            error: Some(reason),
            ..Default::default()
        },
    }
}

pub fn custom_ui_status() -> DevBridgeCustomUiStatusOutcome {
    match roundtrip_pipe(PIPE_PATH, r#"{"op":"custom_ui_status"}"#) {
        PipeCall::Reply(line) => parse_custom_ui_status_line(&line),
        PipeCall::Offline(reason) => DevBridgeCustomUiStatusOutcome {
            connected: false,
            ok: false,
            error: Some(reason),
            ..Default::default()
        },
    }
}

pub fn build_ui_panels_request(owner: Option<&str>) -> std::result::Result<serde_json::Value, String> {
    let mut obj = serde_json::Map::new();
    obj.insert("op".into(), serde_json::json!("ui_panels"));
    if let Some(clean) = owner.map(str::trim).filter(|s| !s.is_empty()) {
        if !crate::scripter::valid_ui_skin_owner(clean) {
            return Err(format!(
                "invalid owner {clean:?}: must be 1..63 ASCII characters [A-Za-z0-9_.-] without '..' or path separators"
            ));
        }
        obj.insert("owner".into(), serde_json::json!(clean));
    }
    Ok(serde_json::Value::Object(obj))
}

pub fn build_ui_skin_push_request(
    owner: &str,
    skin_json: &str,
    persist: bool,
) -> std::result::Result<serde_json::Value, String> {
    let clean_owner = owner.trim();
    if !crate::scripter::valid_ui_skin_owner(clean_owner) {
        return Err(format!(
            "invalid skin owner {clean_owner:?}: must be 1..63 ASCII characters [A-Za-z0-9_.-] without '..' or path separators"
        ));
    }
    let _ = crate::scripter::validate_ui_skin_json(skin_json)?;
    Ok(serde_json::json!({
        "op": "ui_skin_push",
        "owner": clean_owner,
        "json": skin_json,
        "persist": persist,
    }))
}

pub fn build_ui_skin_get_request(owner: &str) -> std::result::Result<serde_json::Value, String> {
    let clean_owner = owner.trim();
    if !crate::scripter::valid_ui_skin_owner(clean_owner) {
        return Err(format!(
            "invalid skin owner {clean_owner:?}: must be 1..63 ASCII characters [A-Za-z0-9_.-] without '..' or path separators"
        ));
    }
    Ok(serde_json::json!({
        "op": "ui_skin_get",
        "owner": clean_owner,
    }))
}

pub fn build_ui_skin_clear_request(
    owner: &str,
    delete_file: bool,
) -> std::result::Result<serde_json::Value, String> {
    let clean_owner = owner.trim();
    if !crate::scripter::valid_ui_skin_owner(clean_owner) {
        return Err(format!(
            "invalid skin owner {clean_owner:?}: must be 1..63 ASCII characters [A-Za-z0-9_.-] without '..' or path separators"
        ));
    }
    Ok(serde_json::json!({
        "op": "ui_skin_clear",
        "owner": clean_owner,
        "delete_file": delete_file,
    }))
}

pub fn build_ui_skin_list_request() -> serde_json::Value {
    serde_json::json!({ "op": "ui_skin_list" })
}

pub fn parse_ui_bridge_reply(line: &str) -> std::result::Result<serde_json::Value, String> {
    let val: serde_json::Value =
        serde_json::from_str(line.trim()).map_err(|e| format!("invalid bridge response: {e}"))?;
    let Some(obj) = val.as_object() else {
        return Err("invalid bridge response: expected JSON object".to_string());
    };
    if obj.get("ok").and_then(serde_json::Value::as_bool) == Some(false) {
        let msg = obj
            .get("error")
            .and_then(serde_json::Value::as_str)
            .unwrap_or("bridge request failed");
        return Err(msg.to_string());
    }
    Ok(val)
}

pub fn ui_panels(owner: Option<&str>) -> std::result::Result<serde_json::Value, String> {
    let payload = build_ui_panels_request(owner)?;
    match roundtrip_pipe(PIPE_PATH, &payload.to_string()) {
        PipeCall::Reply(line) => parse_ui_bridge_reply(&line),
        PipeCall::Offline(reason) => Err(reason),
    }
}

pub fn ui_skin_push(
    owner: &str,
    skin_json: &str,
    persist: bool,
) -> std::result::Result<serde_json::Value, String> {
    let payload = build_ui_skin_push_request(owner, skin_json, persist)?;
    match roundtrip_pipe(PIPE_PATH, &payload.to_string()) {
        PipeCall::Reply(line) => parse_ui_bridge_reply(&line),
        PipeCall::Offline(reason) => Err(reason),
    }
}

pub fn ui_skin_get(owner: &str) -> std::result::Result<serde_json::Value, String> {
    let payload = build_ui_skin_get_request(owner)?;
    match roundtrip_pipe(PIPE_PATH, &payload.to_string()) {
        PipeCall::Reply(line) => parse_ui_bridge_reply(&line),
        PipeCall::Offline(reason) => Err(reason),
    }
}

pub fn ui_skin_clear(owner: &str, delete_file: bool) -> std::result::Result<serde_json::Value, String> {
    let payload = build_ui_skin_clear_request(owner, delete_file)?;
    match roundtrip_pipe(PIPE_PATH, &payload.to_string()) {
        PipeCall::Reply(line) => parse_ui_bridge_reply(&line),
        PipeCall::Offline(reason) => Err(reason),
    }
}

pub fn ui_skin_list() -> std::result::Result<serde_json::Value, String> {
    let payload = build_ui_skin_list_request();
    match roundtrip_pipe(PIPE_PATH, &payload.to_string()) {
        PipeCall::Reply(line) => parse_ui_bridge_reply(&line),
        PipeCall::Offline(reason) => Err(reason),
    }
}

/// Parses CDAL/hooks.log to detect `.asi` hook chains with multiple owners,
/// foreign patches, or refused hooks so Studio can show `.asi` interop hints.
pub fn asi_hook_overlaps(bin64: &std::path::Path) -> AsiHookOverlapsReport {
    let normalized = crate::doctor::normalize_game_path(bin64);
    let path = normalized.join("CDAL").join("hooks.log");
    let path_str = path.display().to_string();
    if !path.is_file() {
        return AsiHookOverlapsReport {
            path: path_str,
            exists: false,
            overlaps: Vec::new(),
            error: None,
        };
    }
    match crate::hookslog::read_from(&path, 0, 0) {
        Ok(chunk) => {
            let mut chains: std::collections::BTreeMap<String, (Option<u32>, Vec<String>, String)> =
                std::collections::BTreeMap::new();
            let mut issues: Vec<AsiHookOverlap> = Vec::new();
            for e in &chunk.entries {
                let site = e
                    .at
                    .clone()
                    .or_else(|| e.id.map(|id| format!("id {id}")))
                    .unwrap_or_else(|| "unknown site".to_string());
                if !e.chain.is_empty() {
                    chains.insert(site.clone(), (e.id, e.chain.clone(), e.text.clone()));
                }
                if matches!(e.kind, crate::hookslog::Kind::Refused | crate::hookslog::Kind::Foreign) {
                    let kind = match e.kind {
                        crate::hookslog::Kind::Refused => "refused",
                        crate::hookslog::Kind::Foreign => "foreign",
                        _ => "other",
                    }
                    .to_string();
                    let mut owners = Vec::new();
                    if let Some(o) = &e.owner {
                        owners.push(o.clone());
                    }
                    issues.push(AsiHookOverlap {
                        site,
                        id: e.id,
                        kind,
                        owners,
                        detail: e.text.clone(),
                        advice: e.advice.clone(),
                    });
                }
            }
            let mut overlaps: Vec<AsiHookOverlap> = chains
                .into_iter()
                .filter(|(_, (_, owners, _))| owners.len() > 1)
                .map(|(site, (id, owners, detail))| AsiHookOverlap {
                    site,
                    id,
                    kind: "chain".to_string(),
                    owners,
                    detail,
                    advice: Some(
                        "Shared CDAL hook chain active across multiple mods (called in listed chain order).".to_string(),
                    ),
                })
                .collect();
            overlaps.extend(issues);
            AsiHookOverlapsReport {
                path: path_str,
                exists: true,
                overlaps,
                error: None,
            }
        }
        Err(e) => AsiHookOverlapsReport {
            path: path_str,
            exists: true,
            overlaps: Vec::new(),
            error: Some(e.to_string()),
        },
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn offline_pipe_reports_cleanly() {
        let res = roundtrip_pipe(r"\\.\pipe\BSX.Lua.DevBridge.DefinitelyAbsent.99999", r#"{"op":"ping"}"#);
        assert!(matches!(res, PipeCall::Offline(_)));
    }

    #[test]
    fn parses_wire_replies() {
        let st = parse_status_line(
            r#"{"ok":true,"protocol":1,"build":"1.0.0.3732","scripts":[{"folder":"hud","name":"HUD","state":"on","display_state":"on","lua_api":3,"errors":0,"paused":false,"last_error":""}]}"#,
        );
        assert!(st.connected);
        assert_eq!(st.build, "1.0.0.3732");
        assert_eq!(st.scripts.len(), 1);
        assert_eq!(st.scripts[0].folder, "hud");

        let rel = parse_reload_line(
            r#"{"ok":true,"reloaded":1,"folder":"hud","state":"on","display_state":"on"}"#,
        );
        assert!(rel.connected && rel.ok && rel.reloaded == 1);
        assert_eq!(rel.folder.as_deref(), Some("hud"));

        let ev = parse_eval_line(r#"{"ok":true,"output":["> =40+2","42"]}"#);
        assert!(ev.connected && ev.ok);
        assert_eq!(ev.output, vec!["> =40+2", "42"]);

        let empty = eval("   ");
        assert!(!empty.ok && empty.error.is_some());

        let insp = parse_inspect_line(
            r#"{"ok":true,"build":"1.0.0.3732","world_ready":true,"snapshot_provider":true,"server_commands":true,"player_state":{"controlled_key":100,"in_battle":true},"camera_pose":{"x":1,"y":2,"z":3,"fov":70,"roll_deg":0,"fwd_x":0,"fwd_y":0,"fwd_z":1},"ui_state":{"available":true,"world_map_open":true,"main_menu_open":false,"menu_open":true,"menu_time_scale":0.25,"active_control_count":12},"actors":[{"key":100,"controlled":true,"distance":0,"name":"Player"}],"conflicts":{"channels":[{"channel":"on_move_speed","winner":"mod_a","conflict":false,"entries":[]}],"overrides":[]},"scripts":[]}"#,
        );
        assert!(insp.connected && insp.ok && insp.world_ready);
        assert_eq!(insp.player_state.as_ref().and_then(|p| p.in_battle), Some(true));
        assert_eq!(insp.ui_state.as_ref().map(|u| u.world_map_open), Some(true));
        assert_eq!(insp.ui_state.as_ref().map(|u| u.active_control_count), Some(12));
        assert_eq!(insp.actors.len(), 1);

        let audio_tbl = parse_table_search_line(
            r#"{"ok":true,"table":"audio_observed","rows":[{"row":0,"key":12345,"internal_name":"Play_UI","display_name":"Play_UI","event_id":12345,"obj_id":7,"count":4}],"next_cursor":null}"#,
        );
        assert!(audio_tbl.connected && audio_tbl.ok && audio_tbl.rows.len() == 1);
        assert_eq!(audio_tbl.rows[0].event_id, Some(12345));
        assert_eq!(audio_tbl.rows[0].count, Some(4));

        let items = parse_item_search_line(
            r#"{"ok":true,"items":[{"row":1980,"key":1980,"internal_name":"Potion","display_name":"HP Potion","max_stack":99,"max_durability":0,"dyeable":false,"cooldown_ms":250}]}"#,
        );
        assert!(items.connected && items.ok && items.items.len() == 1);
        assert_eq!(items.items[0].row, 1980);
        assert_eq!(items.items[0].cooldown_ms, 250);

        let tbl = parse_table_search_line(
            r#"{"ok":true,"table":"stores","rows":[{"row":1,"key":10,"internal_name":"Store_1","sell_percents":150,"is_blocked":false}],"next_cursor":2}"#,
        );
        assert!(tbl.connected && tbl.ok && tbl.table == "stores" && tbl.rows.len() == 1);
        assert_eq!(tbl.rows[0].sell_percents, Some(150));
        assert_eq!(tbl.next_cursor, Some(2));

        let prev = parse_tweaks_preview_line(r#"{"ok":true,"applied":3}"#);
        assert!(prev.connected && prev.ok && prev.applied == 3);

        let spy = parse_event_spy_line(
            r#"{"ok":true,"dev_mode":true,"latest_seq":7,"events":[{"seq":7,"ts_ms":250,"name":"battle_state","summary":"in_battle=true","subscribers":2}]}"#,
        );
        assert!(spy.connected && spy.ok && spy.dev_mode && spy.latest_seq == 7 && spy.events.len() == 1);
        assert_eq!(spy.events[0].name, "battle_state");
        assert_eq!(game_launch_uri(), "steam://rungameid/3321460");
    }

    #[test]
    fn parses_asi_hook_overlaps_from_hooks_log() {
        let dir = std::env::temp_dir().join(format!("cdal-overlaps-test-{}", std::process::id()));
        let cdal_dir = dir.join("CDAL");
        let _ = std::fs::create_dir_all(&cdal_dir);
        std::fs::write(
            cdal_dir.join("hooks.log"),
            "2026-11-24 12:00:00  hook function exe+0x1234 (Test::Fn) owner=ModOne priority=0; chain: ModOne(0)\n\
             2026-11-24 12:00:01  hook function exe+0x1234 (Test::Fn) owner=ModTwo priority=0; chain: ModOne(0) > ModTwo(0)\n\
             2026-11-24 12:00:02  refused patch at exe+0x9999 for BadMod: overlaps OtherMod\n",
        )
        .unwrap();
        let rep = asi_hook_overlaps(&dir);
        let _ = std::fs::remove_dir_all(&dir);
        assert!(rep.exists && rep.overlaps.len() == 2);
        assert_eq!(rep.overlaps[0].kind, "chain");
        assert_eq!(rep.overlaps[0].owners, vec!["ModOne".to_string(), "ModTwo".to_string()]);
        assert_eq!(rep.overlaps[1].kind, "refused");
    }

    #[test]
    fn serializes_and_parses_custom_ui_bridge_commands() {
        let state = serde_json::json!({"enabled": true, "intensity": 75});
        let req = build_custom_ui_push_request(
            Some("my_hud"),
            "main",
            r#"{"schema":"bsx.ui/1","id":"main","surfaces":[]}"#,
            Some(&state),
            Some("main_drawer"),
        )
        .unwrap();
        assert_eq!(req["op"], "custom_ui_push");
        assert_eq!(req["owner"], "my_hud");
        assert_eq!(req["doc_id"], "main");
        assert_eq!(req["show_surface"], "main_drawer");
        assert_eq!(req["state"]["intensity"], 75);

        let default_owner = build_custom_ui_push_request(
            Some("   "),
            "preview_doc",
            r#"{"schema":"bsx.ui/1"}"#,
            None,
            None,
        )
        .unwrap();
        assert_eq!(default_owner["owner"], DEFAULT_CUSTOM_UI_OWNER);
        assert!(default_owner.get("state").is_none());
        assert!(default_owner.get("show_surface").is_none());

        assert!(build_custom_ui_push_request(None, "../bad", "{}", None, None).is_err());
        assert!(build_custom_ui_push_request(None, "main", "   ", None, None).is_err());

        let state_req = build_custom_ui_state_request(None, "main", &state).unwrap();
        assert_eq!(state_req["op"], "custom_ui_state");
        assert_eq!(state_req["owner"], DEFAULT_CUSTOM_UI_OWNER);
        assert_eq!(state_req["doc_id"], "main");
        assert_eq!(state_req["state"]["enabled"], true);
        assert!(build_custom_ui_state_request(None, "main", &serde_json::json!(42)).is_err());

        let push_ok = parse_custom_ui_push_line(
            r#"{"ok":true,"owner":"my_hud","doc_id":"main","surface_shown":true}"#,
        );
        assert!(push_ok.connected && push_ok.ok && push_ok.surface_shown);
        assert_eq!(push_ok.owner, "my_hud");
        assert_eq!(push_ok.doc_id, "main");

        let push_err = parse_custom_ui_push_line(r#"{"ok":false,"error":"BSX.CustomUI/1 unavailable"}"#);
        assert!(push_err.connected && !push_err.ok);
        assert_eq!(push_err.error.as_deref(), Some("BSX.CustomUI/1 unavailable"));

        let st_ok = parse_custom_ui_state_line(r#"{"ok":true,"owner":"my_hud","doc_id":"main"}"#);
        assert!(st_ok.connected && st_ok.ok && st_ok.owner == "my_hud" && st_ok.doc_id == "main");

        let status_on = parse_custom_ui_status_line(
            r#"{"ok":true,"available":true,"docs":[{"owner":"my_hud","doc_id":"main","surfaces":["main_drawer"]}]}"#,
        );
        assert!(status_on.connected && status_on.ok && status_on.available);
        assert_eq!(status_on.docs.as_array().map(|a| a.len()), Some(1));

        let status_off = parse_custom_ui_status_line(r#"{"ok":true,"available":false,"docs":[]}"#);
        assert!(status_off.connected && status_off.ok && !status_off.available);
        assert_eq!(status_off.docs.as_array().map(|a| a.len()), Some(0));

        let bad_json = parse_custom_ui_status_line("not-json");
        assert!(!bad_json.connected && !bad_json.ok && bad_json.error.is_some());
    }

    #[test]
    fn serializes_and_parses_ui_panels_and_ui_skin_bridge_commands() {
        let all_panels = build_ui_panels_request(None).unwrap();
        assert_eq!(all_panels["op"], "ui_panels");
        assert!(all_panels.get("owner").is_none());

        let one_panel = build_ui_panels_request(Some("crimson_frame")).unwrap();
        assert_eq!(one_panel["op"], "ui_panels");
        assert_eq!(one_panel["owner"], "crimson_frame");
        assert!(build_ui_panels_request(Some("../escape")).is_err());

        let skin_json = r#"{"schema":"bsx.skin/1","owner":"crimson_frame","enabled":true,"style":{"radius":2}}"#;
        let push_req = build_ui_skin_push_request("crimson_frame", skin_json, true).unwrap();
        assert_eq!(push_req["op"], "ui_skin_push");
        assert_eq!(push_req["owner"], "crimson_frame");
        assert_eq!(push_req["json"], skin_json);
        assert_eq!(push_req["persist"], true);
        assert!(build_ui_skin_push_request("../bad", skin_json, true).is_err());
        assert!(build_ui_skin_push_request("crimson_frame", "not-json", true).is_err());

        let get_req = build_ui_skin_get_request("crimson_frame").unwrap();
        assert_eq!(get_req["op"], "ui_skin_get");
        assert_eq!(get_req["owner"], "crimson_frame");
        assert!(build_ui_skin_get_request("a/b").is_err());

        let clear_req = build_ui_skin_clear_request("crimson_frame", false).unwrap();
        assert_eq!(clear_req["op"], "ui_skin_clear");
        assert_eq!(clear_req["owner"], "crimson_frame");
        assert_eq!(clear_req["delete_file"], false);
        assert!(build_ui_skin_clear_request("", true).is_err());

        let list_req = build_ui_skin_list_request();
        assert_eq!(list_req["op"], "ui_skin_list");

        let panels_ok = parse_ui_bridge_reply(
            r#"{"ok":true,"source":"live","panels":[{"panel_id":1,"owner":"crimson_frame","title":"Crimson Frame","widgets":[]}]}"#,
        )
        .unwrap();
        assert_eq!(panels_ok["source"], "live");
        assert_eq!(panels_ok["panels"][0]["owner"], "crimson_frame");

        let skin_ok = parse_ui_bridge_reply(r#"{"ok":true,"owner":"crimson_frame","persisted":true}"#).unwrap();
        assert_eq!(skin_ok["ok"], true);
        assert_eq!(skin_ok["persisted"], true);

        let err_reply = parse_ui_bridge_reply(
            r#"{"ok":false,"error":"BSX.UiSkin/1 unavailable (enable BSX.Overlay)"}"#,
        )
        .unwrap_err();
        assert!(err_reply.contains("BSX.UiSkin/1 unavailable"));
        assert!(parse_ui_bridge_reply("not-json").is_err());
        assert!(parse_ui_bridge_reply("[]").is_err());
    }
}
