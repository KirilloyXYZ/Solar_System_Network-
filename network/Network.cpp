#include "Network.hpp"
namespace solar
{
std::size_t Station::Used() const
{
    std::size_t size = reservation.value_or(0);
    for (auto& f : files)
        size += f.bytes.size();
    for (const auto& assembly : inbox)
        size += assembly.bytes.size();
    for (auto& j : queue)
        if (!j.Local()) size += j.Size();
    return size;
}

const File* Station::Find(Id id) const
{
    for (auto& f : files)
        if (f.id == id) return &f;
    return nullptr;
}

Station& Network::MutableStation(Address address)
{
    auto i = graph.FindVertexIndex(address);
    if (!i) throw std::out_of_range("Станция удалена");
    return stations.Get(*i);
}

const Station& Network::Get(Address address) const
{
    auto i = graph.FindVertexIndex(address);
    if (!i) throw std::out_of_range("Станция удалена");
    return stations.Get(*i);
}

static void ValidateMode(Mode& m)
{
    if (!(m.rate > 0 && m.frequency > 0 && m.bandwidth > 0 && m.watts > 0 && m.transmit >= m.watts &&
          m.receive >= 0 && m.maxBer >= 0 && m.maxBer <= 1) ||
        !std::isfinite(m.rate + m.frequency + m.bandwidth + m.watts + m.transmit + m.receive) || m.name.empty())
        throw std::invalid_argument("Некорректный радиорежим");
    // Invert BER only when a mode changes. This value is for diagnostics, never routing.
    double lo = 0, hi = 800;
    for (int i = 0; i < 60; ++i)
    {
        double mid = (lo + hi) / 2;
        if (.5 * std::erfc(std::sqrt(mid)) > m.maxBer)
            lo = mid;
        else
            hi = mid;
    }
    m.berThreshold = m.maxBer == 0 ? NAN : m.maxBer >= .5 ? 0 : hi * m.rate;
}

int Network::AddMode(Mode mode)
{
    RequireIdle();
    ValidateMode(mode);
    modes.Append(std::move(mode));
    Invalidate();
    return ModeCount() - 1; // IDs are append-only.
}

void Network::ConfigureMode(int id, Mode mode)
{
    RequireIdle();
    ValidateMode(mode);
    modes.Get(id) = std::move(mode);
    Invalidate();
}

void Network::ConfigureStation(Address id, StationSettings settings, std::optional<double> charge)
{
    RequireIdle();
    auto& station = MutableStation(id);
    double energy = charge.value_or(std::min(station.state.charge, settings.capacity));
    if (!(settings.capacity > 0 && energy >= 0 && energy <= settings.capacity && settings.watch >= 0 &&
          settings.watch < world.Count() &&
          (settings.every == 0 || currentTime + settings.every > currentTime) && settings.peak >= 0 &&
          settings.base >= 0 && settings.independent >= 0 && settings.area >= 0 && settings.every >= 0 &&
          settings.threshold >= 0 && settings.threshold <= 1 &&
          std::isfinite(settings.capacity + settings.peak + settings.base + settings.independent +
                        settings.area + settings.noiseK + std::abs(settings.gain) + settings.every) &&
          settings.memory >= station.Used() && settings.noiseK > 0 && settings.efficiency >= 0 &&
          settings.efficiency <= 1))
        throw std::invalid_argument("Некорректные параметры станции");
    if (settings.every != station.settings.every)
        station.state.next = settings.every > 0 ? currentTime + settings.every : INFINITY;
    if (settings.watch != station.settings.watch || settings.observe != station.settings.observe)
        station.state.visible = false;
    if (settings.threshold != station.settings.threshold) station.state.low = false;
    const auto& old = station.settings;
    if (old.enabled != settings.enabled || old.gain != settings.gain || old.noiseK != settings.noiseK ||
        old.bands.GetLength() != settings.bands.GetLength() ||
        !std::equal(old.bands.begin(), old.bands.end(), settings.bands.begin()))
    {
        // The graph owns the profiles. Reset only links using this terminal.
        for (std::size_t i = 0; i < graph.GetVertexCount(); ++i)
            for (std::size_t j = 0; j < graph.GetOutgoingCount(i); ++j)
            {
                auto arc = graph.GetOutgoing(i, j);
                if (graph.GetVertexKey(i) == id || graph.GetVertexKey(arc.to) == id)
                    graph.UpdateOutgoing(i, j, arc.active, Channel{arc.Data().enabled, {}});
            }
    }
    station.state.charge = energy;
    station.settings = std::move(settings);
    Changed();
}

Address Network::Add(std::string name, Site site, bool connect)
{
    RequireIdle();
    if (site.body < 1 || site.body >= world.Count() || name.empty() || site.height < 0 ||
        !std::isfinite(site.height + std::abs(site.longitude)))
        throw std::invalid_argument("Проверьте размещение станции");
    if (nextAddress == std::numeric_limits<Address>::max()) throw std::length_error("Station address overflow");
    Station station;
    station.id = nextAddress;
    for (int m = 0; m < ModeCount(); ++m)
        station.settings.bands.Append(true);
    station.name = std::move(name);
    station.site = site;
    auto id = station.id;
    stations.Append(std::move(station));
    try
    {
        graph.AddVertex(id, id);
        if (connect)
            for (auto& other : stations)
                if (other.id != id)
                {
                    graph.AddArc(id, other.id, {});
                    graph.AddArc(other.id, id, {});
                }
    }
    catch (...)
    {
        if (graph.ContainsVertex(id)) graph.RemoveVertex(id);
        stations.RemoveAt(stations.GetLength() - 1);
        throw;
    }
    // A previously configured region can start using its centre when it is added.
    for (const auto& event : events)
        if (event.source.target == id && event.source.radius > 0) forecast.Invalidate();
    Changed();
    ++nextAddress;
    return id;
}

void Network::Remove(Address address)
{
    RequireIdle();
    auto index = graph.FindVertexIndex(address);
    if (!index) throw std::out_of_range("Неизвестная станция");
    graph.RemoveVertex(address);
    // Keep the station at the same dense index as its vertex after swap-and-pop.
    auto last = stations.GetLength() - 1;
    if (*index != last) std::swap(stations.Get(*index), stations.Get(last));
    stations.RemoveAt(last);
    // A regional event can use the removed station as its moving centre.
    for (const auto& event : events)
        if (event.source.target == address && event.source.radius > 0) forecast.Invalidate();
    Changed();
}

void Network::Connect(Address address, Address peer, bool enable)
{
    RequireIdle();
    if (graph.ContainsArc(address, peer))
        graph.SetArcData(address, peer, {enable, {}});
    else
        graph.AddArc(address, peer, {enable, {}});
    Changed();
}

bool Network::Affects(const Source& source, Address address, double t, int mode) const
{
    if (mode >= 0 && source.band >= 0 && source.band != mode) return false;
    if (!source.target || source.target == address) return true;
    if (source.radius <= 0 || !graph.ContainsVertex(source.target)) return false;
    return (world.Position(Get(source.target).site, t) - world.Position(Get(address).site, t)).Length() <=
           source.radius;
}

// Episodes are appended in simulation order. Keep the full history for playback,
// but skip the prefix that cannot affect a query, including delayed storm waves.
Network::EventRange Network::EventsFrom(double time, const Ray* ray) const
{
    if (!events.GetLength()) { return {}; }
    if (ray && HasStorm())
    {
        double delay = std::max(StormDelay(ray->source, ray->destination, false),
                                StormDelay(ray->source, ray->destination, true));
        if (time - delay <= lastStormEnd) { time -= delay; }
    }
    auto first = std::lower_bound(events.begin(), events.end(), time - longestEvent,
                                  [](const Episode& event, double start) { return event.start < start; });
    return {first, events.end()};
}

bool Network::Failed(Address address, double t, Hazard kind) const
{
    for (const auto& e : EventsFrom(t))
        if (e.source.kind == kind && t >= e.start && t < e.start + e.source.duration && e.source.strength > 0 &&
            Affects(e.source, address, t))
            return true;
    return false;
}

Terminal Network::Status(Address address, double t) const
{
    const auto& station = Get(address);
    if (!station.settings.enabled) return Terminal::Disabled;
    if (!world.Exists(station.site.body, t)) return Terminal::Missing;
    if (Failed(address, t, Hazard::Terminal)) return Terminal::Failed;
    if (Failed(address, t, Hazard::Power)) return Terminal::Power;
    return Terminal::Ready;
}

const DirectionReport& Network::Describe(Address from, Address to) const
{
    // Cache both directions of the inspected pair until the next model update.
    Current();
    auto& result = inspected[from > to];
    if (result.from == from && result.to == to) return result;
    DirectionReport report;
    report.from = from;
    report.to = to;
    if (graph.ContainsArc(from, to))
    {
        report.arc = graph.GetArcData(from, to).enabled ? ArcState::Enabled : ArcState::Disabled;
        report.active = graph.IsArcActive(from, to);
    }
    report.delay = world.Signal(Get(from).site, Get(to).site, currentTime).Delay();
    report.distance = report.delay * C;
    for (int i = 0; i < ModeCount(); ++i)
    {
        RadioReport mode;
        mode.radio = RadioModel::Link(*this, from, to, i, currentTime, Phase::Contact, &mode);
        if (mode.evaluated && std::isfinite(GetMode(i).berThreshold))
        {
            double required = GetMode(i).berThreshold * 1.380649e-23 * Get(to).settings.noiseK;
            mode.marginDb = 10 * std::log10(mode.signal / std::max(required, mode.minimumPower));
        }
        if (mode.radio.usable && (report.best < 0 || !std::isfinite(report.modes.Get(report.best).marginDb) ||
                                  mode.marginDb > report.modes.Get(report.best).marginDb))
            report.best = i;
        report.modes.Append(mode);
    }
    result = std::move(report);
    return result;
}

double Network::NextChange(double t) const
{
    Topology();
    return NextPreparedChange(t);
}

double Network::NextPreparedChange(double t) const
{
    double result = INFINITY;
    for (const auto& e : EventsFrom(t))
        if (e.start + e.source.duration > t) result = std::min(result, e.start + e.source.duration);
    for (std::size_t i = 0; i < graph.GetVertexCount(); ++i)
        graph.ForEachOutgoing(
            i,
            [&](auto arc)
            {
                for (auto& w : arc.Data().contacts)
                    for (double time : {w.time.begin, w.time.end})
                        if (time > t) result = std::min(result, time);
            },
            ArcFilter::All);
    return result;
}
} // namespace solar
