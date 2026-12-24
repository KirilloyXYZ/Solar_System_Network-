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
    Reset();
}

void GuiApp::Reset(Scene mode)
{
    auto fresh = mode == Scene::Demo || mode == Scene::Failure
                     ? Showcase::Create(mode == Scene::Demo)
                     : std::make_unique<Simulator>(config, mode == Scene::Benchmark);
    if (mode == Scene::Free)
    {
        auto& net = fresh->EditNetwork();
        auto earth = net.Add("Земля · Центр", {3, 165}, false);
        auto settings = net.Get(earth).settings;
        settings.capacity = 1e6 * config.battery;
        net.ConfigureStation(earth, settings, settings.capacity);
        fresh->SetAutomatic(false);
    }
    CameraTexture(nullptr);
    scene = mode;
    mapLinks = {};
    nextScene = mode == Scene::Free;
    failureTask = 0;
    layer = 0;
    highlight = connectNew = false;
    schematic = mode == Scene::Failure;
    stopWhenIdle = false;
    filter = 0;
    mission = fileId = 0;
    sending = showClosed = autoCamera = autoSpeed = false;
    autoFrom = autoTo = 0;
    transition = 0;
    notice.clear();
    lastFailure = -1;
    draft.reset();
    preview.reset();
    tool = Tool::Select;
    measured = elapsed = sampled = 0;
    nearby.Clear();
    hits.Clear();
    if (mode != Scene::Benchmark)
    {
        page = Hidden;
        speed = mode == Scene::Failure ? 60 : 600;
        kind = 0;
    }
    fresh->Observe();
    sim=std::move(fresh);
    selected = 1;
    peer = mode == Scene::Demo ? Showcase::Mars : mode == Scene::Free ? 1 : 2;
    camera = {};
    playback = {};
    running = mode == Scene::Demo;
    singleStep = false;
    newSite.body = body = 3;
    experiment.reset();
    error.clear();
}

void GuiApp::StartFailure()
{
    Reset(Scene::Failure);
    failureTask = Showcase::RequestImage(*sim);
    Watch(failureTask);
    autoSpeed = true;
    running = true;
}

void GuiApp::ValidateSelection()
{
    auto& n=sim->Net();
    if (!n.Current().ContainsVertex(selected))
    {
        Open(Hidden);
        selected = n.Stations().Get(0).id;
    }
    if (!n.Current().ContainsVertex(peer) || (peer==selected && n.Stations().GetLength()>1))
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
            playback.Sync(*sim);
            execute();
            sim->Observe();
            ValidateSelection();
        }
        if (pendingUi)
        {
            auto execute=std::move(pendingUi);
            pendingUi={};
            execute();
        }
        using Clock=std::chrono::steady_clock;
        auto deadline=Clock::now()+std::chrono::milliseconds(6);
        if (experiment && !experiment->Done())
        {
            for (int i=0;i<4 && !experiment->Done() && Clock::now()<deadline;++i) experiment->Tick();
            return;
        }
        if (!running && !singleStep) return;
        if (stopWhenIdle)
        {
            if (sim->Active()) playback.Step(*sim, deadline);
            if (!sim->Active())
            {
                stopWhenIdle = false;
                Open(Launch);
            }
            return;
        }
        if (singleStep)
            singleStep = !playback.Step(*sim, deadline);
        else
        {
            double frame = std::min(autoSpeed ? .05f : .15f, ui::GetIO().DeltaTime);
            double target = playback.Time() + frame * PlaybackRate();
            if (autoSpeed && mission)
                target = std::min(target, sim->Transport().Lookup(mission).request.expires);
            // Stop at the existing TX boundary before the first frame reaches the relay.
            if (failureTask && sim->Active()) target = std::min(target, sim->Active()->hop.tx.end);
            bool started = playback.Tick(*sim, target, deadline, pauseOnSend || failureTask,
                                         autoSpeed || autoCamera ? mission : 0);
            if (started && pauseOnSend) running = false;
        }
        if (failureTask && sim->Active() && sim->Now() >= sim->Active()->hop.tx.end)
        {
            if (!Showcase::InterruptRelay(*sim, failureTask))
                error = "Команда не прошла через земной ретранслятор.";
            failureTask = 0;
        }
        elapsed += ui::GetIO().DeltaTime;
        if (elapsed >= .4)
        {
            measured = (playback.Time() - sampled) / elapsed;
            sampled = playback.Time();
            elapsed = 0;
        }
    }
    catch (const std::exception& e)
    {
        error=e.what();
        running=singleStep=false;
        if (experiment && !experiment->Done()) experiment.reset();
    }
}

bool GuiApp::PickStation(const char* label, int& address, bool all)
{
    auto& n=sim->Net();
    bool picked = false;
    if (!n.Current().ContainsVertex(address)) address=all ? 0 : selected;
    auto name=address ? n.Get(address).name : std::string("Вся сеть");
    if (ui::BeginCombo(label,name.c_str()))
    {
        if (all && ui::Selectable("Вся сеть",address==0)) address=0;
        for (auto& station:n.Stations())
        {
            ui::PushID(station.id);
            if (ui::Selectable(station.name.c_str(), station.id == address))
            {
                address = station.id;
                picked = true;
            }
            ui::PopID();
        }
        ui::EndCombo();
    }
    return picked;
}

void GuiApp::PickBody(const char* label,int& index)
{
    auto& world=sim->Net().Environment();
    if (index >= world.Count()) index = 3;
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

void GuiApp::Timeline()
{
    auto& s=*sim;
    Heading("Журнал событий");
    ui::Checkbox("Автопауза при передаче", &pauseOnSend);
    ui::SameLine();
    ui::TextColored(Tint(Muted), "%.3f с", playback.Time());
    if (s.Active())
    {
        auto& a=*s.Active();
        if (a.job.Local())
            ui::Text("%s · %s", s.Net().Get(a.actor).name.c_str(), KindName(a.job.kind));
        else
        {
            const auto& h = a.hop;
            ui::TextColored(Tint(a.broken ? Red : 0xffce68), "%d > %d   %s   /   %s", h.from, h.to,
                            KindName(a.job.kind), s.Net().GetMode(h.mode).name.c_str());
            ui::TextWrapped("TX %.4f–%.4f   RX %.4f–%.4f с", h.tx.begin, h.tx.end, h.rx.begin, h.rx.end);
        }
        ui::ProgressBar(float((playback.Time()-a.start)/(a.finish-a.start)),{-1,6},"");
        if (!a.job.Local()) ui::Text("Излучено %zu Б    Получено %zu Б    Кадр %zu Б",a.emitted,a.received,a.frame.size());
    }
    else Overline("ЖУРНАЛ СОБЫТИЙ");
    ui::Separator();
    if (!s.LogEntries().GetLength())
    {
        Note("Нажмите на линию, чтобы проверить связь в обе стороны. Для разбора первого перехода включите "
             "автопаузу.");
    }
    ui::Combo("События", &filter, "Все\0Миссия\0Станция\0Ошибки\0");
    if (filter == 1) ui::Text("Миссия №%llu", (unsigned long long)mission);
    if (filter == 2) PickStation("Станция", selected);
    for (auto i=s.LogEntries().GetLength();i>0;--i)
    {
        auto& e=s.LogEntries().Get(i-1);
        if ((filter == 1 && (!mission || mission != e.task)) ||
            (filter == 2 && selected != e.from && selected != e.to) ||
            (filter == 3 && e.type != EventType::Warning))
            continue;
        ui::PushID(int(i));
        char stamp[32];
        snprintf(stamp, sizeof(stamp), "%.3f", e.time);
        if (ui::SmallButton(stamp))
        {
            auto& g = sim->Net().Current();
            if (e.task)
                Watch(e.task);
            else if (g.ContainsVertex(e.from))
            {
                selected = e.from;
                if (g.ContainsVertex(e.to))
                {
                    peer = e.to;
                    Open(Link);
                }
                else
                    Open(Node);
            }
        }
        ui::PopID();
        ui::SameLine(92);
        const unsigned colors[] = {Text, 0xffce68, Red, Green, Purple};
        ui::PushStyleColor(ImGuiCol_Text, Tint(colors[int(e.type)]));
        ui::TextWrapped("%s", e.text.c_str());
        ui::PopStyleColor();
    }
}

void GuiApp::Open(int panel)
{
    aiming = false;
    page = panel;
    tool = Tool::Select;
    sending = false;
    preview.reset();
    draft.reset();
    if (panel == Launch)
    {
        running = singleStep = schematic = autoCamera = false;
        UpdatePreview();
    }
}

void GuiApp::Toolbar()
{
    if (ui::Button("Меню")) ui::OpenPopup("Инструменты");
    if (ui::BeginPopup("Инструменты"))
    {
        Overline("УПРАВЛЕНИЕ СЕТЬЮ");
        const char* names[] = {"Запросить данные", "Станции",      "Каналы",        "Среда и помехи",
                               "Решения",          "Эксперименты", "Новый сценарий"};
        for (int i = 0; i < 7; ++i)
            if (ui::MenuItem(names[i])) Open(i);
        ui::Separator();
        if (ui::MenuItem("Разместить станцию")) Open(AddSite);
        if (ui::MenuItem("Запустить объект")) Open(Launch);
        if (ui::MenuItem("Файлы")) Open(Files);
        ui::Separator();
        ui::Checkbox("Пауза в начале передачи", &pauseOnSend);
        ui::Checkbox("Орбиты", &showOrbits);
        ui::Checkbox("Размеры тел в масштабе", &trueSizes);
        ui::Checkbox("Следы движения", &trails);
        ui::EndPopup();
    }
    ui::SameLine();
    bool blocked = page == Launch || (experiment && !experiment->Done());
    bool typing = ui::GetIO().WantTextInput || ui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
    if (!typing && ui::IsKeyPressed(ImGuiKey_Escape)) Open(Hidden);
    if (!typing && ui::IsKeyPressed(ImGuiKey_Home))
    {
        camera = {};
        autoCamera = schematic = false;
    }
    ui::BeginDisabled(blocked);
    if (Primary(running ? "Пауза" : "Пуск", {72, 0}) ||
        (!blocked && !typing && ui::IsKeyPressed(ImGuiKey_Space, false)))
    {
        singleStep = false;
        running = !running;
    }
    ui::SameLine();
    if (ui::Button("Шаг"))
    {
        running = false;
        singleStep = true;
    }
    ui::SameLine();
    ui::SetNextItemWidth(ui::GetIO().DisplaySize.x < 1020 ? 115 : 162);
    float rate = autoSpeed ? float(PlaybackRate()) : speed;
    const char* format = autoSpeed ? "Авто %.3g x" : "%.2f x";
    if (autoSpeed && autoCamera && transition > 0) format = "Авто · камера";
    if (ui::SliderFloat("##speed", &rate, .01f, 1000000, format,
                        ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp))
    {
        speed = rate;
        autoSpeed = false;
    }
    ui::SameLine();
    if (ui::Button("Темп")) ui::OpenPopup("Скорости");
    if (ui::BeginPopup("Скорости"))
    {
        for (auto k : {1, 60, 600, 5000, 50000, 1000000})
            if (ui::MenuItem((std::to_string(k) + " x").c_str()))
            {
                speed = float(k);
                autoSpeed = false;
            }
        ui::EndPopup();
    }
    ui::EndDisabled();
    ui::SameLine();
    ui::TextDisabled("Факт %.4g x", running ? measured : 0.);
    ui::SameLine();
    double time = sim->Net().Environment().Time(playback.Time());
    int clock = int(std::fmod(time, Day));
    ui::TextColored(Tint(Blue), "Сутки %.0f  %02d:%02d:%02d", std::floor(time / Day), clock / 3600,
                    clock / 60 % 60, clock % 60);
    if (ui::GetContentRegionAvail().x > 1110)
    {
        ui::SameLine(ui::GetWindowWidth() - 304);
        if (ui::Button("Среда")) Open(Weather);
        ui::SameLine();
        if (ui::Button("Эксперименты")) Open(Trials);
        ui::SameLine();
        if (ui::Button("Сценарий")) Open(Scenario);
    }
}

void GuiApp::Draw()
{
    const auto size = ui::GetIO().DisplaySize;
    ui::SetNextWindowPos({0, 0});
    ui::SetNextWindowSize(size);
    ui::Begin("Solar", nullptr,
              ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                  ImGuiWindowFlags_NoBringToFrontOnFocus);
    Toolbar();
    if (!error.empty())
    {
        if (ui::SmallButton("Закрыть")) error.clear();
        ui::SameLine();
        ui::PushStyleColor(ImGuiCol_Text, Tint(Red));
        ui::TextWrapped("%s", error.c_str());
        ui::PopStyleColor();
    }
    ui::PushStyleColor(ImGuiCol_ChildBg, Tint(0x070e1b));
    ui::BeginChild("map", {0, -ui::GetFrameHeightWithSpacing()}, ImGuiChildFlags_Borders,
                   ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    Map();
    ui::EndChild();
    ui::PopStyleColor();
    auto count = sim->Transport().results.GetLength();
    if (ui::Button(("Миссии  " + std::to_string(count)).c_str())) Open(page == Tasks ? Hidden : Tasks);
    ui::SameLine();
    if (ui::Button("Журнал")) Open(page == Journal ? Hidden : Journal);
    ui::SameLine();
    if (tool != Tool::Select)
    {
        if (ui::Button("Отмена")) Open(Node);
        ui::SameLine();
        if (ui::Button("Список"))
        {
            nearby.Clear();
            globe = 0;
            page = Globe;
        }
        ui::SameLine();
        ui::TextColored(Tint(Green), "№%d   Выберите %s на карте или в списке", selected,
                        tool == Tool::Request   ? "исполнителя"
                        : tool == Tool::Connect ? "вторую станцию"
                                                : "получателя");
    }
    else if (auto& a = sim->Active())
    {
        ui::TextColored(Tint(a->broken ? Red : 0xffc258), "№%llu   %s   %s",
                        (unsigned long long)a->job.request.id, KindName(a->job.kind),
                        sim->Net().Get(a->actor).name.c_str());
        if (!a->job.Local())
        {
            ui::SameLine();
            ui::Text("> %s", sim->Net().Get(a->reservedFor).name.c_str());
        }
        ui::SameLine();
        ui::ProgressBar(float((playback.Time() - a->start) / (a->finish - a->start)), {-1, 10}, "");
    }
    else if (auto n = sim->LogEntries().GetLength(); n > 1)
        ui::TextDisabled("%s", sim->LogEntries().Get(n - 1).text.c_str());
    else
        ui::TextDisabled("Выберите объект на карте    /    Колесо — масштаб    /    Пробел — пауза");
    ui::End();

    if (page == Hidden) return;
    const bool small = size.x < 970;
    float width = small ? size.x - 28 : page == Node || page == Globe ? 326.f : 436.f;
    float height = small ? size.y * .44f : size.y - 162;
    ui::SetNextWindowPos({size.x - width - 20, size.y - height - 59});
    ui::SetNextWindowSize({width, height});
    ui::PushStyleColor(ImGuiCol_WindowBg, Tint(Panel, 249));
    ui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10);
    bool visible = true;
    ui::Begin("Управление###card", &visible,
              ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                  ImGuiWindowFlags_NoSavedSettings);
    ui::PushID(page);
    ui::BeginChild("content");
    ui::PushItemWidth(std::max(132.f, ui::GetContentRegionAvail().x * .55f));
    switch (page)
    {
        case Order:
            Jobs();
            break;
        case Settings:
            Stations();
            break;
        case Link:
            Channels();
            break;
        case Weather:
            Environment();
            break;
        case DecisionsPanel:
            Decisions();
            break;
        case Trials:
            Comparison();
            break;
        case Scenario:
            Setup();
            break;
        case Node:
            StationCard();
            break;
        case Globe:
            BodyCard();
            break;
        case Tasks:
            Missions();
            break;
        case Journal:
            Timeline();
            break;
        case Files:
            FileList();
            break;
        case Launch:
            LaunchForm();
            break;
        case AddSite:
            PlaceSite();
            break;
    }
    ui::PopItemWidth();
    ui::EndChild();
    ui::PopID();
    ui::End();
    ui::PopStyleVar();
    ui::PopStyleColor();
    if (!visible) Open(Hidden);
}
