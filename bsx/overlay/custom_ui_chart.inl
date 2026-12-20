// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Local drawing helpers, shared by every host of custom_ui_renderer.cpp.
namespace {

// An absent path uses the author's illustrative values. An explicitly empty
// stream clears the plot. Never keep a pointer into mutable Lua state.
const std::vector<float>& chart_values(const JsonValue& state, const std::string& path,
                                       const std::vector<float>& samples, std::vector<float>& live) {
    if (path.empty()) return samples;
    const auto* seq = resolve_state_path(state, path);
    if (!seq) return samples;
    if (seq->is_array()) {
        const auto size = (std::min)(seq->arr_val.size(), size_t{128});
        live.reserve(size);
        for (size_t i = 0; i < size; ++i) {
            const auto& v = seq->arr_val[i];
            if (v.is_number() && std::isfinite(v.num_val) && std::fabs(v.num_val) <= 1e12)
                live.push_back(static_cast<float>(v.num_val));
        }
    }
    return live;
}

// Cubic Hermite with slopes limited at each extremum. Sharp peaks remain
// exact and a flat section never grows a bump between equal samples.
float chart_curve(const std::vector<float>& values, int i, float t) {
    const auto slope = [](float a, float b) {
        return a*b <= 0.f ? 0.f : 2.f*a*b/(a+b);
    };
    const float a = values[i], b = values[i+1], d = b-a;
    const float before = i ? slope(a-values[i-1], d) : d;
    const float after = static_cast<size_t>(i+2) < values.size() ? slope(d, values[i+2]-b) : d;
    return a + t*t*(3-2*t)*d + t*(1-t)*((1-t)*before-t*after);
}

// An area strip shares vertices at every sample, avoiding stitched edges
// where two semi-transparent AA polygons would otherwise overlap.
void chart_area(ImDrawList* dl, const std::vector<ImVec2>& curve,
                float top, float bottom, const UiColor& color, float alpha) {
    if (alpha <= 0 || curve.size() < 2) return;
    const auto uv = ImGui::GetFontTexUvWhitePixel();
    dl->PrimReserve(static_cast<int>(curve.size()-1)*6, static_cast<int>(curve.size())*2);
    const auto base = dl->_VtxCurrentIdx;
    for (size_t i = 0; i < curve.size(); ++i) {
        auto p = curve[i];
        if (i) {
            const auto j = static_cast<ImDrawIdx>(base + i*2);
            dl->PrimWriteIdx(j-2); dl->PrimWriteIdx(j); dl->PrimWriteIdx(j+1);
            dl->PrimWriteIdx(j-2); dl->PrimWriteIdx(j+1); dl->PrimWriteIdx(j-1);
        }
        const float h = (bottom-p.y)/(std::max)(1.f,bottom-top);
        dl->PrimWriteVtx(p, uv, color.to_u32(alpha*(.22f+.78f*h)));
        dl->PrimWriteVtx({p.x,bottom}, uv, color.to_u32(alpha*.02f));
    }
}

// Return a zero-based sample only while the pointer is held. Inspecting
// a mark by hovering never commits an event or changes a binding.
int draw_chart(ImDrawList* dl, const UiNode& n, const UiTheme& theme, const JsonValue& state,
               float w, float s, float alpha, bool disabled, ImFont* metric) {
    const auto p = ImGui::GetCursorScreenPos();
    const float h = (n.has_h ? std::clamp(n.h, 12.f, 4096.f) : 144.f)*s;
    const ImVec2 end(p.x+w,p.y+h);
    std::vector<float> live, other;
    const auto& data = chart_values(state, n.data_bind, n.samples, live);
    const auto& compare = chart_values(state, n.compare_bind, n.compare, other);
    const int count = static_cast<int>(data.size());
    const bool interactive = !disabled && !n.bind.empty() && count;
    if (interactive) (void)ImGui::InvisibleButton("##chart",{w,h});
    else ImGui::Dummy({w,h});
    if (count == 0 || !ImGui::IsItemVisible()) return -1;

    const bool down = interactive && ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left);
    const bool hover = interactive && (down || ImGui::IsItemHovered());
    const auto mouse = ImGui::GetIO().MousePos;
    const int last = count-1;
    double initial = n.value;
    if (interactive) {
        if (const auto* v = resolve_state_path(state,n.bind)) initial = v->as_number(initial);
    }
    const int selected = std::isfinite(initial) ? static_cast<int>(std::clamp(initial,0.,double(last))) : 0;
    const UiColor fg = n.fill_color.set ? n.fill_color : theme.accent;
    const UiColor secondary = n.fill_gradient_end.set ? n.fill_gradient_end : theme.accent_secondary;
    const UiColor track = n.track_color.set ? n.track_color : theme.border;
    const auto color_at = [&](int i) {
        if (!n.colors.empty()) return n.colors[static_cast<size_t>(i)%n.colors.size()];
        return lerp_color(fg,secondary,i/float((std::max)(1,last)));
    };
    auto* font = ImGui::GetFont();
    const float font_px = n.style.font_size.value_or(12.f)*s;
    const float big_px = (n.value_size > 0 ? n.value_size : 21.f)*s;
    const auto text = [&](const std::string& str, ImVec2 anchor, float px, UiColor c, float align=.5f) {
        const auto shaped = shape_str(str.c_str());
        auto* face = metric && px >= 20*s && font_has_all_glyphs(metric,shaped.c_str()) ? metric : font;
        const auto sz = face->CalcTextSizeA(px,FLT_MAX,0,shaped.c_str());
        dl->AddText(face,px,{anchor.x-align*sz.x,anchor.y-px*.5f},c.to_u32(alpha),shaped.c_str());
    };
    const auto name = [&](int i) -> std::string {
        return static_cast<size_t>(i) < n.options.size() ? n.options[i] : std::string();
    };
    const auto label = [&](int i) { return format_number_safe(n.format, data[i]); };
    int pick = -1;
    dl->PushClipRect(p,end,true);
    if (n.plot == "donut" || n.plot == "spokes") {
        const bool spokes = n.plot == "spokes";
        const float side = (std::min)(w,h);
        const ImVec2 center(p.x+w*.5f, p.y+h*.5f);
        const float outer = side*.485f;
        const float weight = std::clamp(n.thickness*s,1.f,(std::max)(1.f,outer*.85f));
        const float radius = outer-weight*.5f;
        const float first = std::fmod(n.start_angle,360.f)*kPi/180.f;
        const float sweep = std::clamp(n.end_angle-n.start_angle,-360.f,360.f)*kPi/180.f;
        const auto point = [&](float angle,float r) {
            return ImVec2(center.x+std::cos(angle)*r,center.y+std::sin(angle)*r);
        };
        const float dx = mouse.x-center.x, dy = mouse.y-center.y;
        const float distance = std::sqrt(dx*dx+dy*dy);
        const float angle = std::fmod((std::atan2(dy,dx)-first)*(sweep<0?-1.f:1.f)+6*kPi,2*kPi);
        const float fraction = angle/(std::max)(.0001f,std::fabs(sweep));
        float total = 0.f, peak = 0.f;
        for (float v : data) {
            total += (std::max)(0.f,v);
            peak = (std::max)(peak,v);
        }
        if (total <= 0)
            draw_gradient_arc(dl,center,radius,first,first+sweep,weight,track,track,alpha);
        else {
            const float units = spokes ? static_cast<float>(count) : total;
            const auto part = [&](float v) {return (spokes ? 1.f : (std::max)(0.f,v))/units;};
            float acc = 0.f;
            if (hover && distance <= outer+3*s && distance >= outer-weight-4*s) {
                for (int i=0;i<count;++i) {
                    const float length = part(data[i]);
                    if (fraction>=acc && fraction<acc+length) { pick=i; break; }
                    acc+=length;
                }
            }
            acc=0;
            for (int i=0;i<count;++i) {
                const auto c=color_at(i);
                const float length = part(data[i]);
                const float a=first+sweep*acc, b=a+sweep*length;
                acc+=length;
                if (length <= 0) continue;
                const bool active = n.markers && i==(pick<0 ? selected : pick);
                const float t=active ? weight : weight*.88f;
                if (spokes) {
                    const float mid=(a+b)*.5f;
                    const float pen=std::clamp(radius*std::fabs(b-a)-n.segment_gap*s,1.f,weight);
                    dl->AddLine(point(mid,outer-weight),point(mid,outer),track.to_u32(alpha),pen);
                    const float r=outer-weight+weight*std::clamp(data[i]/peak,0.f,1.f);
                    dl->AddLine(point(mid,outer-weight),point(mid,r),c.to_u32(alpha),pen);
                    if (active) dl->AddCircleFilled(point(mid,r),2.5f*s,theme.text.to_u32(alpha));
                } else {
                    const float space = (n.segment_gap*s + (n.round_caps ? t : 0.f))/(std::max)(1.f,radius);
                    const float gap = (sweep < 0 ? -.5f : .5f) * (std::min)(space,std::fabs(b-a)*.85f);
                    draw_gradient_arc(dl,center,radius,a+gap,b-gap,t,c,c,alpha);
                    if (n.round_caps) {
                        dl->AddCircleFilled(point(a+gap,radius),t*.5f,c.to_u32(alpha));
                        dl->AddCircleFilled(point(b-gap,radius),t*.5f,c.to_u32(alpha));
                    }
                }
            }
        }
        const int shown = pick >= 0 ? pick : selected;
        const std::string title = n.hide_label ? "" : (n.markers && !name(shown).empty()? name(shown) : n.label);
        const float spacing = title.empty() || !n.show_value ? 0.f : (font_px+big_px)*.28f;
        if (n.show_value)
            text(n.markers ? label(shown) : format_number_safe(n.format,total),
                 {center.x,center.y-spacing},big_px,theme.text);
        if (!title.empty()) text(title,{center.x,center.y+spacing},font_px,theme.text_muted);
    } else {
        const bool bars = n.plot=="bars" || n.plot=="dots";
        const bool names = !n.hide_label && !n.options.empty() && h>font_px*2;
        const float header = n.show_value ? (std::min)(h*.4f,big_px+8*s) : 0.f;
        const float margin = (std::min)(h*.08f, (bars ? 1.f : 5.f)*s);
        const float left = p.x+(bars ? 0.f : margin), right = (std::max)(left+1.f,end.x-(bars ? 0.f : margin));
        const float top = p.y+header+margin;
        const float bottom = (std::max)(top+1.f,end.y-margin-(names?font_px+6*s:0));
        const float step = (right-left)/(bars ? count : (std::max)(last,1));
        const auto cx = [&](int i) {return count==1 ? (right+left)*.5f : left+(i+(bars?.5f:0.f))*step;};
        if (hover) {
            const float pos = std::clamp((mouse.x-left)/(std::max)(step,.001f),0.f,static_cast<float>(count));
            pick = std::clamp(static_cast<int>(pos+(bars?0.f:.5f)),0,last);
        }
        const int shown = pick >= 0 ? pick : selected;
        if (n.show_value) {
            text(label(shown),{p.x,p.y+big_px*.5f},big_px,theme.text,0);
            if (!n.hide_label) text(n.label,{end.x,p.y+big_px*.5f},font_px,theme.text_muted,1);
        }
        float low=bars ? 0.f : data[0], high=bars ? 0.f : data[0];
        for (auto v:data) { low=(std::min)(low,v); high=(std::max)(high,v); }
        if (!bars) for (auto v:compare) { low=(std::min)(low,v); high=(std::max)(high,v); }
        if (high<=low) { low-=1; high+=1; }
        const auto y = [&](float v) { return bottom-(v-low)/(std::max)(.0001f,high-low)*(bottom-top); };
        for (int j=1;j<=n.grid_lines;++j) {
            const float gy=top+(bottom-top)*j/n.grid_lines;
            dl->AddLine({left,gy},{right,gy},theme.border.to_u32(.63f*alpha),s);
        }
        if (names) {
            const int skip=std::clamp(static_cast<int>(std::ceil(29*s/(std::max)(1.f,step))),1,count);
            for (int j=0;j<count;j+=skip) {
                const auto str=name(j);
                const float half=font->CalcTextSizeA(font_px,FLT_MAX,0,str.c_str()).x*.5f;
                const float x=std::clamp(cx(j),p.x+half,(std::max)(p.x+half,end.x-half));
                text(str,{x,end.y-font_px*.5f},font_px,j==shown && n.markers ? theme.text : theme.text_muted);
            }
        }
        if (bars) {
            const float bw = (std::max)(1.f,step-(std::min)(step*.85f,n.segment_gap*s));
            const float radius = (std::min)(theme.radius*s,bw*.5f);
            for (int i=0;i<count;++i) {
                const bool active = n.markers && i==shown;
                const float x = cx(i)-bw*.5f;
                const float ay = y(data[i]), zero = y(0.f);
                const float a = (std::min)(ay,zero), b = (std::max)(ay,zero);
                const auto color = active ? fg : (n.colors.empty()?track:color_at(i));
                if (n.plot == "dots") {
                    const int rows=std::clamp(static_cast<int>((bottom-top)/(std::max)(3*s,bw*1.25f)),2,28);
                    const float pitch=(bottom-top)/rows;
                    const float r=(std::min)(bw*.48f,pitch*.39f);
                    for (int j=0;j<rows;++j) {
                        const float q=bottom-(j+.5f)*pitch;
                        const bool on=q>=a && q<=b;
                        dl->AddCircleFilled({cx(i),q},r,(on ? color : theme.border).to_u32((on ? 1.f:.35f)*alpha),8);
                    }
                    continue;
                }
                if (b-a < .5f) continue;
                const float rad=(std::min)(radius,(b-a)*.5f);
                dl->AddRectFilled({x,a},{x+bw,b},color.to_u32(alpha),rad);
                if (n.hatched && bw>4*s && !active) {
                    const float trim=(std::max)(s,rad*.28f);
                    const float span=bw-2*trim;
                    const float pitch=(std::max)(6*s,(span+b-a)/96.f);
                    for (float v=0;v<span+b-a-2*trim;v+=pitch) {
                        const float from=(std::max)(0.f,v-(b-a-2*trim)), to=(std::min)(v,span);
                        if (from<to) dl->AddLine({x+trim+from,a+trim+v-from},{x+trim+to,a+trim+v-to},
                                                 theme.text.to_u32(alpha*.065f),s);
                    }
                }
                if (n.hatched && bw>8*s && b-a>9*s) {
                    const float ty=data[i]>=0 ? a+4*s : b-4*s;
                    dl->AddLine({cx(i)-bw*.2f,ty},{cx(i)+bw*.2f,ty},theme.text.to_u32(alpha*.8f),1.5f*s);
                }
            }
        } else {
            const float pen=std::clamp(n.thickness, .5f, 16.f)*s;
            const auto series = [&](const std::vector<float>& values, UiColor c) {
                const int points=static_cast<int>(values.size());
                if (points<2) return;
                const float dx=(right-left)/(points-1);
                const int steps=n.smooth ? std::clamp(static_cast<int>(dx/(3*s)),2,16) : 1;
                std::vector<ImVec2> curve;
                curve.reserve(static_cast<size_t>(steps)*(points-1)+1);
                for (int i=0;i<points-1;++i) {
                    for (int j=0;j<steps;++j) {
                        const float t=static_cast<float>(j)/steps;
                        const float v=n.smooth ? chart_curve(values,i,t) : values[i];
                        curve.push_back({left+(i+t)*dx,y(v)});
                    }
                }
                curve.push_back({right,y(values.back())});
                if (n.plot=="area") chart_area(dl,curve,top,bottom,c,alpha*n.area_opacity);
                dl->AddPolyline(curve.data(),static_cast<int>(curve.size()),c.to_u32(alpha),0,pen);
            };
            series(compare,secondary);
            series(data,fg);
            if (n.markers || count==1) {
                const ImVec2 spot(cx(shown),y(data[shown]));
                dl->AddLine({spot.x,top},{spot.x,bottom},fg.to_u32(.28f*alpha),s);
                dl->AddCircleFilled(spot,5*s,fg.to_u32(alpha));
                dl->AddCircleFilled(spot,2.4f*s,theme.bg.to_u32(alpha));
            }
        }
    }
    dl->PopClipRect();
    if (pick>=0 && (!n.show_value || !n.markers)) {
        const auto str=name(pick);
        ImGui::SetTooltip("%s%s%s",str.c_str(),str.empty()?"":"  ",label(pick).c_str());
    }
    return down && pick!=selected ? pick : -1;
}

} // namespace
