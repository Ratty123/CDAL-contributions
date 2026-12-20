// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Load the editor modules with the same TypeScript and JSON transforms as
// the desktop build. No WebView, game files, deploy tools or network ports.
import test, { after } from "node:test";
import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { createServer } from "vite";

const server = await createServer({
  configFile: false, appType:"custom", logLevel:"error",
  server: { middlewareMode:true, hmr:false, watch:null },
  optimizeDeps:{ noDiscovery:true },
});
after(() => server.close());
const load = name => server.ssrLoadModule("/src/lib/"+name+".ts");
const schema = await load("ui_schema");
const codegen = await load("ui_codegen");
const layers = await load("ui_layers");
const vectors = await load("ui_vectors");
const skins = await load("ui_skin");
const components = await load("ui_components");
const palettes = await load("ui_palette");
const templates = await load("ui_theme_presets");
const live = await load("ui_live");
const starters = ["photo","world","wardrobe","camera_studio","lens","mixer","waypoint","focus","performance"];

const raw = name => readFile(new URL("../../../bsx/overlay/layouts/"+name+".json",import.meta.url),"utf8");
const doc = async name => {
  const {doc,error,warnings} = schema.parseUiDocument(await raw(name));
  assert.equal(error,"");
  assert.deepEqual(warnings,[]);
  return doc;
};
const node = (d,id) => schema.findNodeById(d,id).node;
const hit = (id,rect,parent="lens") => ({id,kind:"node",parent,rect});
const part = key => components.library.find(c=>c.key===key);

test("click-drag an individual button at 150% and preserve siblings", async () => {
  const original=await doc("lens");
  const button=hit("portrait",[30,60,264,70.5]);
  const next=layers.transform(original,button,["portrait"],false,-30,-24,1.5);
  assert.equal(node(next,"portrait").x,node(original,"portrait").x-20);
  assert.equal(node(next,"portrait").y,node(original,"portrait").y-16);
  assert.deepEqual(node(next,"landscape"),node(original,"landscape"));
  assert.deepEqual(node(next,"portrait").set_state,node(original,"portrait").set_state);
  const a=node(next,"portrait");
  const sized=layers.transform(next,button,["portrait"],true,30,18,1.5,"nw");
  const b=node(sized,"portrait");
  assert.equal(b.x,a.x-20);
  assert.equal(b.y,a.y-12);
  assert.equal(b.w+b.x,a.w+a.x);
  assert.equal(b.h+b.y,a.h+a.y);
});

test("high DPI transforms use the full measured box and keep flow offsets separate", async () => {
  const d=await doc("camera_studio");
  const box=hit("roll",[300,120,128,40],"camera");
  box.full=[300,120,406,88];
  const moved=layers.transform(d,box,["roll"],false,24,16,2);
  assert.equal(node(moved,"roll").offset_x,12);
  assert.equal(node(moved,"roll").offset_y,8);
  assert.equal(node(moved,"roll").x,undefined);
  assert.deepEqual(node(moved,"speed"),node(d,"speed"));
  const resized=layers.transform(d,box,["roll"],true,14,0,2);
  assert.equal(node(resized,"roll").w,210);
});

test("group and ungroup layers without moving or unlocking descendants", async () => {
  const d=await doc("lens"),s=d.surfaces[0];
  const ids=["landscape","portrait"];
  const attrs=ids.map(k=>node(d,k)).map(({x,y,w,h})=>[x,y,w,h]);
  const items=attrs.map(([x,y,w,h],i)=>hit(ids[i],[10+2*x,50+2*y,2*w,2*h]));
  const measures={scale:2,width:3840,height:2160,items:[hit("",[10,50,1096,800]),...items]};
  const group=layers.groupLayers(d,s.id,ids,measures);
  assert.ok(group);
  assert.equal(layers.topLayers(s,[group,...ids]).length,1);
  node(d,group).locked=true;
  assert.ok(layers.isLocked(s,ids[0]));
  assert.deepEqual(layers.ungroup(s,group),[]);
  assert.deepEqual(layers.transform(d,items[0],ids,false,48,20,2),d);
  node(d,group).locked=false;
  assert.deepEqual(layers.ungroup(s,group),ids);
  assert.deepEqual(ids.map(k=>node(d,k)).map(({x,y,w,h})=>[x,y,w,h]),attrs);
});

test("restyling a dial or chart preserves the value contract", async () => {
  const lens=await doc("lens"), aperture=node(lens,"aperture");
  const before=structuredClone(aperture);
  components.applyAppearance(aperture,part("steps").node,true);
  assert.equal(aperture.kind,"slider");
  for (const k of ["label","bind","bind_widget","format","min","max","value","step","x","y"])
    assert.equal(aperture[k],before[k],k);
  const d=await doc("performance"),chart=node(d,"fps");
  const initial=structuredClone(chart);
  components.applyAppearance(chart,part("trend").node,true);
  assert.equal(chart.plot,"area");
  for (const k of ["bind","samples","data_bind","options","value","x","y","visible_when"])
    assert.deepEqual(chart[k],initial[k],k);
  assert.deepEqual(node(schema.parseUiDocument(schema.serializeUiDocument(d)).doc,"fps").samples,initial.samples);
});

test("all starters and reusable parts load with unique layer ids",async()=>{
  for (const key of starters) {
    const d=await doc(key);
    const round=schema.parseUiDocument(schema.serializeUiDocument(d));
    assert.deepEqual(round.warnings,[]);
    assert.deepEqual(schema.collectAllIds(round.doc),schema.collectAllIds(d));
  }
  const ids=new Set();
  for (const template of components.library) {
    const layers=[components.instantiate(template,ids,"local"),components.instantiate(template,ids,"local")];
    assert.notEqual(layers[0].id,layers[1].id);
    if(template.node.bind) assert.equal(layers[1].bind,layers[1].id);
  }
  const d=await doc("lens");
  const saved={...part("launch"),node:node(d,"portrait"),owner:"crimson_frame"};
  assert.ok(components.instantiate(saved,ids,"crimson_frame").action_widget);
  assert.equal(components.instantiate(saved,ids,"another_mod").action_widget,undefined);
});

test("stroke fitting keeps endpoints and a selectable box",()=>{
  const trail=Array.from({length:500},(_,i)=>[i,60+20*Math.sin(i/15)]);
  const path=vectors.simplifyPath(trail,.03);
  assert.ok(path.length<=64);
  assert.deepEqual(path[0],trail[0]);
  assert.deepEqual(path.at(-1),trail.at(-1));
  assert.ok(vectors.fitPath([[0,40],[70,40]],3).h>0);
});

test("window identity, placement and retained offsets survive a skin round trip",()=>{
  const window={show_brand:false,show_banner:false,show_hub_title:true,place_hub:true,placement_scale:1.5,x:12,y:15,w:1120,h:720};
  const v=skins.parseSkinJson(JSON.stringify({schema:"bsx.skin/1",owner:"demo",enabled:true,window,
    widgets:{"button:Reset":{offset_x:-24,offset_y:6}}}),"demo");
  const saved=JSON.parse(skins.serializeSkinJson(v));
  for (const [k,value] of Object.entries(window))assert.equal(saved.window[k],value,k);
  assert.equal(saved.widgets["button:Reset"].offset_x,-24);
});

test("export keeps native arrays, preset changes and authored visibility", async () => {
  const d=await doc("performance");
  d.state={budget:[4.2,2.1,1.3,0.5], metric:"Time", frame:2};
  d.surfaces[0].visible=false;
  d.title="A title\nwith a line break";
  const lua=codegen.generateLuaGlue(d);
  assert.match(lua,/custom_ui\.mount_file\(DOC_ID, UI_FILE\)/);
  assert.match(lua,/raw\.bind or ev\.node_id/);
  assert.match(lua,/ev\.value ~= nil/);
  assert.match(lua,/raw\.bind_x/);
  assert.doesNotMatch(lua,/function on_unload|push_state\(|custom_ui\.set_state\(|bsx\.on\("world_ready"|4\.2,2\.1|\nwith a line break/);
  const cpp=codegen.generateCppGlue(d);
  assert.match(cpp,/ui->struct_size < sizeof/);
  assert.match(cpp,/->unmount\(/);
  assert.doesNotMatch(cpp,/unmount_owner|set_surface_visible|set_state_json|strstr\(/);
  const saved=JSON.parse(codegen.generateUiJson(d));
  assert.deepEqual(saved.state,d.state);
  assert.equal(saved.surfaces[0].visible,false);
});

test("profile template preserves independent controls and text overflow", async () => {
  const template=await readFile(new URL("../../core/templates/lua_custom_ui/ui.json",import.meta.url),"utf8");
  const {doc,error,warnings}=schema.parseUiDocument(template.replaceAll("{{KEY}}","effects").replaceAll("{{NAME}}","Effects"));
  assert.equal(error,"");
  assert.deepEqual(warnings,[]);
  assert.equal(node(doc,"name").style.text_overflow,"shrink");
  assert.equal(node(doc,"sld_intensity").track_style,"ruler");
  assert.deepEqual(node(doc,"btn_reset").set_state,doc.state);
});

test("Companion zoom stays independent of BSX and canvas zoom", async () => {
  const {clientPoint}=await load("ui_drag");
  for(const z of [.75,.85,1,1.25]) {
    const stage={clientLeft:1,clientTop:1,offsetWidth:2208,
      getBoundingClientRect:()=>({left:387,top:164,width:2208*z})};
    for (const zoom of [z,undefined]) {
      const cursor={clientX:387+1610*z,clientY:164+128*z};
      const {x,y}=clientPoint({...stage,currentCSSZoom:zoom},cursor);
      assert.ok(Math.abs((x-144)-1465)<.001);
      assert.ok(Math.abs((y+61)-188)<.001);
      const delta=clientPoint({...stage,currentCSSZoom:zoom},{...cursor,clientX:cursor.clientX-36*z});
      assert.ok(Math.abs((x-delta.x)/1.5-24)<.001);
    }
  }
});

test("every starter changes palette without reflowing, restyling or rebinding controls",async()=>{
  for (const key of starters) {
    const d=await doc(key);
    const original=structuredClone(d);
    for(const preset of palettes.UI_THEME_PRESETS) {
      const next=palettes.applyThemePreset(d,preset.id);
      assert.equal(palettes.activePalette(next.theme),preset.id);
      // Undefined optional properties are omitted when cloning a Svelte proxy.
      assert.deepEqual(next.surfaces,JSON.parse(JSON.stringify(d.surfaces)),key+" / "+preset.id);
      for(const field of ["padding","spacing","radius","font","nine_slice","border_width"])
        assert.deepEqual(next.theme[field],original.theme[field],field);
      assert.deepEqual(d,original);
      const round=schema.parseUiDocument(schema.serializeUiDocument(next));
      assert.equal(round.error,"");
      assert.deepEqual(round.warnings,[]);
      assert.equal(palettes.activePalette(round.doc.theme),preset.id);
    }
  }
});

test("old Lens paints opt into links on a palette edit, preserving explicit changes",()=>{
  const legacy={theme:{radius:12},surfaces:[
    {id:"lens",children:[
      {id:"lens_title",kind:"label",style:{color:"#FAFAFCFF"}},
      {id:"plate",kind:"shape",fill:"#1b1d22ff",stroke:"#905038FF"},
      {id:"personal",kind:"shape",fill:"#1B1D22FF"},
    ]},
    {id:"personal_page",children:[{id:"plate",kind:"shape",fill:"#1B1D22FF"}]}
  ]};
  const fixed=palettes.applyThemePreset(legacy,"studio_light");
  const [title,plate,personal]=fixed.surfaces[0].children;
  assert.equal(title.style.color,"$text");
  assert.equal(plate.fill,"$surface");
  assert.equal(plate.stroke,"#905038FF");
  assert.equal(personal.fill,"#1B1D22FF");
  assert.equal(fixed.surfaces[1].children[0].fill,"#1B1D22FF");
  assert.equal(legacy.surfaces[0].children[1].fill,"#1b1d22ff");
  assert.equal(palettes.paintHex(plate.fill,fixed.theme),fixed.theme.surface);
  plate.fill="#1B1D22FF";
  const switched=palettes.applyThemePreset(fixed,"cdal_dark");
  assert.equal(switched.surfaces[0].children[1].fill,plate.fill);
  switched.theme.accent="#232323FF";
  assert.equal(palettes.activePalette(switched.theme),"");
  assert.equal(palettes.paintHex("$on_accent",switched.theme),"#FFFFFFFF");
  assert.equal(palettes.paintHex("$on_accent",{...switched.theme,accent:"#FDFDFD"}),"#040506FF");
});

test("mod pages require a complete published panel and standalone controls stay local",async()=>{
  for(const [owner,file] of [["crimson_frame","camera_studio"],["world_controller","world"],["wardrobe_presets","wardrobe"]]) {
    const d=await doc(file);
    const keys=new Set();
    function visit(n) {
      const ref=n.bind_widget??n.action_widget;
      if(ref) keys.add(ref.split("::")[1]);
      n.children?.forEach(visit);
    }
    visit(d.surfaces[0]);
    assert.ok(keys.size>1);
    const widgets=[...keys].map(key=>({key,float_value:1,int_value:0,bool_value:false}));
    assert.equal(templates.defaultPlayerPage(owner,[{owner:"different",widgets}]),undefined);
    assert.equal(templates.defaultPlayerPage(owner,[{owner,widgets:widgets.slice(1)},{owner,widgets:widgets.slice(0,1)}]),undefined);
    const page=templates.defaultPlayerPage(owner,[{owner,widgets}]);
    assert.equal(page.surfaces[0].id,d.surfaces[0].id);
    assert.ok(page.surfaces[0].children.some(c=>c.kind==="grid" && c.min_column_width > 0));
    assert.match(JSON.stringify(page),/bind_widget|action_widget/);
  }
  for(const key of ["photo","world","wardrobe","camera","lens"]) {
    const local=templates.createModDesign(key,"",[]);
    assert.doesNotMatch(JSON.stringify(local),/bind_widget|action_widget/);
  }
  const photo=templates.createModDesign("photo","crimson_frame",[
    {owner:"crimson_frame",widgets:[{key:"slider:FOV (deg)",float_value:74}]}
  ]);
  assert.equal(node(photo,"fov").default_value,74);
  assert.equal(node(photo,"roll").bind_widget,undefined);
});

test("the starting tools contain controls and leave illustrations to the author",async()=>{
  for(const key of starters.filter(k=>k!=="performance")) {
    const d=await doc(key);
    const nodes=[];
    function visit(n) { nodes.push(n); n.children?.forEach(visit); }
    d.surfaces.forEach(visit);
    assert.equal(nodes.filter(n=>n.kind==="ring").length,key==="lens"?1:0,key);
    assert.equal(nodes.filter(n=>["chart","path","image"].includes(n.kind)).length,0,key);
  }
});

test("sparse and legacy files use native geometry before and after a palette change",()=>{
  assert.equal(palettes.UI_THEME_PRESETS.length,9);
  for (const [name,id,padding,radius] of [[undefined,"crimson_dark",12,8],["CDAL","cdal_dark",14,4],
      ["  Studio-Light ","studio_light",24,17],["tactical","slate_neutral",12,8],["neon","glass_cyber",12,10]]) {
    const raw={schema:"bsx.ui/1",id:"sparse",surfaces:[],...(name?{theme:{preset:name}}:{})};
    const parsed=schema.parseUiDocument(JSON.stringify(raw)).doc;
    assert.equal(parsed.theme.preset,id);
    for(const d of [parsed,palettes.applyThemePreset(raw,"porcelain")]) {
      assert.equal(d.theme.padding,padding);
      assert.equal(d.theme.radius,radius);
    }
    assert.equal(palettes.paletteChanged(parsed.theme,{...parsed.theme,radius:36}),false);
  }
});

test("inserting mod pages preserves seed values and isolates button targets, conditions and array indices",()=>{
  const d=templates.createModDesign("photo","",[]);
  const before=structuredClone(d.surfaces[0]);
  const photo=templates.insertTemplateSurface(d,"photo","crimson_frame",[
    {owner:"crimson_frame",widgets:[{key:"slider:FOV (deg)",float_value:74}]}
  ]);
  assert.deepEqual(d.surfaces[0],before);
  const second=photo.children.find(n=>n.id==="fov_2");
  assert.equal(second.bind,"fov_2");
  assert.equal(second.bind_widget,"crimson_frame::slider:FOV (deg)");
  assert.equal(second.default_value,74);
  assert.equal(node(d,"reset_2").set_state.fov_2,65);
  assert.equal(node(d,"reset_2").set_state.fov,undefined);
  templates.insertTemplateSurface(d,"waypoint");
  templates.insertTemplateSurface(d,"waypoint");
  assert.equal(d.state.pinned_2,false);
  assert.equal(node(d,"pin_2").set_state.pinned_2,true);
  assert.equal(node(d,"pin_2").selected_when,"state.pinned_2");
  templates.insertTemplateSurface(d,"mixer");
  templates.insertTemplateSurface(d,"mixer");
  assert.equal(node(d,"music_2").disabled_when,"muted_2");
  assert.match(node(d,"night_2").selected_when,/state\.music_2 == 22/);
  templates.insertTemplateSurface(d,"performance");
  const perf=templates.insertTemplateSurface(d,"performance");
  assert.equal(node(d,"fps_2").data_bind,"fps_2");
  assert.match(JSON.stringify(perf),/budget_2\.0/);
  assert.equal(schema.parseUiDocument(schema.serializeUiDocument(d)).warnings.length,0);
});

test("palette text, filled button labels and interactive accents remain distinguishable",()=>{
  function luminance(hex) {
    const [r,g,b]=[1,3,5].map(i=>parseInt(hex.slice(i,i+2),16)/255)
      .map(x=>x<=.04045 ? x/12.92 : ((x+.055)/1.055)**2.4);
    return .2126*r+.7152*g+.0722*b;
  }
  function contrast(a,b) {
    const [x,y]=[luminance(a),luminance(b)];
    return (Math.max(x,y)+.05)/(Math.min(x,y)+.05);
  }
  for(const {id,theme:t} of palettes.UI_THEME_PRESETS) {
    let previous = 1;
    for(const role of ["$control","$hover","$pressed"]) {
      const fill=palettes.paintHex(role,t);
      const separation=contrast(t.surface,fill);
      assert(separation>=1.3 && separation>previous,id+" "+role+" blends with the surface");
      assert(contrast(fill,t.text)>=4.5,id+" "+role+" label");
      previous=separation;
    }
    for(const bg of [t.bg,t.surface]) {
      for(const ink of [t.text,t.text_muted]) assert(contrast(bg,ink)>=4.5,id+" text "+ink);
      for(const fill of [t.accent,t.accent_secondary]) {
        assert(contrast(bg,fill)>=3,id+" control "+fill);
        assert(contrast(fill,palettes.paintHex("$on_accent",t))>=4.5,id+" button");
      }
    }
  }
});

test("every mod inherits columns without a saved skin, with explicit opt-out", () => {
  for (const owner of ["new_mod","crimson_frame","native_tools","havok_physics_ragdoll_blood"]) {
    const skin = skins.parseSkinJson(null,owner);
    assert.equal(skins.sectionWidthFor(skin.window),340);
    assert.equal(JSON.parse(skins.serializeSkinJson(skin)).window.section_min_width,undefined);
    const sections = [{kind:"label",id:"intro"}, {kind:"section",id:"a"}, {kind:"section",id:"b"},
      {kind:"button",id:"apply"}];
    const grouped = skins.groupPanelSections(sections,new Set(),skins.sectionWidthFor(skin.window));
    assert.deepEqual(grouped.map(n=>n.kind),["label","grid","button"]);
    assert.equal(grouped[1].columns,2);
    assert.equal(grouped[1].min_column_width,340);
    assert.deepEqual(grouped[1].children.map(n=>n.id),["a","b"]);
    const controls = [{kind:"slider",id:"a",tooltip:"Speed"}, {kind:"checkbox",id:"b"},
      {kind:"dropdown",id:"c"}, {kind:"hotkey",id:"d"}, {kind:"button",id:"save"}];
    const flat = skins.groupPanelSections(controls,new Set(),340);
    assert.deepEqual(flat.map(n=>n.kind),["grid","button"]);
    assert.equal(flat[0].columns,2);
    assert.deepEqual(flat[0].children,controls.slice(0,4));
    for (const width of [0,460]) {
      skin.window.section_min_width = width;
      const loaded = skins.parseSkinJson(skins.serializeSkinJson(skin),owner);
      assert.equal(skins.sectionWidthFor(loaded.window),width);
      if (!width) assert.deepEqual(skins.groupPanelSections(sections,new Set(),width),sections);
    }
  }
});

test("responsive layouts preserve the authored order, bindings, widths and explicit opt-out", async () => {
  const d = await doc("camera_studio");
  const grid = node(d, "camera_columns");
  assert.deepEqual(grid.children.map(n=>n.id), ["optics", "clock"]);
  assert.deepEqual(grid.children.map(n=>n.children.map(c=>c.id)), [["fov","roll"],["speed","time"]]);
  assert.equal(grid.columns, 2);
  assert.equal(grid.min_column_width, 238);
  for (const kind of ["row","grid"]) assert.ok(schema.createDefaultNode(kind).min_column_width > 0);
  for (const width of [undefined,0,320]) {
    const skin = skins.parseSkinJson(null,"crimson_frame");
    skin.window.section_min_width = width;
    grid.min_column_width = width;
    skin.player_page = d;
    const loaded = skins.parseSkinJson(skins.serializeSkinJson(skin),skin.owner);
    assert.equal(loaded.window.section_min_width, width);
    assert.equal(node(loaded.player_page,"camera_columns").min_column_width,width);
    assert.equal(node(loaded.player_page,"speed").bind_widget,"crimson_frame::slider:Cam Speed");
  }
});

test("divider layers and panel rule opacity survive editing and reopening", async () => {
  const d = await doc("photo");
  const part = {kind:"divider", id:"rule", vertical:true, w:6, h:78, thickness:2,
    stroke:"#4A526ACC", style:{padding:3, stroke_style:"dotted", opacity:0.65},
    tooltip:"Freeze world\nLeave the camera free"};
  d.surfaces[0].children.push(part);
  layers.resizeLayer(part,[12,18,6,78],1,2,24);
  const reopened = schema.parseUiDocument(schema.serializeUiDocument(d));
  assert.equal(reopened.error,"");
  const line = node(reopened.doc,"rule");
  assert.deepEqual([line.w,line.h,line.vertical,line.thickness,line.stroke,line.tooltip],
    [8,102,true,2,part.stroke,part.tooltip]);
  assert.deepEqual(line.style,part.style);
  for (const opacity of [0,0.35,1]) {
    const skin = skins.parseSkinJson(null,"photo");
    skin.style.row_divider_opacity = opacity;
    assert.equal(skins.parseSkinJson(skins.serializeSkinJson(skin),"photo").style.row_divider_opacity,opacity);
  }
});

test("an open canvas follows game theme changes, pauses when hidden and drops stale reads", async t => {
  const prior = {window:globalThis.window,document:globalThis.document};
  const page = Object.assign(new EventTarget(),{hidden:false});
  globalThis.document = page;
  globalThis.window = new EventTarget();
  t.mock.timers.enable({apis:["setTimeout"]});
  let value = "crimson_dark", reads = 0, release;
  const applied = [];
  const stop = live.followGameTheme(async () => {
    reads++;
    if (value === "pending") return new Promise(resolve => { release = resolve; });
    if (value === "failure") throw Error("file busy");
    return value;
  }, theme => applied.push(theme));
  const tick = async () => { t.mock.timers.tick(1000); await Promise.resolve(); };
  try {
    await Promise.resolve();
    await tick();
    assert.deepEqual(applied,["crimson_dark"]);
    value = "slate_neutral";
    await tick();
    assert.equal(applied.at(-1),value);
    value = null;
    await tick();
    value = "failure";
    await tick();
    assert.equal(applied.length,2);
    value = "obsidian_gold";
    window.dispatchEvent(new Event("focus"));
    await Promise.resolve();
    assert.equal(applied.at(-1),value);
    page.hidden = true;
    page.dispatchEvent(new Event("visibilitychange"));
    const pausedAt = reads;
    await tick();
    assert.equal(reads,pausedAt);
    page.hidden = false;
    value = "high_contrast";
    page.dispatchEvent(new Event("visibilitychange"));
    await Promise.resolve();
    assert.equal(applied.at(-1),value);
    value = "pending";
    await tick();
    const finalCount = reads;
    window.dispatchEvent(new Event("focus"));
    stop();
    release("crimson_dark");
    await Promise.resolve();
    await tick();
    window.dispatchEvent(new Event("focus"));
    assert.equal(reads,finalCount);
    assert.deepEqual(applied,["crimson_dark","slate_neutral","obsidian_gold","high_contrast"]);
  } finally {
    stop();
    for (const [k,v] of Object.entries(prior)) {
      if (v === undefined) delete globalThis[k];
      else globalThis[k] = v;
    }
  }
});

test("older Lua bridges use the watched skin file only after a successful save", async () => {
  const publish = live.skinPublisher(), calls = [];
  const save = async dir => { calls.push(dir); return "crimson_frame.json"; };
  const old = async () => { calls.push("bridge"); throw Error("unknown op: ui_skin_push"); };
  const ok = () => true;
  assert.equal((await publish("game", save, old, ok)).via,"file");
  assert.equal((await publish("game", save, old, ok)).via,"file");
  assert.deepEqual(calls,["game","bridge","game"]);
  await assert.rejects(publish("game",async()=>{throw Error("disk full");},old,ok),/disk full/);
  await assert.rejects(publish(null,save,old,ok),/game folder/);
  assert.equal((await publish("other",save,async()=>({ok:true}),ok)).via,"bridge");
  assert.equal((await publish("other",save,async()=>({ok:false,error:"unknown op: ui_skin_push"}),ok)).via,"file");
});

test("a stale save cannot push and a rejected skin never looks like a confirmed push", async () => {
  const publish = live.skinPublisher(), save = async () => "saved";
  const failed = async () => ({ok:false,error:"invalid skin"});
  assert.equal((await publish("game", save, async () => assert.fail(), () => false)).via,"stale");
  assert.deepEqual(await publish("game",save,failed,()=>true),{via:"saved",error:"invalid skin"});
  await assert.rejects(publish(null,save,failed,()=>true),/invalid skin/);
  assert.equal((await publish("game",save,async()=>({ok:true}),()=>true)).via,"bridge");
});
