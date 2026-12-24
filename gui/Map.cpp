#include "GuiApp.hpp"
#include <algorithm>
#include <cmath>

using namespace solar;
using namespace Theme;
namespace ui=ImGui;

namespace
{
ImVec2 Mix(ImVec2 a, ImVec2 b, float t)
{
    return {a.x + t * (b.x - a.x), a.y + t * (b.y - a.y)};
}

float Distance(ImVec2 p, ImVec2 a, ImVec2 b)
{
    float dx = b.x - a.x, dy = b.y - a.y;
    auto q = Mix(
        a, b, std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / std::max(1.f, dx * dx + dy * dy), 0.f, 1.f));
    return hypotf(p.x - q.x, p.y - q.y);
}

void Arrow(ImDrawList* draw, ImVec2 a, ImVec2 b, unsigned color)
{
    float length = std::max(1.f, hypotf(b.x - a.x, b.y - a.y));
    ImVec2 u{(b.x - a.x) / length, (b.y - a.y) / length};
    auto pos = Mix(a, b, .6f);
    for (float k : {-4.f, 4.f})
        draw->AddLine(pos, {pos.x - 9 * u.x - k * u.y, pos.y - 9 * u.y + k * u.x}, Color(color), 1.8f);
}

void Dashes(ImDrawList* draw, ImVec2 a, ImVec2 b, unsigned tint = Purple)
{
    float step = 12 / std::max(1.f, hypotf(b.x - a.x, b.y - a.y));
    // Bound work even at high zoom.
    step = std::max(step, 1.f / 160);
    for (float u = 0; u < 1; u += step)
        draw->AddLine(Mix(a, b, u), Mix(a, b, std::min(1.f, u + .55f * step)), Color(tint, 190), 1.6f);
}

void Light(ImDrawList* draw, ImVec2 a, ImVec2 b, mapview::Pulse pulse)
{
    constexpr unsigned gold = 0xffc258;
    draw->AddLine(a, b, Color(gold, 42), 7);
    draw->AddLine(a, b, Color(gold, 200), 1.8f);
    auto head = Mix(a, b, pulse.front);
    float length = std::max(1.f, hypotf(a.x - b.x, a.y - b.y));
    float tail = std::max(0.f, std::min(pulse.tail, pulse.front - 18 / length));
    for (int i = 0; i < 8; ++i)
    {
        draw->AddLine(Mix(a, b, tail + (pulse.front - tail) * i / 8.f), head, Color(0xffefab, 65), 3);
    }
    for (int i = 4; i > 0; --i)
        draw->AddCircleFilled(head, 4 * i, Color(gold, 14 * i), 24);
    draw->AddCircleFilled(head, 3.2f, Color(0xfff7da), 16);
    if (pulse.receiving) draw->AddCircle(b, 13, Color(gold), 28, 2);
}
} // namespace

void GuiApp::MapTools()
{
    auto& n = sim->Net();
    bool launch = page == Launch;
    ui::BeginDisabled(launch);
    if (ui::Button(schematic ? "Карта" : "Схема"))
    {
        schematic = !schematic;
        autoCamera = false;
    }
    ui::EndDisabled();
    ui::SameLine();
    ui::SetNextItemWidth(116);
    ui::Combo("##layer", &layer, "Все связи\0Станция\0Передачи\0Скрыть\0");
    ui::SameLine();
    ui::Checkbox("Закрытые", &showClosed);
    ui::SameLine();
    if (!schematic)
    {
        ui::SetNextItemWidth(106);
        int focus = camera.focus;
        PickBody("##focus", focus);
        if (focus != camera.focus) Centre(focus);
        ui::SameLine();
        if (ui::Button("Сеть"))
        {
            camera = {};
            autoCamera = false;
        }
        ui::SameLine();
        if (ui::Button("Система"))
        {
            camera.Frame(0, 68 * AU);
            autoCamera = false;
        }
        ui::SameLine();
        if (ui::Button("-"))
        {
            camera.network = false;
            camera.span = std::min(90 * AU, camera.span * 2);
            autoCamera = false;
        }
        ui::SameLine();
        if (ui::Button("+"))
        {
            camera.network = false;
            camera.span = std::max(1., camera.span * .5);
            autoCamera = false;
        }
    }
    else
        ui::TextDisabled("Топология без масштаба");
    ui::SameLine();
    if (ui::Button("Узлы")) ui::OpenPopup("Все станции");
    if (ui::BeginPopup("Все станции"))
    {
        for (auto& s : n.Stations())
        {
            if (ui::MenuItem((std::to_string(s.id) + "   " + s.name).c_str(), nullptr, false, Eligible(s.id)))
                SelectNode(s.id);
        }
        ui::EndPopup();
    }
    ui::SameLine();
    if (ui::Button("Легенда")) ui::OpenPopup("Обозначения");
    if (ui::BeginPopup("Обозначения"))
    {
        ui::TextColored(Tint(Blue), "Голубая линия · есть связь");
        ui::TextColored(Tint(0xffc258), "Точка на линии · часть направлений закрыта");
        ui::TextColored(Tint(Red), "Красный пунктир · нет связи");
        ui::TextColored(Tint(Purple), "Сиреневый пунктир · прогноз маршрута");
        ui::TextColored(Tint(0xffc258), "Световой импульс · передача");
        ui::TextColored(Tint(Green), "Зелёная линия · история этапа на схеме");
        if (!schematic && !trueSizes)
            ui::TextDisabled("Мелкие тела увеличены. Масштаб размеров доступен в меню.");
        ui::Separator();
        ui::TextUnformatted("Число рядом с телом · сколько станций в группе");
        ui::TextUnformatted("Стрелка · направление передачи");
        ui::TextUnformatted("Ромб · ретранслятор    Круг · обычная станция");
        ui::TextUnformatted("Точка внутри · научные приборы");
        ui::TextUnformatted("Зелёный · в сети    Красный · вне сети");
        ui::EndPopup();
    }
    if (ui::GetWindowWidth() > 1090)
    {
        ui::SameLine(ui::GetWindowWidth() - 282);
        if (ui::Button("+ Станция")) Open(AddSite);
        ui::SameLine();
        if (ui::Button("Запуск объекта")) Open(Launch);
    }
}

void GuiApp::Map()
{
    const auto& n = sim->Net();
    const auto& g = n.Current();
    const auto& w = n.Environment();
    const double t = playback.Time();
    MapTools();
    bool launch = page == Launch;
    auto start=ui::GetCursorScreenPos(),area=ui::GetContentRegionAvail();
    if (area.x < 10 || area.y < 10) return;
    ui::InvisibleButton("orbit", area, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    auto& io=ui::GetIO();
    bool hover=ui::IsItemHovered();
    auto mouse = io.MousePos;
    bool click = !launch && hover && ui::IsItemDeactivated() && ui::IsMouseReleased(0) &&
                 io.MouseDragMaxDistanceSqr[0] < io.MouseDragThreshold * io.MouseDragThreshold;
    auto* draw=ui::GetWindowDrawList();
    if (page != Hidden)
    {
        if (io.DisplaySize.x < 970)
            area.y -= io.DisplaySize.y * .44f;
        else
            area.x -= page == Node || page == Globe ? 334.f : 444.f;
    }
    if (area.x < 40 || area.y < 40) return;
    draw->PushClipRect(start, {start.x + area.x, start.y + area.y}, true);
    ImVec2 mid{start.x + area.x * .5f, start.y + area.y * .5f};
    double aspect = area.x / area.y;
    Follow(aspect);
    if (!schematic && camera.network) camera = NetworkView(aspect);
    if (!schematic && ui::IsItemActive() && ui::IsMouseDragging(launch ? 1 : 0))
    {
        autoCamera = camera.network = false;
        camera.pan = camera.pan + Vec{-io.MouseDelta.x, io.MouseDelta.y} * (camera.span / area.y);
    }
    if (!schematic && hover && io.MouseWheel && !aiming)
    {
        autoCamera = camera.network = false;
        double before = camera.span;
        camera.span = std::clamp(before * std::pow(1.24, -io.MouseWheel), 1., 90 * AU);
        camera.pan = camera.pan + Vec{mouse.x - mid.x, mid.y - mouse.y} * ((before - camera.span) / area.y);
    }
    mapview::View view{mid, w.At(camera.focus, t).p + camera.pan, camera.span / area.y};
    auto project = [&](Vec p) { return view.Project(p); };
    auto inside = [&](ImVec2 p)
    { return p.x >= start.x && p.y >= start.y && p.x < start.x + area.x && p.y < start.y + area.y; };
    auto near = [&](ImVec2 p) { return hover && Distance(mouse, p, p) < 13; };
    unsigned seed=87;
    auto random=[&](){seed=1664525*seed+1013904223; return (seed>>8)/16777216.f;};
    for (int i = 0; i < 270; ++i)
        draw->AddCircleFilled({start.x + area.x * random(), start.y + area.y * random()}, .5f + random() * .65f,
                              Color(0xa6c4fa, 32 + int(random() * 94)), 5);
    if (!schematic)
    {
        auto sun = project({});
        for (auto& e : n.Events())
            if (e.source.kind == Hazard::Storm)
                for (bool plasma : {false, true})
                {
                    auto color = plasma ? Purple : 0xffb550u;
                    double rate = plasma ? 800 : C;
                    for (double born : {e.start, e.start + e.source.duration})
                    {
                        double r = (t - born) * rate / view.km;
                        if (r > 0 && r < 15000) draw->AddCircle(sun, float(r), Color(color, 160), 180, 1.5f);
                    }
                }
        if (showOrbits) Orbits(view);
        if (trails) Trails(view);
    }
    const unsigned colors[]={0xffc35c,0xb8b2af,0xf7bf76,0x50adff,0xee835f,
                             0xd4ae8d,0xe5cd8b,0x7cdacb,0x678cff};
    struct Box { float x,y,w,h; };
    ArraySequence<Box> labels;
    float labelCentre = mid.x;
    auto label = [&](ImVec2 p, float r, const std::string& text, int total = 0)
    {
        auto size=ui::CalcTextSize(text.c_str());
        float padding=r+6;
        auto badge = std::to_string(total);
        float nameWidth = size.x;
        if (total) size.x += ui::CalcTextSize(badge.c_str()).x + 18;
        ImVec2 left{p.x - padding - size.x, p.y - 8}, right{p.x + padding, p.y - 8};
        if (p.x < labelCentre && (schematic || total)) std::swap(left, right);
        for (auto pos : {right, left, ImVec2{p.x - size.x / 2, p.y - padding - size.y},
                         ImVec2{p.x - size.x / 2, p.y + padding}})
        {
            if (pos.x < start.x || pos.x + size.x >= start.x + area.x || pos.y < start.y ||
                pos.y + size.y >= start.y + area.y - 23)
                continue;
            bool overlap=false;
            for (auto& b:labels)
                if (b.x<pos.x+size.x+3 && b.x+b.w+3>pos.x && b.y<pos.y+size.y+2 && b.y+b.h+2>pos.y)
                    overlap=true;
            if (overlap) continue;
            labels.Append({pos.x,pos.y,size.x,size.y});
            if (schematic || view.km < 10000)
                draw->AddRectFilled({pos.x - 3, pos.y - 2}, {pos.x + nameWidth + 3, pos.y + size.y + 2},
                                    Color(Background, 195), 4);
            draw->AddText({pos.x + 1, pos.y + 1}, Color(Background), text.c_str());
            draw->AddText(pos,Color(Text),text.c_str());
            if (total)
            {
                draw->AddRectFilled({pos.x + nameWidth + 6, pos.y - 1}, {pos.x + size.x, pos.y + size.y + 1},
                                    Color(0x193954), 8);
                draw->AddText({pos.x + nameWidth + 12, pos.y}, Color(Blue), badge.c_str());
            }
            return;
        }
    };

    // Bodies closer than one marker share a selectable group. Stations retain their true coordinates.
    ArraySequence<ImVec2> centres, nodes;
    ArraySequence<int> group, count, markers;
    for (int i = 0; i < w.Count(); ++i)
    {
        auto p=project(w.At(i,t).p);
        int root = i;
        for (int j = 0; j < i; ++j)
            if (group.Get(j) == j && w.Exists(j, t) && Distance(p, centres.Get(j), centres.Get(j)) < 23)
            {
                root = j;
                break;
            }
        group.Append(root);
        if (!schematic && root == i && inside(p) && w.Exists(i, t)) labels.Append({p.x - 9, p.y - 9, 18, 18});
        centres.Append(p);
        count.Append(0);
    }
    for (std::size_t i = 0; i < g.GetVertexCount(); ++i)
    {
        auto& s = n.Stations().Get(i);
        auto p = project(w.Position(s.site, t));
        int marker = w.Count() + int(i);
        if (schematic)
        {
            double angle = 2 * Pi * i / g.GetVertexCount();
            p = {mid.x - float(std::cos(angle) * area.x * .34), mid.y - float(std::sin(angle) * area.y * .35)};
            if (g.GetVertexCount() == 1) p = mid;
        }
        else
        {
            int root = group.Get(s.site.body);
            auto q = centres.Get(root);
            if (Distance(p, q, q) < 23)
            {
                ++count.Get(root);
                marker = root;
                p = q;
            }
        }
        if (marker >= w.Count() && inside(p)) labels.Append({p.x - 10, p.y - 10, 20, 20});
        markers.Append(marker);
        nodes.Append(p);
    }
    // Put group names on the outside of a cluster, away from the links.
    if (!schematic && nodes.GetLength())
    {
        double x = 0;
        for (auto p : nodes)
            x += p.x;
        labelCentre = float(x / nodes.GetLength());
    }
    ChannelHits hit;
    DrawLinks(nodes, centres, markers, view, hover, hit);
    auto& [hitFrom, hitTo, live, candidates] = hit;
    int hitBody = -1, hitNode = 0;
    if (!schematic)
        for (int i = 0; i < w.Count(); ++i)
        {
            auto p = centres.Get(i);
            if (group.Get(i) != i || !inside(p) || !w.Exists(i, t)) continue;
            int total = count.Get(i);
            if (i >= Natural && total == 1) continue;
            float r = std::clamp(float(w.Radius(i) / view.km),
                                 trueSizes ? .75f
                                 : total   ? 9.f
                                 : i == 0  ? 14.f
                                 : i <= 8  ? 6.f
                                           : 3.f,
                                 2000.f);
            auto color = i <= 8 ? colors[i] : w.IsAsteroid(i) ? 0xe4b786u : 0xb4c0d2u;
            if (hover && Distance(mouse, p, p) < std::max(r, 14.f)) hitBody = i;
            for (int k = trueSizes ? 0 : 4; k > 0; --k)
                draw->AddCircleFilled(p, r + k * (i ? 2.5f : 5.f), Color(color, i ? 12 : 18), 40);
            draw->AddCircleFilled(p, r, Color(color), w.IsAsteroid(i) ? 6 : 56);
            if (i == 6) draw->AddEllipse(p, {r * 1.75f, r * .52f}, Color(color), -.3f);
            if (i) draw->AddCircleFilled({p.x + .25f * r, p.y + .15f * r}, r * .72f, Color(0x142235, 74), 40);
            if (total)
            {
                bool lit = false;
                for (auto& s : n.Stations())
                    if (group.Get(s.site.body) == i &&
                        (tool != Tool::Select ? Eligible(s.id) : highlight && s.id == selected))
                        lit = true;
                draw->AddCircle(p, r + 5, Color(lit ? Green : Blue), 40, lit ? 3 : 1.6f);
            }
            if (i <= 8 || total || camera.focus || near(p)) label(p, std::max(9.f, r + 4), w.Name(i), total);
        }
    for (std::size_t i = 0; i < nodes.GetLength(); ++i)
    {
        auto p = nodes.Get(i);
        auto& s = n.Stations().Get(i);
        int marker = markers.Get(i);
        // A single station on a resolved spacecraft gets its equipment symbol.
        if (!inside(p) || marker < Natural || (marker < w.Count() && count.Get(marker) > 1)) continue;
        if (near(p)) hitNode = s.id;
        unsigned color = g.IsVertexActive(s.id) ? Green : Red;
        draw->AddCircleFilled(p, 9, Color(Background), 24);
        if (s.settings.relay)
            draw->AddQuad({p.x - 10, p.y}, {p.x, p.y - 10}, {p.x + 10, p.y}, {p.x, p.y + 10}, Color(color), 2);
        else
            draw->AddCircle(p, 8, Color(color), 24, 2);
        if (s.settings.science) draw->AddCircleFilled(p, 3, Color(color), 16);
        if (tool != Tool::Select ? Eligible(s.id) : highlight && selected == s.id)
            draw->AddCircle(p, 13, Color(Text), 28, 2);
        label(p, 11, std::to_string(s.id) + "  " + s.name);
    }
    if (launch)
        Aim(view, hover);
    else if (hitNode)
    {
        auto& s = n.Get(hitNode);
        ui::SetTooltip("%s\n%s · %zu файлов", s.name.c_str(),
                       s.settings.science ? "Снимок и телеметрия" : "Терминал", s.files.GetLength());
        if (click) SelectNode(hitNode);
    }
    else if (hitBody >= 0)
    {
        ui::BeginTooltip();
        ui::Text("%s   /   Станций %d", w.Name(hitBody).c_str(), count.Get(hitBody));
        for (std::size_t i = 0; i < markers.GetLength(); ++i)
            if (markers.Get(i) == hitBody)
            {
                auto& station = n.Stations().Get(i);
                ui::TextColored(Tint(g.IsVertexActive(station.id) ? Green : Red), "%d   %s", station.id,
                                station.name.c_str());
            }
        ui::EndTooltip();
        if (click)
        {
            SelectBody(hitBody);
            for (int i = 0; i < w.Count(); ++i)
                if (group.Get(i) == hitBody && w.Exists(i, t)) nearby.Append(i);
        }
    }
    else if (hitFrom && tool == Tool::Select)
    {
        ui::BeginTooltip();
        int available = 0, total = 0;
        for (auto [a, b] : candidates)
            for (auto from : {a, b})
            {
                int to = from == a ? b : a;
                if (!g.ContainsArc(from, to)) continue;
                auto& d = n.Describe(from, to);
                available += d.active;
                if (++total > 8) continue;
                mapview::Direction state;
                state.Read(d);
                std::string reason = state.blocker < 0 ? state.reason : "перекрывает " + w.Name(state.blocker);
                ui::TextColored(Tint(d.active ? Green : Muted), "%d > %d    %s    %.3g с", from, to,
                                reason.c_str(), d.delay);
            }
        ui::Separator();
        ui::Text("Открыто %d из %d   ·   Нажмите для выбора", available, total);
        ui::EndTooltip();
        if (click && candidates.GetLength() > 1)
        {
            hits = std::move(candidates);
            ui::OpenPopup("Выбор канала");
        }
        else if (click)
        {
            selected = hitFrom;
            peer = hitTo;
            Open(Link);
        }
    }
    else if (click)
    {
        Open(Hidden);
        highlight = false;
    }
    if (ui::BeginPopup("Выбор канала"))
    {
        for (auto [a, b] : hits)
        {
            if (!g.ContainsVertex(a) || !g.ContainsVertex(b)) continue;
            ui::PushID(a);
            ui::PushID(b);
            if (ui::MenuItem((std::to_string(a) + "  " + n.Get(a).name + "  /  " + std::to_string(b) + "  " +
                              n.Get(b).name)
                                 .c_str()))
            {
                selected = a;
                peer = b;
                Open(Link);
            }
            ui::PopID();
            ui::PopID();
        }
        ui::EndPopup();
    }
    if (area.y > 240)
    {
        char text[100];
        snprintf(text, sizeof(text), "Станций  %zu     /     Направлений открыто  %d из %zu",
                 n.Stations().GetLength(), live, g.GetArcCount());
        draw->AddRectFilled({start.x + 2, start.y + 2}, {start.x + ui::CalcTextSize(text).x + 12, start.y + 24},
                            Color(Background, 180), 4);
        draw->AddText({start.x + 6, start.y + 6}, Color(Muted), text);
        if (mission && layer != 3)
        {
            auto& r = sim->Transport().Lookup(mission);
            if (!r.expired && !std::isfinite(r.confirmed) && t < r.request.expires && r.plan.hops.GetLength())
                draw->AddText({start.x + 6, start.y + 27}, Color(Purple), "– – –   Прогноз маршрута");
        }
    }
    if (!schematic)
    {
        char units[80];
        double km = 100 * view.km;
        snprintf(units, sizeof(units),
                 km > 1e6    ? "%.3g а.е."
                 : km >= 100 ? "%.0f км"
                             : "%.3g км",
                 km > 1e6 ? km / AU : km);
        float y = start.y + area.y - 12;
        draw->AddLine({start.x + 5, y}, {start.x + 105, y}, Color(Muted), 2);
        draw->AddText({start.x + 5, y - 20}, Color(Muted), units);
    }
    if (!notice.empty() && ui::GetTime() < noticeUntil)
    {
        float width = std::min(area.x - 26, ui::CalcTextSize(notice.c_str()).x + 2);
        float height = ui::CalcTextSize(notice.c_str(), nullptr, false, width).y;
        ImVec2 pos{mid.x - width / 2, start.y + area.y - height - 46};
        draw->AddRectFilled({pos.x - 9, pos.y - 6}, {pos.x + width + 9, pos.y + height + 6},
                            Color(0x18263e, 245), 5);
        draw->AddText(nullptr, 0, pos, Color(0xffc258), notice.c_str(), nullptr, width);
    }
    draw->PopClipRect();
}

void GuiApp::DrawLinks(const ArraySequence<ImVec2>& nodes, const ArraySequence<ImVec2>& centres,
                       const ArraySequence<int>& markers, const mapview::View& view, bool hover,
                       ChannelHits& hit)
{
    const auto& n = sim->Net();
    const auto& g = n.Current();
    const auto t = playback.Time();
    auto* draw = ui::GetWindowDrawList();
    auto mouse = ui::GetMousePos();
    float closest = 7;
    // Group only the drawing. Routing and visibility still use individual directed arcs.
    struct Segment
    {
        std::pair<int, int> key;
        const mapview::Pair* pair;
    };
    ArraySequence<Segment> segments;
    for (auto& pair : mapLinks.Visible(g, true))
    {
        int a = g.GetVertexKey(pair.a), b = g.GetVertexKey(pair.b);
        hit.live += pair.forward + pair.back;
        if (layer >= 2 || (layer == 1 && a != selected && b != selected)) continue;
        int u = markers.Get(pair.a), v = markers.Get(pair.b);
        if (u != v) segments.Append({{std::min(u, v), std::max(u, v)}, &pair});
    }
    if (segments.GetLength() > 1)
        std::sort(segments.begin(), segments.end(), [](auto& a, auto& b) { return a.key < b.key; });
    for (std::size_t first = 0, last; first < segments.GetLength(); first = last)
    {
        auto& segment = segments.Get(first);
        int active = 0, total = 0;
        const mapview::Pair* selectedPair = nullptr;
        for (last = first; last < segments.GetLength() && segments.Get(last).key == segment.key; ++last)
        {
            const auto* link = segments.Get(last).pair;
            int a = g.GetVertexKey(link->a), b = g.GetVertexKey(link->b);
            if (page == Link && ((a == selected && b == peer) || (b == selected && a == peer)))
                selectedPair = link;
            active += link->forward + link->back;
            total += 1 + link->reciprocal;
        }
        if (!active && !showClosed && !selectedPair) continue;
        auto& link = selectedPair ? *selectedPair : *segment.pair;
        auto p = nodes.Get(link.a), q = nodes.Get(link.b);
        float length = Distance(p, q, q);
        if (length < 16) continue;
        auto line = [&](ImVec2 x, ImVec2 y, bool open, bool arrow)
        {
            ImVec2 u{(y.x - x.x) / length, (y.y - x.y) / length};
            if (selectedPair)
            {
                x.x -= 4 * u.y;
                x.y += 4 * u.x;
                y.x -= 4 * u.y;
                y.y += 4 * u.x;
            }
            if (open)
                draw->AddLine(x, y, Color(Blue, 220), selectedPair ? 2.2f : 1.4f);
            else
                Dashes(draw, x, y, Red);
            if (arrow) Arrow(draw, x, y, open ? Text : Red);
        };
        if (selectedPair)
        {
            int a = g.GetVertexKey(link.a), b = g.GetVertexKey(link.b);
            auto direction = [&](ImVec2 x, ImVec2 y, int from, int to)
            {
                mapview::Direction d;
                d.Read(n.Describe(from, to));
                if (!d.created) return;
                line(x, y, d.active, true);
                if (!schematic && d.blocker >= 0)
                    draw->AddCircle(centres.Get(d.blocker), 18, Color(Red), 36, 2);
            };
            direction(p, q, a, b);
            direction(q, p, b, a);
        }
        else
        {
            bool single = last == first + 1;
            bool oneWay = single && (active == 1 || total == 1);
            if (oneWay && link.back) std::swap(p, q);
            line(p, q, active > 0, oneWay);
            if (active && active < total)
            {
                auto pos = Mix(p, q, .5f);
                draw->AddCircleFilled(pos, 5, Color(Background));
                draw->AddCircleFilled(pos, 3, Color(0xffc258));
            }
        }
        float distance = Distance(mouse, p, q);
        if (!hover || distance >= closest) continue;
        closest = distance;
        hit.from = g.GetVertexKey(link.a);
        hit.to = g.GetVertexKey(link.b);
        hit.pairs.Clear();
        for (std::size_t i = first; i < last; ++i)
        {
            auto& pair = *segments.Get(i).pair;
            if (selectedPair && selectedPair != &pair) continue;
            hit.pairs.Append({g.GetVertexKey(pair.a), g.GetVertexKey(pair.b)});
        }
    }
    auto location = [&](int id) { return nodes.Get(*g.FindVertexIndex(id)); };
    if (mission && layer != 3)
    {
        auto& r = sim->Transport().Lookup(mission);
        auto path = [&](const Plan& plan, unsigned color)
        {
            for (auto& h : plan.hops)
                if (g.ContainsVertex(h.from) && g.ContainsVertex(h.to))
                    Dashes(draw, location(h.from), location(h.to), color);
        };
        if (!std::isfinite(r.confirmed) && !r.expired && t < r.request.expires)
        {
            if (ui::GetTime() < noticeUntil) path(r.interrupted, Red);
            path(r.plan, Purple);
        }
        // Completed hops belong on the topology. A moving map would put them at the wrong positions.
        if (schematic && page == Tasks && historyStage < int(std::size(stages)))
            for (auto& a : sim->History())
                if (a.job.request.id == mission && a.job.kind == stages[historyStage] && !a.broken &&
                    g.ContainsVertex(a.actor) && g.ContainsVertex(a.hop.to))
                {
                    auto from = location(a.actor), to = location(a.hop.to);
                    draw->AddLine(from, to, Color(Green, 225), 2.6f);
                    Arrow(draw, from, to, Green);
                }
    }
    if (auto& a = sim->Active(); a && layer != 3)
        if (auto pulse = mapview::Signal(*a, t))
        {
            const auto& h = a->hop;
            auto endpoint = [&](Address id, double time)
            {
                if (schematic) return location(id);
                return view.Project(n.Environment().Position(n.Get(id).site, time));
            };
            Light(draw, endpoint(h.from, h.tx.begin), endpoint(h.to, h.rx.begin), *pulse);
        }
}
