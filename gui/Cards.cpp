#include "GuiApp.hpp"

using namespace solar;
using namespace Theme;
namespace ui = ImGui;

void GuiApp::Pick(Tool action)
{
    page = Hidden;
    tool = action;
    highlight = true;
    autoCamera = false;
}

bool GuiApp::Eligible(int id) const
{
    const auto& s = sim->Net().Get(id);
    if (tool == Tool::Request) return s.settings.science || s.files.GetLength();
    return tool == Tool::Select || selected != id;
}

void GuiApp::SelectNode(int id)
{
    if (!Eligible(id)) return;
    highlight = true;
    if (tool == Tool::Select)
    {
        selected = id;
        Open(Node);
        return;
    }
    auto action = tool;
    peer = id;
    Open(action == Tool::Connect ? Link : Order);
    sending = action == Tool::Send;
    if (action == Tool::Request)
    {
        auto& station = sim->Net().Get(peer);
        kind = station.settings.science ? 0 : 2;
        fileId = 0;
    }
}

void GuiApp::SelectBody(int id)
{
    globe = id;
    nearby.Clear();
    if (tool == Tool::Select)
        Open(Globe);
    else
        page = Globe;
}

void GuiApp::Centre(int id)
{
    auto& w = sim->Net().Environment();
    schematic = autoCamera = false;
    camera.Frame(id, id == 0 ? 4.5 * AU : std::max(100., w.Radius(id) * 18));
}

void GuiApp::StationCard()
{
    auto& net = sim->Net();
    auto& s = net.Get(selected);
    auto& g = net.Current();
    Heading(s.name.c_str());
    bool online = g.IsVertexActive(selected);
    ui::TextColored(Tint(online ? Green : Red), "№%d    %s", selected, online ? "В сети" : "Нет связи");
    ui::TextDisabled("%s  %s", s.settings.science ? "Приборы" : "Терминал",
                     s.settings.relay ? "· Ретрансляция" : "");
    ui::ProgressBar(float(s.state.charge / s.settings.capacity), {-1, 9}, "");
    ui::Text("Заряд %.1f кДж   /   %.1f Вт", s.state.charge / 1000, net.Generation(selected, playback.Time()));
    int in = 0, out = 0, ready = 0;
    auto i = *g.FindVertexIndex(selected);
    g.ForEachOutgoing(i, [&](auto) { ++out; });
    g.ForEachIncoming(i, [&](auto) { ++in; });
    for (auto& job : s.queue)
        if (job.wake <= sim->Now()) ++ready;
    ui::Text("Входящих %d    Исходящих %d", in, out);
    ui::Text("Готово %d    Ожидают %zu", ready, s.queue.GetLength() - ready);
    if (auto& a = sim->Active(); a && (a->actor == selected || a->reservedFor == selected))
        ui::TextColored(Tint(0xffc258), "%s · %s",
                        a->job.Local()         ? "Работа"
                        : a->actor == selected ? "Передача"
                                               : "Приём",
                        KindName(a->job.kind));
    ui::Separator();
    if (Primary("Запросить данные", {-1, 0})) Pick(Tool::Request);
    if (ui::Button("Файлы и отправка")) Open(Files);
    ui::SameLine();
    if (ui::Button("Соединить")) Pick(Tool::Connect);
    if (ui::Button("Решения")) Open(DecisionsPanel);
    ui::SameLine();
    if (ui::Button("Настройки")) Open(Settings);
    if (ui::Button("Воздействие"))
    {
        Open(Weather);
        source = 1;
        draft = net.Sources()[source];
        draft->target = selected;
    }
    ui::SameLine();
    if (ui::Button("В центр")) Centre(s.site.body);
    ui::Separator();
    Overline("КАНАЛЫ СТАНЦИИ");
    for (auto& other : net.Stations())
    {
        int b = other.id;
        if (b == selected || (!g.ContainsArc(selected, b) && !g.ContainsArc(b, selected))) continue;
        ui::PushID(b);
        int total = g.ContainsArc(selected, b) + g.ContainsArc(b, selected);
        int active = (g.ContainsArc(selected, b) && g.IsArcActive(selected, b)) +
                     (g.ContainsArc(b, selected) && g.IsArcActive(b, selected));
        ui::TextColored(Tint(active == total ? Green : active ? 0xffc258 : Muted), "%d/%d", active, total);
        ui::SameLine();
        if (ui::Selectable(other.name.c_str()))
        {
            peer = b;
            Open(Link);
        }
        ui::PopID();
    }
}

void GuiApp::BodyCard()
{
    auto& net = sim->Net();
    auto& w = net.Environment();
    auto t = playback.Time();
    bool list = tool != Tool::Select && !nearby.GetLength();
    Heading(list ? "Выбор станции" : w.Name(globe).c_str());
    if (!list)
    {
        auto state = w.At(globe, t);
        ui::Text("Радиус %.5g км  /  %.4g км/с", w.Radius(globe), state.v.Length());
        ui::TextDisabled("X %.6g   Y %.6g км", state.p.x, state.p.y);
        if (globe >= Natural)
            ui::TextWrapped("%s · старт %.1f с · %s", w.IsAsteroid(globe) ? "Астероид" : "Аппарат",
                            w.Born(globe), w.Exists(globe, t) ? "в полёте" : "столкновение");
        if (ui::Button("Приблизить")) Centre(globe);
        ui::SameLine();
        if (ui::Button("Обзор")) Centre(0);
        if (tool == Tool::Select)
        {
            if (!globe && Primary("Солнечная буря"))
            {
                Open(Weather);
                source = 0;
            }
            if (globe && ui::Button("Разместить станцию"))
            {
                newSite = {globe};
                Open(AddSite);
            }
            if (ui::Button("Запустить объект"))
            {
                body = globe;
                Open(Launch);
            }
        }
    }
    ui::Separator();
    Overline("СТАНЦИИ");
    for (auto& s : net.Stations())
    {
        bool show = list || s.site.body == globe;
        for (auto b : nearby)
            show |= b == s.site.body;
        if (!show) continue;
        ui::PushID(s.id);
        ui::BeginDisabled(!Eligible(s.id));
        if (ui::Selectable((std::to_string(s.id) + "   " + s.name).c_str())) SelectNode(s.id);
        ui::EndDisabled();
        ui::PopID();
    }
    if (nearby.GetLength() > 1)
    {
        Overline("ОБЪЕКТЫ РЯДОМ");
        for (auto id : nearby)
            if (id != globe && ui::Selectable(w.Name(id).c_str()))
            {
                SelectBody(id);
                break;
            }
    }
}

void GuiApp::UpdatePreview()
{
    auto& w = sim->Net().Environment();
    double t = playback.Time();
    preview.reset();
    if (sim->Active() || !w.Exists(body, t) || !std::isfinite(offset.Length() + velocity.Length())) return;
    State st = w.At(body, t);
    st.p = st.p + offset;
    st.v = st.v + velocity;
    for (int i = 0; i < w.Count(); ++i)
        if (w.Exists(i, t) && (w.At(i, t).p - st.p).Length() <= w.Radius(i) + radius) return;
    preview = w.Preview(st, radius, t, 3600);
}

void GuiApp::Aim(const mapview::View& view, bool hover)
{
    if (sim->Active()) return;
    auto& w = sim->Net().Environment();
    auto mouse = ui::GetMousePos();
    auto centre = w.At(body, playback.Time()).p;
    if (!aiming && hover && ui::IsMouseClicked(0))
    {
        offset = view.Point(mouse) - centre;
        aiming = true;
    }
    auto start = view.Project(centre + offset);
    if (aiming && (hover || ui::IsMouseReleased(0)))
    {
        velocity.x = (start.x - mouse.x) * pull;
        velocity.y = (mouse.y - start.y) * pull;
        if (ui::IsMouseReleased(0) && (ui::GetMouseDragDelta(0).x != 0 || ui::GetMouseDragDelta(0).y != 0 ||
                                       hypotf(mouse.x - start.x, mouse.y - start.y) > 2))
            aiming = false;
        UpdatePreview();
    }
    auto* draw = ui::GetWindowDrawList();
    if (preview)
        for (std::size_t i = 1; i < preview->track.GetLength(); i += 2)
            draw->AddLine(view.Project(preview->track.Get(i - 1).p), view.Project(preview->track.Get(i).p),
                          Color(Purple), 2);
    ImVec2 tip{start.x + float(velocity.x / pull), start.y - float(velocity.y / pull)};
    draw->AddCircle(start, std::clamp(float(radius / view.km), 5.f, 300.f), Color(preview ? Green : Red), 36,
                    2);
    draw->AddLine(start, tip, Color(Green), 2);
    float angle = atan2f(tip.y - start.y, tip.x - start.x);
    for (float d : {-.45f, .45f})
        draw->AddLine(tip, {tip.x - 10 * cosf(angle + d), tip.y - 10 * sinf(angle + d)}, Color(Green), 2);
    char text[64];
    snprintf(text, sizeof(text), "%.3g км/с", velocity.Length());
    draw->AddText({tip.x + 8, tip.y}, Color(Green), text);
}
