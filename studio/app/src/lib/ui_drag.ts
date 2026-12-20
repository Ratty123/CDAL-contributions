// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// WebView2's native file-drop handler owns OLE drag/drop. Use captured pointer
// events for in-app transfers while keeping OS file drops in the Companion shell.
export type DropZone="above"|"inside"|"below";
export interface ItemDrop {key:string;clientX:number;clientY:number}

// Pointer events and DOMRects are viewport pixels. CSS zoom on the
// Companion root scales both, while the stage and its <img> use layout
// pixels. Undo that transform once, independently of BSX scale and zoom.
export function layoutScale(el:HTMLElement, bounds?:DOMRect):number {
  const zoom=(el as HTMLElement & {currentCSSZoom?:number}).currentCSSZoom;
  if (zoom && zoom>0) return zoom;
  const width=el.offsetWidth;
  return width && ((bounds ?? el.getBoundingClientRect()).width / width) || 1;
}

export function clientPoint(el:HTMLElement, event:{clientX:number;clientY:number}) {
  const r=el.getBoundingClientRect(), scale=layoutScale(el,r);
  return {x:(event.clientX-r.left)/scale-el.clientLeft, y:(event.clientY-r.top)/scale-el.clientTop};
}

const dropEvent="cdal-item-drop";
export function receiveDrop(area:HTMLElement, drop:(payload:ItemDrop)=>void) {
  function receive(e:Event) {drop((e as CustomEvent<ItemDrop>).detail);}
  area.addEventListener(dropEvent,receive);
  return {destroy:()=>area.removeEventListener(dropEvent,receive)};
}

export function pointerTransfers(root:HTMLElement, sort:(from:string,to:string,zone:DropZone)=>void) {
  let clear: (()=>void)|undefined;
  function start(e:PointerEvent) {
    if(e.button!==0 || !e.isPrimary || !(e.target instanceof Element) || e.target.closest("input,textarea,select,[data-stop-drag]"))return;
    const source=e.target.closest<HTMLElement>("[data-transfer]");
    const key=source?.dataset.transfer;
    if(!source || !key || !root.contains(source))return;
    clear?.();
    const layer=key.startsWith("layer:") ? key.slice(6) : "";
    const x=e.clientX,y=e.clientY;
    const abort=new AbortController(), options={capture:true,signal:abort.signal};
    let ghost:HTMLDivElement|undefined;
    let target:HTMLElement|undefined,zone:DropZone="above";
    let suppress=false;
    function leave() {
      if(target) delete target.dataset.drop;
      target=undefined;
    }
    function finish() {
      abort.abort();
      leave();
      ghost?.remove();
      if(source!.hasPointerCapture(e.pointerId))source!.releasePointerCapture(e.pointerId);
      clear=undefined;
    }
    function move(p:PointerEvent) {
      if(p.pointerId!==e.pointerId)return;
      if(!ghost){
        if(Math.hypot(x-p.clientX,y-p.clientY)<5)return;
        if(!source?.isConnected){finish();return;}
        source.setPointerCapture(e.pointerId);
        ghost=document.createElement("div");
        ghost.textContent=source.dataset.caption||source.innerText.trim()||key!;
        ghost.className="ui-drag-hint";
        document.body.appendChild(ghost);
        suppress=true;
      }
      const scale=layoutScale(document.documentElement);
      ghost.style.left=p.clientX/scale+13+"px";
      ghost.style.top=p.clientY/scale+13+"px";
      const under=document.elementFromPoint(p.clientX,p.clientY);
      leave();
      if(!under || !root.contains(under))return;
      const canvas=under.closest<HTMLElement>("[data-canvas-drop]");
      const row=layer && under.closest<HTMLElement>("[data-layer]");
      if(canvas){
        target=canvas;target.dataset.drop="canvas";
      } else if(row && row.dataset.layer!==layer) {
        target=row;
        const r=row.getBoundingClientRect();
        const f=(p.clientY-r.top)/r.height;
        zone=row.dataset.container && f>.25 && f<.75?"inside":f<.5?"above":"below";
        target.dataset.drop=zone;
      }
      const scroll=under.closest<HTMLElement>(".uib-left-scroll");
      if(scroll) {
        const r=scroll.getBoundingClientRect();
        if(p.clientY<r.top+28)scroll.scrollTop-=14;
        else if(p.clientY>r.bottom-28)scroll.scrollTop+=14;
      }
    }
    function up(p:PointerEvent) {
      if(p.pointerId!==e.pointerId)return;
      const area=target; const placement=zone;
      finish();
      if(!suppress)return;
      // Captured drags would otherwise also dispatch a click on the source.
      const stop=(event:MouseEvent)=>{event.stopImmediatePropagation();event.preventDefault();};
      window.addEventListener("click",stop,{capture:true,once:true});
      setTimeout(()=>window.removeEventListener("click",stop,true),0);
      if(!area)return;
      if(layer && area.dataset.layer)sort(layer,area.dataset.layer,placement);
      else if(area.hasAttribute("data-canvas-drop"))area.dispatchEvent(new CustomEvent<ItemDrop>(dropEvent,{
        detail:{key:key!,clientX:p.clientX,clientY:p.clientY}
      }));
    }
    function cancel(k:KeyboardEvent){if(k.key==="Escape"){k.preventDefault();finish();}}
    clear=finish;
    window.addEventListener("pointermove",move,options);
    window.addEventListener("pointerup",up,options);
    window.addEventListener("pointercancel",finish,options);
    window.addEventListener("blur",finish,{signal:abort.signal});
    window.addEventListener("keydown",cancel,options);
  }
  root.addEventListener("pointerdown",start);
  return {destroy(){clear?.();root.removeEventListener("pointerdown",start);}};
}
