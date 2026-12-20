// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string_view>

namespace bsx::overlay {

// Strokes live on a 24-unit grid. Text and icons can use different scales,
// and no icon font, texture lookup or platform-specific glyphs are needed.
inline void draw_ui_icon(ImDrawList* dl, std::string_view name, ImVec2 origin,
                         float size, ImU32 color) {
    if (!dl || name.empty() || !(size > 0.f)) return;
    const float s = size/24.f;
    const float pen = (std::max)(1.f,1.8f*s);
    const auto pt = [&](float x, float y) { return ImVec2(origin.x+x*s,origin.y+y*s); };
    const auto path = [&](std::initializer_list<ImVec2> pts) {
        for (auto v:pts) dl->PathLineTo(pt(v.x,v.y));
        dl->PathStroke(color,0,pen);
        for (auto v:pts) dl->AddCircleFilled(pt(v.x,v.y),pen*.5f,color,8);
    };
    const auto ring = [&](float x,float y,float r) { dl->AddCircle(pt(x,y),r*s,color,32,pen); };
    const auto dot = [&](float x,float y,float r) { dl->AddCircleFilled(pt(x,y),r*s,color,16); };
    const auto box = [&](float x,float y,float w,float h,float r) {
        dl->AddRect(pt(x,y),pt(x+w,y+h),color,r*s,0,pen);
    };
    if (name=="activity") path({{2,12},{7,12},{10,3},{14,21},{17,12},{22,12}});
    else if (name=="reset" || name=="clock") {
        if (name=="reset") {
            dl->PathArcTo(pt(12,12),8*s,-2.62f,2.50f,28);
            dl->PathStroke(color,0,pen);
            path({{4,3},{4,8},{9,8}});
        } else {
            ring(12,12,9); path({{12,7},{12,12},{15,14}});
        }
    } else if (name=="pie") {
        dl->PathArcTo(pt(11,13),8*s,0,4.71f,24);
        dl->PathLineTo(pt(11,13));
        dl->PathStroke(color,ImDrawFlags_Closed,pen);
        dl->PathArcTo(pt(14,10),7*s,-1.57f,0,12);
        dl->PathLineTo(pt(14,10));
        dl->PathStroke(color,ImDrawFlags_Closed,pen);
    } else if (name=="camera") {
        path({{4,7},{7,7},{9,4},{15,4},{17,7},{20,7},{21,8},{21,18},{20,19},{4,19},{3,18},{3,8},{4,7}});
        ring(12,12.5f,3.8f);
    } else if (name=="aperture") {
        ring(12,12,9);
        for (int i=0;i<6;++i) {
            const float a=i*1.047198f,b=a+1.48f;
            dl->AddLine(pt(12+std::cos(a)*9,12+std::sin(a)*9),
                        pt(12+std::cos(b)*3.65f,12+std::sin(b)*3.65f),color,pen);
        }
    } else if (name=="sun") {
        ring(12,12,4);
        for (int i=0;i<8;++i) {
            const float a=i*.785398f;
            dl->AddLine(pt(12+std::cos(a)*7,12+std::sin(a)*7),
                        pt(12+std::cos(a)*10,12+std::sin(a)*10),color,pen);
        }
    } else if (name=="focus" || name=="expand") {
        path({{3,8},{3,3},{8,3}}); path({{16,3},{21,3},{21,8}});
        path({{21,16},{21,21},{16,21}}); path({{8,21},{3,21},{3,16}});
        if (name=="focus") ring(12,12,4);
    } else if (name=="audio" || name=="muted") {
        path({{3,9},{7,9},{12,5},{12,19},{7,15},{3,15},{3,9}});
        if (name=="muted") {
            path({{16,10},{21,15}}); path({{16,15},{21,10}});
        } else for (float r:{5.f,9.f}) {
            dl->PathArcTo(pt(12,12),r*s,-.68f,.68f,10);
            dl->PathStroke(color,0,pen);
        }
    } else if (name=="equalizer" || name=="bars") {
        const float h[]={6,13,9,17,7};
        for (int i=0;i<5;++i) {
            const float x=4.f+4*i, y=name=="bars"?20.f:12+h[i]*.5f;
            path({{x,y},{x,y-h[i]}});
        }
    } else if (name=="tune") {
        path({{3,7},{6,7}}); ring(9,7,2.5f); path({{12,7},{21,7}});
        path({{3,17},{12,17}}); ring(15,17,2.5f); path({{18,17},{21,17}});
    } else if (name=="crosshair") {
        ring(12,12,7);
        path({{12,2},{12,7}}); path({{12,17},{12,22}});
        path({{2,12},{7,12}}); path({{17,12},{22,12}});
    } else if (name=="play") dl->AddTriangleFilled(pt(6,4),pt(20,12),pt(6,20),color);
    else if (name=="pause") {
        dl->AddRectFilled(pt(6,4),pt(10,20),color,s);
        dl->AddRectFilled(pt(14,4),pt(18,20),color,s);
    } else if (name=="check") path({{4,12},{10,18},{21,6}});
    else if (name=="arrow") { path({{4,12},{20,12}}); path({{14,6},{20,12},{14,18}}); }
    else if (name=="rise") { path({{3,17},{9,11},{13,15},{21,6}}); path({{15,6},{21,6},{21,12}}); }
    else if (name=="plus" || name=="close") {
        if (name=="plus") { path({{12,4},{12,20}}); path({{4,12},{20,12}}); }
        else { path({{6,6},{18,18}}); path({{6,18},{18,6}}); }
    } else if (name=="heart") {
        path({{12,20},{4,12},{3,9},{4,6},{7,4.5f},{10,5},{12,7},{14,5},{17,4.5f},{20,6},{21,9},{20,12},{12,20}});
    } else if (name=="bookmark") path({{6,21},{6,4},{18,4},{18,21},{12,16},{6,21}});
    else if (name=="pin") { path({{7,4},{17,4},{16,11},{20,15},{4,15},{8,11},{7,4}}); path({{12,15},{12,21}}); }
    else if (name=="search") { ring(10,10,7); path({{15,15},{21,21}}); }
    else if (name=="more") { dot(5,12,1.6f);dot(12,12,1.6f);dot(19,12,1.6f); }
    else if (name=="info") { ring(12,12,9); dot(12,8,1.2f); path({{12,12},{12,16}}); }
    else if (name=="layers") {
        path({{2,8},{12,3},{22,8},{12,13},{2,8}});
        path({{3,13},{12,17},{21,13}}); path({{3,17},{12,21},{21,17}});
    } else if (name=="grid") {
        box(3,3,7,7,2); box(14,3,7,7,2); box(3,14,7,7,2); box(14,14,7,7,2);
    } else if (name=="sunset") {
        dl->PathArcTo(pt(12,14),6*s,3.141593f,6.283186f,16);
        dl->PathStroke(color,0,pen);
        path({{2,14},{22,14}}); path({{6,18},{18,18}}); path({{12,3},{12,5}});
    } else if (name=="mountain") {
        path({{2,19},{10,5},{15,13},{18,9},{23,19},{2,19}});
        path({{7,11},{10,13},{13,11}});
    } else if (name=="person") {
        ring(12,8,4);
        dl->PathArcTo(pt(12,20),7*s,3.141593f,6.283186f,16);
        dl->PathStroke(color,0,pen);
    } else if (name=="display") { box(3,4,18,13,2); path({{12,17},{12,21}}); path({{8,21},{16,21}}); }
    else if (name=="save") { path({{12,3},{12,16}}); path({{7,11},{12,16},{17,11}}); path({{4,15},{4,20},{20,20},{20,15}}); }
    else { box(4,4,16,16,4); dot(12,12,2); }
}

} // namespace bsx::overlay
