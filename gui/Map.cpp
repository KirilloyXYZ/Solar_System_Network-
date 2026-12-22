#include "GuiApp.hpp"
#include <cstdio>
#include <cmath>

using namespace solar;
using namespace Theme;
namespace ui=ImGui;

void GuiApp::Map()
{
    auto& n=sim->Net();
    auto& w=n.Environment();
    double t=sim->Now();
    ui::SetNextItemWidth(136);
    int before=focus;
    PickBody("##focus",focus);
    if (before!=focus) { pan={}; scale=1; }
    ui::SameLine();
    if (ui::Button("Вся система")) { focus=0; scale=.24f; pan={}; }
    ui::SameLine();
    if (ui::Button("Сброс")) { focus=0; pan={}; scale=1; }

    auto start=ui::GetCursorScreenPos(),area=ui::GetContentRegionAvail();
    if (area.x<5 || area.y<5) return;
    ui::InvisibleButton("orbit",area,ImGuiButtonFlags_MouseButtonLeft);
    auto& io=ui::GetIO();
    bool hover=ui::IsItemHovered();
    if (ui::IsItemActive() && ui::IsMouseDragging(0)) { pan.x+=io.MouseDelta.x; pan.y+=io.MouseDelta.y; }
    ImVec2 origin{start.x+area.x*.5f,start.y+area.y*.5f};
    if (hover && io.MouseWheel)
    {
        float previous=scale;
        scale=std::clamp(scale*std::pow(1.17f,io.MouseWheel),.05f,10000.f);
        float k=scale/previous;
        pan.x=k*pan.x+(1-k)*(io.MousePos.x-origin.x);
        pan.y=k*pan.y+(1-k)*(io.MousePos.y-origin.y);
    }
    auto* draw=ui::GetWindowDrawList();
    draw->PushClipRect(start,{start.x+area.x,start.y+area.y},true);
    unsigned seed=87;
    auto random=[&](){seed=1664525*seed+1013904223; return (seed>>8)/16777216.f;};
    for (int i=0;i<260;++i)
        draw->AddCircleFilled({start.x+area.x*random(),start.y+area.y*random()},.5f+random()*.6f,
                              Color(0xa6c4fa,40+int(random()*100)),5);
    auto centre=w.At(focus,t).p;
    float radius=.42f*std::min(area.x,area.y);
    double extent=focus ? std::max(20000.,w.Radius(focus)*10) : 1.74*AU;
    double factor=radius*scale/extent;
    auto project=[&](Vec p) {
        Vec d=p-centre;
        if (!focus && d.Length()>1.8*AU)
        {
            double x=d.Length()/AU;
            d=d*((1.8+1.65*std::log(x/1.8))/x);
        }
        return ImVec2{float(origin.x+pan.x+d.x*factor),float(origin.y+pan.y-d.y*factor)};
    };
    auto inside=[&](ImVec2 p){return p.x>=start.x && p.y>=start.y &&
        p.x<start.x+area.x && p.y<start.y+area.y;};
    auto near=[&](ImVec2 p){return hover && hypotf(p.x-io.MousePos.x,p.y-io.MousePos.y)<10;};
    auto sun=project({});
    if (!focus)
    {
        for (int i=1;i<=8;++i)
        {
            auto p=project(w.At(i,t).p);
            float r=hypotf(p.x-sun.x,p.y-sun.y);
            if (r<8000) draw->AddCircle(sun,r,Color(0x293e5a,175),180);
        }
    }
    const unsigned colors[]={0xffc35c,0xb8b2af,0xf7bf76,0x50adff,0xee835f,
                             0xd4ae8d,0xe5cd8b,0x7cdacb,0x678cff};
    struct Box { float x,y,w,h; };
    ArraySequence<Box> labels;
    auto label=[&](ImVec2 p,float r,const std::string& text)
    {
        auto size=ui::CalcTextSize(text.c_str());
        float padding=r+6;
        for (auto pos : {ImVec2{p.x+padding,p.y-8},ImVec2{p.x-padding-size.x,p.y-8},
                         ImVec2{p.x-size.x/2,p.y-padding-size.y},ImVec2{p.x-size.x/2,p.y+padding}})
        {
            if (pos.x<start.x || pos.x+size.x>=start.x+area.x || pos.y<start.y ||
                pos.y+size.y>=start.y+area.y-23) continue;
            bool overlap=false;
            for (auto& b:labels)
                if (b.x<pos.x+size.x+3 && b.x+b.w+3>pos.x && b.y<pos.y+size.y+2 && b.y+b.h+2>pos.y)
                    overlap=true;
            if (overlap) continue;
            labels.Append({pos.x,pos.y,size.x,size.y});
            draw->AddText({pos.x+1,pos.y+1},Color(Background),text.c_str());
            draw->AddText(pos,Color(Text),text.c_str());
            return;
        }
    };
    for (int i=0;i<w.Count();++i)
    {
        if (!w.Exists(i,t)) continue;
        auto p=project(w.At(i,t).p);
        if (!inside(p)) continue;
        bool minor=i>8;
        float r=std::clamp(float(w.Radius(i)*factor),minor ? 2.f : i==0 ? 13.f : 6.f,2000.f);
        auto color=minor ? 0xb4c0d2u : colors[i];
        if (!minor || focus==i)
        {
            for (int glow=4;glow>0;--glow)
                draw->AddCircleFilled(p,r+glow*(i ? 2.5f:5.f),Color(color,i ? 11:16),48);
            draw->AddCircleFilled(p,r,Color(color),48);
            if (i==6) draw->AddEllipse(p,{r*1.75f,r*.52f},Color(color),-.3f);
            if (i) draw->AddCircleFilled({p.x+.25f*r,p.y+.15f*r},r*.72f,Color(0x142235,74),48);
        }
        else draw->AddCircleFilled(p,r,Color(color),12);
        if (!minor || focus || near(p))
            label(p,r,w.Name(i));
        if (near(p))
        {
            auto v=w.At(i,t);
            ui::SetTooltip("%s\n%.0f км от Солнца\n%.3f км/с",w.Name(i).c_str(),v.p.Length(),v.v.Length());
            if (ui::IsMouseDoubleClicked(0)) { focus=i; scale=1; pan={}; }
        }
    }
    auto point=[&](const Station& s){
        auto p=project(w.Position(s.site,t));
        if (!focus)
        {
            float a=2.4f*s.id;
            p.x+=std::cos(a)*22; p.y+=std::sin(a)*22;
        }
        return p;
    };
    int activeCount=0;
    for (auto& s:n.Stations())
    {
        auto p=point(s);
        n.Topology().ForEachOutgoing(*n.Topology().FindVertexIndex(s.id),[&](auto arc){
            int to=n.Topology().GetVertexKey(arc.to);
            auto q=point(n.Get(to));
            bool active=sim->Active() && sim->Active()->hop.arc==arc.id;
            if (!active && !n.Topology().Available(arc)) return;
            ++activeCount;
            float dx=q.x-p.x,dy=q.y-p.y,len=hypotf(dx,dy);
            if (len<5 || (!inside(p) && !inside(q))) return;
            float x=dx/len,y=dy/len;
            ImVec2 a{p.x-y*3,p.y+x*3},b{q.x-y*3,q.y+x*3};
            auto color=active ? Color(0xffce68) : Color(s.id==selected ? Green : Blue,150);
            draw->AddLine(a,b,color,active ? 2.8f:1.2f);
            float u=.62f;
            if (active)
            {
                auto& h=sim->Active()->hop;
                u=std::clamp(float((t-h.tx.begin)/(h.rx.end-h.tx.begin)),0.f,1.f);
            }
            ImVec2 c{a.x+u*dx,a.y+u*dy};
            draw->AddTriangleFilled(c,{c.x-8*x+4*y,c.y-8*y-4*x},{c.x-8*x-4*y,c.y-8*y+4*x},color);
        });
    }
    for (auto& st:n.Stations())
    {
        auto p=point(st);
        if (!inside(p)) continue;
        auto color=Color(n.Online(st.id,t) && st.state.charge>0 ? Green : Red);
        if (selected==st.id) draw->AddCircle(p,10,Color(Text),24,1.5f);
        draw->AddRectFilled({p.x-4,p.y-4},{p.x+4,p.y+4},color,2);
        if (near(p))
        {
            ui::SetTooltip("%s  /  №%d\nЗаряд %.1f%%",st.name.c_str(),st.id,100*st.state.charge/st.settings.capacity);
            if (ui::IsMouseClicked(0)) { selected=st.id; ValidateSelection(); }
        }
    }
    char legend[192];
    std::snprintf(legend,sizeof(legend),"%zu станций     %d активных направлений     %s",
        n.Stations().GetLength(),activeCount,focus ? "линейный масштаб" : "схема");
    draw->AddText({start.x+2,start.y+area.y-20},Color(Muted),legend);
    draw->PopClipRect();
}
