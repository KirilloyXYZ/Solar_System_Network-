#include "GuiApp.hpp"
#include <algorithm>
#include <cmath>

using namespace solar;
using namespace Theme;
namespace ui=ImGui;

void GuiApp::ApplyTheme()
{
    ui::StyleColorsDark();
    auto& style=ui::GetStyle();
    style.WindowPadding={14,12};
    style.FramePadding={9,6};
    style.ItemSpacing={8,7};
    style.ChildRounding=9;
    style.FrameRounding=6;
    style.GrabRounding=4;
    style.ScrollbarSize=9;
    auto* c=style.Colors;
    c[ImGuiCol_WindowBg]=Tint(Background);
    c[ImGuiCol_ChildBg]=Tint(Panel);
    c[ImGuiCol_PopupBg]=Tint(Inset);
    c[ImGuiCol_Border]=Tint(Border);
    c[ImGuiCol_Text]=Tint(Text);
    c[ImGuiCol_TextDisabled]=Tint(Muted);
    c[ImGuiCol_Button]=Tint(0x1d3450);
    c[ImGuiCol_FrameBg]=Tint(Inset);
    c[ImGuiCol_CheckMark]=Tint(Green);
    c[ImGuiCol_PlotHistogram]=Tint(Green);
    c[ImGuiCol_Header]=Tint(0x1a456a);
}

GuiApp::GuiApp()
{
    LoadKernels(KernelFolder());
    Reset();
}

void GuiApp::Reset()
{
    auto setup=config;
    setup.date=date;
    auto fresh=std::make_unique<Simulator>(setup);
    config=setup;
    sim=std::move(fresh);
    selected=1; peer=2; focus=0; scale=1; pan={}; budget=0; running=false;
    newSite.body=body=target=3;
    experiment.reset();
    error.clear();
}

void GuiApp::ValidateSelection()
{
    auto& n=sim->net;
    if (!n.Topology().ContainsVertex(selected)) selected=n.Stations().Get(0).id;
    if (!n.Topology().ContainsVertex(peer) || (peer==selected && n.Stations().GetLength()>1))
    {
        peer=selected;
        for (auto& station:n.Stations()) if (station.id!=selected) { peer=station.id; break; }
    }
}

void GuiApp::Poll()
{
    try
    {
        if (pending)
        {
            auto execute=std::move(pending);
            pending={};
            error.clear();
            execute();
            ValidateSelection();
            if (!sim->active) sim->net.Refresh(sim->now);
        }
        if (experiment && !experiment->Done())
        {
            for (int i=0;i<4 && !experiment->Done();++i) experiment->Tick();
            return;
        }
        if (!running) return;
        budget+=std::min(.15f,ui::GetIO().DeltaTime)*speed;
        for (int i=0;i<12 && budget>=0 && sim->now<sim->net.Environment().Limit();++i)
        {
            double previous=sim->now;
            sim->Step();
            budget-=sim->now-previous;
        }
        if (sim->now>=sim->net.Environment().Limit()) running=false;
    }
    catch (const std::exception& e)
    {
        error=e.what();
        running=false;
        if (experiment && !experiment->Done()) experiment.reset();
    }
}

void GuiApp::PickStation(const char* label,int& address,bool all)
{
    auto& n=sim->net;
    if (!n.Topology().ContainsVertex(address)) address=all ? 0 : selected;
    auto name=address ? n.Get(address).name : std::string("Вся сеть");
    if (ui::BeginCombo(label,name.c_str()))
    {
        if (all && ui::Selectable("Вся сеть",address==0)) address=0;
        for (auto& station:n.Stations())
        {
            ui::PushID(station.id);
            if (ui::Selectable(station.name.c_str(),station.id==address)) address=station.id;
            ui::PopID();
        }
        ui::EndCombo();
    }
}

void GuiApp::PickBody(const char* label,int& index)
{
    auto& world=sim->net.Environment();
    if (ui::BeginCombo(label,world.Name(index).c_str()))
    {
        for (int i=0;i<world.Count();++i)
        {
            ui::PushID(i);
            if (ui::Selectable(world.Name(i).c_str(),index==i)) index=i;
            ui::PopID();
        }
        ui::EndCombo();
    }
}

void GuiApp::Toolbar()
{
    Heading("Solar System Network",21);
    ui::SameLine(248);
    bool busy=experiment && !experiment->Done();
    ui::BeginDisabled(busy || sim->now>=sim->net.Environment().Limit());
    if (Primary(running ? "Пауза" : "Пуск",{78,0})) running=!running;
    ui::SameLine();
    if (ui::Button("Шаг")) { running=false; budget=0; pending=[this]{sim->Step();}; }
    ui::SameLine();
    ui::SetNextItemWidth(114);
    ui::SliderFloat("##speed",&speed,1,50000,"%.0f x",ImGuiSliderFlags_Logarithmic);
    ui::EndDisabled();
    ui::SameLine();
    ui::TextColored(Tint(Blue),"%s TDB",Calendar(sim->net.Environment().epoch+sim->now).c_str());
    const char* pages[]={"Задания","Станции","Связь","Среда","Решения","Сравнение","Сценарий"};
    for (int i=0;i<7;++i)
    {
        if (i) ui::SameLine();
        if (i==page) ui::PushStyleColor(ImGuiCol_Button,Tint(0x17629a));
        bool pressed=ui::Button(pages[i]);
        if (i==page) ui::PopStyleColor();
        if (pressed) page=i;
    }
}

void GuiApp::Draw()
{
    auto size=ui::GetIO().DisplaySize;
    ui::SetNextWindowPos({0,0});
    ui::SetNextWindowSize(size);
    ui::Begin("Solar",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings);
    Toolbar();
    if (!error.empty())
    {
        if (ui::SmallButton("Закрыть")) error.clear();
        ui::SameLine(); ui::PushStyleColor(ImGuiCol_Text,Tint(Red));
        ui::TextWrapped("%s",error.c_str()); ui::PopStyleColor();
    }
    auto space=ui::GetContentRegionAvail();
    float inspector=std::clamp(space.x*.36f,370.f,475.f);
    ui::BeginGroup();
    float left=space.x-inspector-ui::GetStyle().ItemSpacing.x;
    ui::PushStyleColor(ImGuiCol_ChildBg,Tint(0x080f1c));
    ui::BeginChild("map",{left,std::max(200.f,space.y*.68f)},ImGuiChildFlags_Borders,
                   ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
    Map();
    ui::EndChild();
    ui::PopStyleColor();
    ui::BeginChild("history",{left,0},ImGuiChildFlags_Borders);
    Timeline();
    ui::EndChild();
    ui::EndGroup();
    ui::SameLine();
    ui::BeginChild("inspector",{0,0},ImGuiChildFlags_Borders);
    ui::PushItemWidth(std::max(130.f,ui::GetContentRegionAvail().x*.55f));
    switch (page)
    {
        case 0: Jobs(); break;
        case 1: Stations(); break;
        case 2: Channels(); break;
        case 3: Environment(); break;
        case 4: Decisions(); break;
        case 5: Comparison(); break;
        case 6: Setup(); break;
    }
    ui::PopItemWidth();
    ui::EndChild();
    ui::End();
}

void GuiApp::Timeline()
{
    auto& s=*sim;
    if (s.active)
    {
        auto& a=*s.active;
        ui::TextColored(Tint(Green),"%s   /   %s   /   %.2f с",s.net.Get(a.actor).name.c_str(),
                        KindName(a.job.kind),a.finish-s.now);
        ui::ProgressBar(float((s.now-a.start)/(a.finish-a.start)),{-1,6},"");
        if (!a.job.Local()) ui::Text("Излучено %zu Б    Получено %zu Б    Кадр %zu Б",a.emitted,a.received,a.frame.size());
    }
    else Overline("ЖУРНАЛ СОБЫТИЙ");
    ui::Separator();
    for (auto i=s.log.GetLength();i>0;--i)
    {
        auto& e=s.log.Get(i-1);
        ui::TextColored(Tint(Muted),"%9.2f",e.time);
        ui::SameLine(102); ui::TextWrapped("%s",e.text.c_str());
    }
}
