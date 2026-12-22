#pragma once
#include "Models.hpp"
#include <array>
#include <string_view>

namespace solar
{
class Network
{
    friend class Protocol;
    friend class Simulator;
    friend struct NetworkFixture;
    void RequireIdle() const
    {
        for (const auto& station : stations)
            if (station.Busy()) throw std::logic_error("Исполнитель занят");
    }
    Station& MutableStation(Address a);
    ArraySequence<Mode> modes;
    Address nextAddress = 1;
    double currentTime = 0;
    mutable bool dirty = true;
    mutable ContactForecast forecast;
    void UpdateTopology() const
    {
        forecast.Update(*this, graph, currentTime);
        dirty = false;
    }
    void SetTime(double t)
    {
        if (t != currentTime)
        {
            currentTime = t;
            dirty = true;
        }
    }
    void WakeJobs()
    {
        for (auto& station : stations)
            for (auto& job : station.queue)
                job.wake = 0;
    }
    void AddEpisode(Episode e)
    {
        events.Append(e);
        Invalidate();
    }
    double NextProbe(Address from, Address to, double start, double end) const
    {
        return forecast.NextProbe(*this, from, to, start, end);
    }
    bool automatic = true;
    std::array<Source, 4> sources{{{Hazard::Storm, .2, 1800, 1},
                                   {Hazard::Noise, .5, 360, 1, 0, 0},
                                   {Hazard::Terminal, .1, 600, 1},
                                   {Hazard::Power, .05, 900, 1}}};
    ArraySequence<Episode> events;

    World world;
    mutable Graph graph;
    ArraySequence<Station> stations;

  public:
    const World& Environment() const { return world; }
    const Graph& Topology() const
    {
        if (dirty) UpdateTopology();
        return graph;
    }
    const ArraySequence<Station>& Stations() const { return stations; }
    void ConfigureStation(Address id, StationSettings settings, std::optional<double> charge = {});
    void Disconnect(Address a, Address b)
    {
        RequireIdle();
        graph.RemoveArc(a, b);
        Invalidate();
    }
    int Launch(std::string name, State state, double radius, double t, bool asteroid)
    {
        RequireIdle();
        auto id = world.Launch(name, state, radius, t, asteroid);
        Invalidate();
        return id;
    }
    int ModeCount() const { return int(modes.GetLength()); }
    const Mode& GetMode(int id) const { return modes.Get(id); }
    int AddMode(Mode mode);
    void ConfigureMode(int id, Mode mode);

    const auto& Sources() const { return sources; }
    const auto& Events() const { return events; }
    bool AutomaticEvents() const { return automatic; }
    double Horizon() const { return forecast.Horizon(); }
    void SetForecast(double duration, double step = 60)
    {
        RequireIdle();
        forecast.Configure(duration, step);
        Invalidate();
    }
    bool CanReceive(Address from, Address to, int mode, Interval rx) const
    {
        return forecast.CanUse(*this, from, to, mode, rx, Phase::Receive);
    }
    explicit Network(const std::string& date = "2027-03-01") : world(date)
    {
        AddMode({1e6, 40, 100, 18, 8.4e9, 2e6, 1e-6, "Быстрый"});
        AddMode({64000, 12, 32, 8, 2.3e9, 2e5, 1e-6, "Экономичный"});
    }
    Address Add(std::string name, Site site, bool connect = true);
    void Remove(Address a);
    void Connect(Address a, Address b, bool enable);

    const Station& Get(Address a) const;
    void Invalidate()
    {
        dirty = true;
        forecast.Invalidate();
        WakeJobs();
    }
    void Refresh(double now)
    {
        if (!(now >= 0 && now <= world.Limit())) throw std::out_of_range("Вне интервала модели");
        SetTime(now);
        UpdateTopology();
    }
    bool Affects(const Source& source, Address a, double time, int mode = -1) const;
    bool Failed(Address a, double time, Hazard kind) const;
    bool Online(Address a, double time) const;
    double Generation(Address a, double t) const { return PowerModel::Generation(*this, a, t); }
    double Charge(Address a, double energy, double start, double end, double load = 0, bool* ok = nullptr) const
    {
        return PowerModel::Charge(*this, a, energy, start, end, load, ok);
    }
    Radio Link(Address a, Address b, int mode, double time, Phase phase = Phase::Contact) const
    {
        return RadioModel::Link(*this, a, b, mode, time, phase);
    }
    bool CanStart(const Hop& hop, const Job& job, double now, std::string& error) const;
    double NextChange(double now) const;
};
} // namespace solar
