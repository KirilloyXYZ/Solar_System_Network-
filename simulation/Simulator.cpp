#include "Simulator.hpp"
#include "StationController.hpp"
#include <cstdio>

namespace solar
{
Simulator::Simulator(const Config& config, bool demo) : executor(config.errors), net(config.startDay)
{
    SetPolicy(config.policy);
    for (unsigned i = 0; i < generators.size(); ++i)
    {
        generators[i].seed(config.environment + i * 2654435761u);
        net.sources[i].perDay *= config.rate;
    }
    RatesChanged();
    if (!demo) return;
    auto earth = net.Add("Земля · Центр", {3, 165});
    net.Add("Марс · Арес", {4, 10});
    if (config.relay)
    {
        for (int body : {3, 4})
        {
            int ship = body == 3 ? net.AddOrbiter("Орбита Земли", {3, 42164, 155})
                                 : net.AddOrbiter("Орбита Марса", {4, 20428, 25});
            auto& station = net.MutableStation(net.Add(body == 3 ? "Релей-1" : "Релей-2", {ship}));
            station.settings.science = false;
        }
    }
    for (auto& station : net.stations)
    {
        station.state.charge = station.settings.capacity = 1e6 * config.battery;
        station.settings.reportTo = earth;
    }
    net.sources[1].target = 2;
    net.sources[2].target = earth;
    net.sources[3].target = 2;
    net.Current();
    Log("Сеть готова");
}

void Simulator::Log(std::string text, EventType type, Address from, Address to, Id task)
{
    if (log.GetLength() >= 180) log.RemoveAt(0);
    log.Append({now, std::move(text), type, from, to, task});
}

void Simulator::Schedule(int k)
{
    auto rate = net.sources.at(k).perDay;
    nextEvent[k] = net.automatic && rate > 0
                       ? now + std::exponential_distribution<double>(rate / Day)(generators[k])
                       : INFINITY;
}

void Simulator::RatesChanged()
{
    for (int k = 0; k < 4; ++k)
        Schedule(k);
    net.WakeJobs();
}

static bool ValidSource(const Network& n, const Source& source)
{
    return unsigned(source.kind) <= unsigned(Hazard::Power) && source.band >= -1 &&
           source.band < n.ModeCount() && source.target >= 0 && source.perDay >= 0 && source.duration > 0 &&
           source.strength >= 0 && source.radius >= 0 &&
           std::isfinite(source.perDay + source.duration + source.strength + source.radius);
}

void Simulator::ConfigureSource(int id, Source source)
{
    if (source.kind != net.sources.at(id).kind || !ValidSource(net, source))
        throw std::invalid_argument("Параметры источника");
    bool rateChanged = net.sources.at(id).perDay != source.perDay;
    net.sources.at(id) = source;
    if (rateChanged) Schedule(id);
    net.WakeJobs();
}

void Simulator::SetPolicy(Policy next)
{
    StrategyById(next.strategy);
    if (!std::isfinite(next.alpha) || next.alpha < 0 || next.maxSearches < 0)
        throw std::invalid_argument("Параметры планирования");
    policy = std::move(next);
    net.WakeJobs();
}

void Simulator::Trigger(Source source)
{
    if (!ValidSource(net, source)) throw std::invalid_argument("Параметры воздействия");
    Observe();
    net.AddEpisode({episode++, source, now});
    static const char* names[] = {"Солнечная буря", "Радиопомеха", "Отказ терминала", "Сбой питания"};
    char seconds[32];
    std::snprintf(seconds, sizeof(seconds), "%.6g", source.duration);
    std::string band;
    if (source.kind == Hazard::Noise && source.band >= 0) band = " · " + net.GetMode(source.band).name;
    Log(std::string(names[int(source.kind)]) + " · " + (source.target ? Label(source.target) : "вся сеть") +
            band + " · " + seconds + " с",
        EventType::Warning, source.target);
    Observe();
}

Id Simulator::Submit(Request request)
{
    if (!request.expires) request.expires = now + 2 * Day;
    auto id = protocol.Submit(net, request, now);
    Log("Задание №" + std::to_string(id) + " · " + KindName(request.science), EventType::Info, request.client,
        request.worker, id);
    return id;
}

Id Simulator::SendFile(Address from, Address to, Id file, double lifetime, int priority, double deadline)
{
    if (!net.Get(from).Find(file) || from == to) throw std::invalid_argument("Проверьте файл и адресата");
    Request request;
    request.worker = from;
    request.client = to;
    request.science = Kind::Fetch;
    request.file = file;
    request.priority = priority;
    request.expires = now + lifetime;
    request.deadline = deadline;
    auto id = protocol.Submit(net, request, now, true);
    Log("Передача файла №" + std::to_string(id) + " · " + Label(from) + " > " + Label(to), EventType::Info,
        from, to, id);
    return id;
}

void Simulator::Automatic()
{
    constexpr double observationInterval = 120;
    const bool sample = now >= nextCheck;
    for (auto& station : net.stations)
    {
        const auto& config = station.settings;
        auto& state = station.state;
        const bool periodic = config.every > 0 && now >= state.next;
        if (periodic)
        {
            // Keep the original cadence. A missed period while offline is skipped.
            state.next += config.every;
            if (state.next <= now) state.next = std::nextafter(now, INFINITY);
        }
        if (!periodic && !(sample && (config.threshold > 0 || config.observe))) continue;
        if (!config.science || !net.graph.ContainsVertex(config.reportTo) || !net.Online(station.id, now))
            continue;
        auto submit = [&](Kind kind)
        {
            Request request;
            request.client = config.reportTo;
            request.worker = station.id;
            request.science = kind;
            request.expires = now + Day;
            auto id = protocol.Submit(net, request, now, true);
            Log(station.name + " · автономное задание №" + std::to_string(id), EventType::Info, station.id,
                config.reportTo, id);
        };
        bool telemetry = periodic;
        if (sample)
        {
            bool low = config.threshold > 0 && state.charge <= config.capacity * config.threshold;
            telemetry |= low && !state.low;
            state.low = low;
            bool visible = false;
            const auto& world = net.Environment();
            if (config.observe && config.watch != station.site.body && world.Exists(config.watch, now))
            {
                auto from = world.Position(station.site, now), centre = world.At(config.watch, now).p;
                auto surface = centre + (from - centre).Unit() * (world.Radius(config.watch) + .01);
                visible = world.Clear(from, surface, now, station.site.body, config.watch);
            }
            if (visible && !state.visible) submit(Kind::Camera);
            state.visible = visible;
        }
        if (telemetry) submit(Kind::Telemetry);
    }
    if (sample) nextCheck = now + observationInterval;
}

bool Simulator::ApplyDecision(Station& station, Job& job, StationAction& action)
{
    auto& result = protocol.Lookup(job.request.id);
    if (job.Local())
    {
        station.last = {};
        station.decision = KindName(job.kind);
        result.plan = {};
        result.reason.clear();
        return true;
    }

    bool sameFailure = station.last.selected < 0 && station.decision == action.choice.reason;
    station.last = std::move(action.choice);
    const auto& choice = station.last;
    station.decision = choice.reason;
    result.reason = choice.reason;
    job.wake = action.wake;
    if (choice.truncated) { ++protocol.metrics.limited; }
    if (choice.selected >= 0)
    {
        result.plan = choice.alternatives.Get(choice.selected);
        return job.wake <= now;
    }

    result.plan = {};
    if (choice.status == PlanningStatus::NoRoute) { ++protocol.metrics.unreachable; }
    ++protocol.metrics.refused;
    if (!sameFailure)
    {
        Log(station.name + " · " + station.decision, EventType::Warning, station.id,
            job.destination, job.request.id);
    }
    return false;
}

bool Simulator::Start(Station& station)
{
    auto& queue = station.queue;
    if (!queue.GetLength()) return false;
    PlanningContext context(net);
    if (!net.Online(station.id, now))
    {
        StationController::WaitOffline(station, context, now);
        return false;
    }
    for (std::size_t pass = 0; pass < queue.GetLength(); ++pass)
    {
        auto action = StationController::Select(station, context, now, policy);
        if (!action) return false;
        auto& job = queue.Get(action->index);
        if (!ApplyDecision(station, job, *action)) { continue; }

        Attempt attempt;
        attempt.actor = station.id;
        attempt.start = now;
        attempt.hop = action->hop;
        std::string reason;
        if (!executor.Prepare(net, station, job, now, attempt, reason))
        {
            job.wake = StationController::RetryAt(context, now);
            station.decision = reason;
            ++protocol.metrics.refused;
            Log(station.name + " · " + reason, EventType::Warning, station.id, job.destination, job.request.id);
            continue;
        }
        if (attempt.finish > job.request.expires)
        {
            job.wake = job.request.expires;
            continue;
        }
        auto& receiver = net.MutableStation(attempt.reservedFor);
        attempt.job = std::move(job);
        queue.RemoveAt(action->index);
        executor.Start(station, receiver, std::move(attempt));
        bool retry = protocol.OnStarted(station, Active()->job, now);
        LogStart(station, *Active(), retry);
        return true;
    }
    return false;
}

void Simulator::Finish()
{
    auto& station = net.MutableStation(Active()->actor);
    Attempt attempt = executor.Finish(station, net.MutableStation(Active()->reservedFor));
    auto& job = attempt.job;
    const auto& result = protocol.Lookup(job.request.id);
    bool delivered = std::isfinite(result.delivered);
    if (!attempt.broken && job.Local())
    {
        protocol.Execute(net, station, job.request, now);
    }
    else if (!attempt.broken)
    {
        auto message = Decode(attempt.frame);
        if (message)
        {
            message->visited.Append(attempt.actor);
            protocol.Receive(net.MutableStation(attempt.hop.to), std::move(*message), now);
        }
        else
        {
            attempt.broken = true;
            attempt.reason = "Ошибка формата кадра или CRC-32C";
        }
    }
    if (attempt.broken)
    {
        protocol.OnFailure(station, job, attempt.hop.to, attempt.reason, now);
    }
    LogFinish(station, attempt, !delivered && std::isfinite(result.delivered));

    // Keep the timing and counters without retaining the payload buffers.
    std::string().swap(attempt.frame);
    std::string().swap(job.bytes);
    if (history.GetLength() >= 128) history.RemoveAt(0);
    history.Append(std::move(attempt));
}

void Simulator::Step()
{
    Advance(*PrepareStep(INFINITY));
}

// A null result yields to the interface between profiles, before servicing any queue.
std::optional<double> Simulator::PrepareStep(double limit, Clock::time_point deadline)
{
    const auto& active = Active();
    Automatic();
    if (!active)
    {
        bool work = false;
        for (const auto& station : net.Stations())
            if (station.queue.GetLength() || station.sent.GetLength()) work = true;
        if (!net.PrepareForecast(work, deadline)) return {};
        protocol.Maintain(net, now);
        Observe();
        auto count = net.stations.GetLength();
        for (std::size_t i = 0; i < count; ++i)
        {
            cursor %= count;
            auto& station = net.stations.Get(cursor);
            cursor = (cursor + 1) % count;
            if (Start(station)) return now;
        }
    }
    double next = std::min(limit, *std::min_element(nextEvent.begin(), nextEvent.end()));
    if (active)
    {
        next = std::min(next, active->finish);
        auto& hop = active->hop;
        for (double edge : {hop.tx.end, hop.rx.begin, hop.rx.end})
            if (edge > now) next = std::min(next, edge);
        if (!active->job.Local() && (now < hop.tx.end || (now >= hop.rx.begin && now < hop.rx.end)))
            next =
                net.NextProbe(hop.from, hop.to, now, next, now < hop.tx.end ? Phase::Transmit : Phase::Receive);
    }
    else
    {
        next = std::min(
            {next, net.NextPreparedChange(now), protocol.Next(net, now), now + ContactForecast::IdleStep});
    }
    // Timers also fire while a frame or a local operation is in progress.
    for (const auto& station : net.Stations())
    {
        if (station.settings.observe || station.settings.threshold > 0) next = std::min(next, nextCheck);
        next = std::min(next, station.state.next);
    }
    for (const auto& e : net.EventsFrom(now))
        if (e.start + e.source.duration > now) next = std::min(next, e.start + e.source.duration);
    if (next <= now) throw std::logic_error("Время не продвигается");
    return next;
}

void Simulator::Advance(double next)
{
    if (next == now) return; // A new operation has just started.
    const auto& active = Active();
    for (auto& station : net.stations)
        executor.AdvancePower(net, station, protocol.metrics, now, next);
    executor.AdvanceSignal(net, protocol.metrics, now, next, Phase::Transmit);
    executor.AdvanceSignal(net, protocol.metrics, now, next, Phase::Receive);
    now = next;
    net.SetTime(now);
    if (active && now >= active->finish) Finish();
    Observe();
    for (int i = 0; i < 4; ++i)
        if (now >= nextEvent[i])
        {
            Trigger(net.sources[i]);
            Schedule(i);
        }
    Automatic();
}

void Simulator::RunUntil(double time, int maxSteps)
{
    if (!std::isfinite(time)) throw std::invalid_argument("Укажите конечное время");
    while (now < time)
    {
        if (maxSteps == 0) throw std::runtime_error("Исчерпан лимит шагов симуляции");
        if (maxSteps > 0) --maxSteps;
        Advance(*PrepareStep(time));
    }
}

bool Playback::Tick(Simulator& sim, double target, std::chrono::steady_clock::time_point deadline,
                    bool pauseOnSend, Id follow)
{
    while (shown < target)
    {
        bool idle = !sim.Active();
        if (!Step(sim, deadline, target)) break;
        if (idle && sim.Active() && sim.Active()->job.Local() && follow == sim.Active()->job.request.id) break;
        if (idle && sim.Active() && !sim.Active()->job.Local() &&
            (pauseOnSend || follow == sim.Active()->job.request.id))
            return true;
        if (follow && !idle && !sim.Active() &&
            sim.History().Get(sim.History().GetLength() - 1).job.request.id == follow)
            break;
        if (std::chrono::steady_clock::now() >= deadline) break;
    }
    return false;
}

bool Playback::Step(Simulator& sim, std::chrono::steady_clock::time_point deadline, double target)
{
    if (due <= sim.Now())
    {
        auto next = sim.PrepareStep(INFINITY, deadline);
        if (!next) return false;
        due = *next;
    }
    if (due > target)
    {
        shown = target;
        return true;
    }
    sim.Advance(due);
    shown = sim.Now();
    return true;
}

void Playback::Sync(Simulator& sim)
{
    // A manual edit takes effect at the time the user sees.
    if (shown > sim.Now()) sim.Advance(shown);
    due = shown = sim.Now();
}
} // namespace solar
