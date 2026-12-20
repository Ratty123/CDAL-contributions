// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
import type { UiNode } from "./ui_schema";

export type Point=[number,number];
export type PathKind="polyline"|"polygon"|"bezier";
export type VectorPath={id?:string;surface:string;kind:PathKind;points:Point[]};
export function controlPoints(n:UiNode):Point[] {
  return (n.points??[]).map(p=>Array.isArray(p)?[p[0],p[1]]:[p.x,p.y]);
}

export const separation=(a:Point,b:Point)=>Math.hypot(a[0]-b[0],a[1]-b[1]);

// Keep endpoints and the largest deviations, including corners in an
// otherwise straight stroke. The native format allows 64 vertices per path.
export function simplifyPath(points:Point[],tolerance:number,limit=64):Point[] {
  if(points.length<=2)return points.slice();
  const indices=[0,points.length-1];
  while(indices.length<limit) {
    let best=tolerance,insert=-1,position=0;
    for(let i=1;i<indices.length;i++) {
      const first=indices[i-1],last=indices[i];
      const [x,y]=points[first], dx=points[last][0]-x,dy=points[last][1]-y;
      const length=dx*dx+dy*dy;
      for(let j=first+1;j<last;j++){
        const [px,py]=points[j];
        const f=length?Math.max(0,Math.min(1,((px-x)*dx+(py-y)*dy)/length)):0;
        const distance=Math.hypot(px-x-f*dx,py-y-f*dy);
        if(distance>best){best=distance;insert=j;position=i;}
      }
    }
    if(insert<0)break;
    indices.splice(position,0,insert);
  }
  return indices.map(i=>points[i]);
}

// A line still needs a nonzero hit box, even if it is perfectly horizontal.
export function fitPath(points:Point[],stroke:number) {
  const edge=Math.max(2,Math.ceil(stroke/2));
  const xs=points.map(p=>p[0]),ys=points.map(p=>p[1]);
  const x=Math.floor(Math.min(...xs))-edge,y=Math.floor(Math.min(...ys))-edge;
  const w=Math.ceil(Math.max(...xs))-x+edge,h=Math.ceil(Math.max(...ys))-y+edge;
  return {x,y,w,h,points:points.map(([a,b]):Point=>[a-x,b-y])};
}
