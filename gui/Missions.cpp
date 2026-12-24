#include "GuiApp.hpp"
#include "../network/Science.hpp"
#include <sstream>

using namespace solar;
using namespace Theme;
namespace ui = ImGui;

static std::string Path(const Plan& plan)
{
    if (!plan.hops.GetLength()) return {};
    std::string path = std::to_string(plan.hops.Get(0).from);
    for (auto& h : plan.hops)
        path += " > " + std::to_string(h.to);
    return path;
}

void GuiApp::Watch(Id task)
{
    if (mission != task)
    {
        if (autoCamera) TrackCamera(false);
        autoSpeed = false;
        historyStage = 0;
        notice.clear();
        lastFailure = -1;
    }
    mission = task;
    Open(Tasks);
}

void GuiApp::StartWatch(Id id)
{
    Watch(id);
    autoSpeed = observe && followTime;
    if (observe && followView) TrackCamera(true);
}

void GuiApp::TrackCamera(bool enabled)
{
    if (enabled)
    {
        returnView = camera;
        returnScheme = schematic;
        schematic = false;
        autoFrom = autoTo = 0;
    }
    else
    {
        camera = returnView;
        schematic = returnScheme;
    }
    transition = 0;
    autoCamera = enabled;
}

double GuiApp::PlaybackRate() const
{
    if (!autoSpeed || !mission) return speed;
    if (autoCamera && transition > 0) return 0;
    const auto& a = sim->Active();
    if (!a && lastFailure == sim->Now() && noticeUntil - ui::GetTime() > 2) return 0;
    if (!a || a->job.request.id != mission) return 2000;
    if (a->job.Local()) return (a->finish - a->start) / 2;
    if (playback.Time() >= a->hop.rx.end) return 1;
    if (a->broken) return std::max(1., a->finish - a->start);

    // Real seconds per hop, independent of the distance and the manual speed.
    double seconds = 2.5;
    if (a->job.kind == Kind::Command) seconds = 6;
    if (a->job.kind == Kind::Block) seconds = a->job.index == 0 ? 5 : 1.5;
    return std::clamp((a->hop.rx.end - a->hop.tx.begin) / seconds, .000001, 1000000.);
}

void GuiApp::MoveCamera(const mapview::Camera& target, double aspect, bool begin)
{
    if (begin)
    {
        previousView = camera;
        transition = 1;
    }
    camera = target;
    if (transition <= 0) return;

    const auto& w = sim->Net().Environment();
    const double t = playback.Time();
    auto start = w.At(previousView.focus, t).p + previousView.pan;
    auto end = w.At(target.focus, t).p + target.pan;
    Vec delta = end - start;
    double distance = std::hypot(delta.x / aspect, delta.y);
    double a = previousView.span, b = target.span;

    // Hyperbolic pan/zoom: zoom out between distant close-ups, zoom in place for a shared centre.
    double arc = std::acosh(1 + ((a - b) * (a - b) + 4 * distance * distance) / (2 * a * b));
    double seconds = std::min(6., .9 + .25 * arc);
    transition = arc < .01 ? 0 : std::max(0., transition - std::min(.05f, ui::GetIO().DeltaTime) / seconds);
    if (transition == 0) return;

    double u = 1 - transition;
    u = u * u * (3 - 2 * u);
    double left = std::sinh((1 - u) * arc) / a, right = std::sinh(u * arc) / b;
    camera.Frame(target.focus, std::sinh(arc) / (left + right));
    camera.pan = target.pan - delta * (left / (left + right));
}

void GuiApp::Follow(double aspect)
{
    if (!mission) return;
    const auto& result = sim->Transport().Lookup(mission);
    auto& r = result.request;
    auto t = playback.Time();
    if (result.expired || t >= r.expires || std::isfinite(result.confirmed) ||
        (r.client == r.worker && std::isfinite(result.delivered)))
    {
        if (autoCamera && !returnScheme && (autoFrom || transition > 0))
        {
            MoveCamera(returnView.network ? NetworkView(aspect) : returnView, aspect, autoFrom != 0);
            autoFrom = autoTo = 0;
            if (transition > 0) return;
        }
        if (autoCamera) TrackCamera(false);
        autoSpeed = false;
        return;
    }
    auto& a = sim->Active();
    auto& history = sim->History();
    if (history.GetLength())
    {
        const auto& last = history.Get(history.GetLength() - 1);
        if (last.broken && last.job.request.id == mission && last.finish > lastFailure)
        {
            lastFailure = last.finish;
            notice = "Срыв  " + Path(result.interrupted) + "   " + last.reason;
            noticeUntil = ui::GetTime() + 3;
        }
    }
    if (!a || a->job.request.id != mission || a->job.Local())
    {
        // A manual step can finish a hop while the camera is still moving.
        if (transition > 0) autoTo = 0;
        transition = 0;
        return;
    }
    auto& h = a->hop;
    if (a->job.failedNext && a->start > lastFailure)
    {
        lastFailure = a->start;
        notice = (a->job.failedNext == h.to ? "Повтор  " : "Обход  ") + Path(result.retry);
        noticeUntil = ui::GetTime() + 4;
    }
    if (!autoCamera || schematic) return;

    auto& n = sim->Net();
    auto& w = n.Environment();
    // After one full block, hold the end-to-end view instead of jumping on every packet.
    bool series = a->job.kind == Kind::Block && a->job.index > 0 && n.Current().ContainsVertex(r.worker) &&
                  n.Current().ContainsVertex(r.client);
    int startId = series ? r.worker : h.from, endId = series ? r.client : h.to;
    auto from = n.Get(startId).site, to = n.Get(endId).site;
    auto p = w.Position(from, t), q = w.Position(to, t);
    bool samePair = (autoFrom == startId && autoTo == endId) || (autoFrom == endId && autoTo == startId);
    autoFrom = startId;
    autoTo = endId;
    Vec delta = p - q;
    mapview::Camera target;
    target.Frame(from.body, 1.65 * std::max(std::abs(delta.x) / aspect, std::abs(delta.y)));
    target.pan = (p + q) * .5 - w.At(from.body, t).p;
    MoveCamera(target, aspect, !samePair);
}

static void Route(const char* label, const Plan& plan, unsigned color)
{
    if (!plan.hops.GetLength()) return;
    auto path = Path(plan);
    ui::TextColored(Tint(color), "%s   %s", label, path.c_str());
}

static void Frame(const Attempt& a)
{
    auto& h = a.hop;
    if (a.job.Local())
    {
        ui::Text("№%d   %s   %.2f с", a.actor, KindName(a.job.kind), a.finish - a.start);
        return;
    }
    ui::Text("%s   %d > %d   %zu / %zu Б", KindName(a.job.kind), h.from, h.to, a.received, h.frameBytes);
    ui::TextDisabled("TX %.4f–%.4f", h.tx.begin, h.tx.end);
    ui::TextDisabled("RX %.4f–%.4f", h.rx.begin, h.rx.end);
    ui::TextDisabled("Излучено %zu Б    Принято %zu Б", a.emitted, a.received);
    if (a.job.kind == Kind::Block) ui::TextDisabled("Блок %zu", a.job.index + 1);
}

static void PreviewFile(const File& file, Kind kind)
{
    ui::TextWrapped("%s   /   %zu Б", file.name.c_str(), file.bytes.size());
    if (kind == Kind::Camera || CameraImage(file.bytes))
    {
        if (kind == Kind::Camera) Note("Снимок синтезирован моделью камеры");
        if (auto texture = CameraTexture(&file))
            ui::Image(texture, {288, 216});
        else
            Note("Предпросмотр PPM недоступен.");
    }
    if (kind == Kind::Telemetry)
    {
        std::istringstream stream(file.bytes);
        std::string header, data, k, v;
        std::getline(stream, header);
        std::getline(stream, data);
        std::istringstream names(header), values(data);
        while (std::getline(names, k, ',') && std::getline(values, v, ','))
            ui::Text("%s    %s", k.c_str(), v.c_str());
    }
    if (ui::TreeNode("SHA-256"))
    {
        ui::TextWrapped("%s", file.hash.c_str());
        ui::TreePop();
    }
}

void GuiApp::Missions()
{
    auto& protocol = sim->Transport();
    auto& net = sim->Net();
    Heading("Миссии");
    if (ui::Button("Новый запрос")) Open(Order);
    ui::SameLine();
    if (ui::Button("Отправить файл")) Open(Files);
    if (!protocol.results.GetLength())
    {
        Note("Выберите инициатора на карте и запросите данные.");
        return;
    }
    auto label = [](const Result& result)
    {
        const auto& r = result.request;
        return "№" + std::to_string(r.id) + "   " + (result.direct ? "Отправка" : KindName(r.science)) + "   " +
               std::to_string(result.direct ? r.worker : r.client) + " > " +
               std::to_string(result.direct ? r.client : r.worker);
    };
    if (!mission) mission = protocol.results.Get(protocol.results.GetLength() - 1).request.id;
    if (ui::BeginCombo("Миссия", label(protocol.Lookup(mission)).c_str()))
    {
        for (auto i = protocol.results.GetLength(); i > 0; --i)
        {
            auto& item = protocol.results.Get(i - 1);
            if (ui::Selectable(label(item).c_str(), mission == item.request.id)) Watch(item.request.id);
        }
        ui::EndCombo();
    }
    const auto& result = protocol.Lookup(mission);
    auto& r = result.request;
    bool local = r.client == r.worker, done = std::isfinite(result.delivered),
         ack = std::isfinite(result.confirmed);
    bool expired = playback.Time() >= r.expires || result.expired;
    ui::BeginDisabled(expired || ack || (local && done));
    bool track = autoCamera;
    if (ui::Checkbox("Камера", &track)) TrackCamera(track);
    ui::SameLine();
    ui::Checkbox("Автотемп", &autoSpeed);
    ui::SameLine();
    ui::Checkbox("Пауза перед передачей", &pauseOnSend);
    ui::EndDisabled();
    ui::Separator();
    auto& active = sim->Active();
    bool current = active && active->job.request.id == mission;
    bool prepared = std::isfinite(result.executed);
    if (!local && !result.direct)
        ui::TextColored(Tint(prepared ? Green : Text), "Команда   %d > %d    %s", r.client, r.worker,
                        prepared || (current && active->job.Local()) ? "получена"
                        : current                                    ? "в пути"
                                                                     : "ожидание");
    if (prepared)
        ui::TextColored(Tint(Green), "%s   /   готово в %.2f с", KindName(r.science), result.executed);
    if (!local)
    {
        ui::Text("Результат   %d > %d", r.worker, r.client);
        if (schematic && layer != 3)
        {
            ui::SetNextItemWidth(155);
            ui::Combo("История на схеме", &historyStage, "Блоки файла\0Команда\0Описание файла\0ACK\0Скрыть\0");
        }
    }
    if (done)
    {
        ui::TextColored(Tint(Green), "%s   /   %.2f с",
                        local ? "Готово локально" : "Доставлено · SHA-256 проверен", result.delivered);
        if (!local)
        {
            if (ack)
                ui::TextColored(Tint(Green), "ACK получен в %.2f с", result.confirmed);
            else
                Note(expired ? "Хранение завершено без ACK." : "Ожидание подтверждения ACK.");
        }
        if (result.delivered > r.deadline) Note("Доставлено с опозданием.");
        auto* file = net.Current().ContainsVertex(r.client) ? net.Get(r.client).Find(result.version) : nullptr;
        if (file)
        {
            PreviewFile(*file, r.science);
            if (ui::Button("Сохранить файл")) Save(r.client, result.version);
        }
        else
            Note("Файл получателя больше недоступен.");
    }
    else if (expired)
        Note("Срок хранения истёк.");
    else
    {
        if (playback.Time() > r.deadline) Note("Срок доставки пропущен.");
        if (net.Current().ContainsVertex(r.client))
            for (auto& a : net.Get(r.client).inbox)
                if (a.request.id == mission && a.bytes.size())
                {
                    ui::Text("Собрано %zu / %zu Б   ·   %zu блоков", a.accepted, a.bytes.size(), a.count);
                    ui::ProgressBar(float(a.accepted) / a.bytes.size(), {-1, 8}, "");
                }
        if (!current)
        {
            double wake = INFINITY;
            for (auto& s : net.Stations())
                for (auto& job : s.queue)
                    if (job.request.id == mission) wake = std::min(wake, job.wake);
            if (std::isfinite(wake) && wake > playback.Time())
                ui::Text("Следующая попытка через %.1f с", wake - playback.Time());
            else
                Note("Ожидание операции или окна связи.");
        }
    }
    if (current)
    {
        auto& a = *active;
        ui::Separator();
        if (a.job.Local())
            ui::Text("Станция №%d · %s", a.actor, KindName(a.job.kind));
        else
        {
            ui::TextColored(Tint(0xffc258), "%s   %d > %d    /    %s", KindName(a.job.kind), a.actor, a.hop.to,
                            net.GetMode(a.hop.mode).name.c_str());
            if (a.broken) Note(a.reason.c_str());
        }
        ui::ProgressBar(float((playback.Time() - a.start) / (a.finish - a.start)), {-1, 8}, "");
    }
    if (!ack && !expired && !(done && local) && (!current || !active->job.Local()))
        Route("Прогноз", result.plan, Purple);
    if (!result.failure.empty())
    {
        ui::Separator();
        Note(result.failure.c_str());
        Route("Срыв", result.interrupted, Red);
        bool changed = result.retry.hops.GetLength() && result.interrupted.hops.GetLength() &&
                       result.retry.hops.Get(0).to != result.interrupted.hops.Get(0).to;
        Route(changed ? "Обход" : "Повтор", result.retry, Purple);
    }
    ui::Separator();
    if (!ui::CollapsingHeader("Технические подробности")) return;
    if (!result.reason.empty()) Note(result.reason.c_str());
    if (current)
    {
        Frame(*active);
        if (!active->job.Local())
            for (bool tx : {true, false})
            {
                auto interval = tx ? active->hop.tx : active->hop.rx;
                ui::TextDisabled("%s", tx ? "TX" : "RX");
                ui::SameLine();
                ui::ProgressBar(
                    float(std::clamp((playback.Time() - interval.begin) / (interval.end - interval.begin), 0.,
                                     1.)),
                    {-1, 6}, "");
            }
    }
    Overline("ИСТОРИЯ · ПОСЛЕДНИЕ 128 ОПЕРАЦИЙ СЕТИ");
    for (auto& a : sim->History())
        if (a.job.request.id == mission)
        {
            Frame(a);
            if (a.broken)
                ui::TextColored(Tint(Red), "%s", a.reason.c_str());
            else if (!a.job.Local())
                ui::TextColored(Tint(Green), "CRC-32C проверена");
        }
}
