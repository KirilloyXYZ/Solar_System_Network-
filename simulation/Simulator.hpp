#pragma once
#include "../routing/Planner.hpp"
#include "Executor.hpp"

namespace solar
{
enum class EventType
{
    Info,
    Transmission,
    Warning,
    Success,
    Route
};
struct Record
{
    double time = 0;
    std::string text;
    EventType type = EventType::Info;
    Address from = 0, to = 0;
    Id task = 0;
};
struct Config
{
    unsigned startDay = 0;
    unsigned environment = 17, errors = 42;
    double rate = 1, battery = 1;
    bool relay = true;
    Policy policy;
};
struct StationAction;

class Simulator
{
    std::array<std::mt19937, 4> generators;
    Executor executor;
    std::array<double, 4> nextEvent;
    std::size_t cursor = 0;
    Id episode = 1;
    double nextCheck = 0;
    void Schedule(int k);
    void Automatic();
    bool ApplyDecision(Station& station, Job& job, StationAction& action);
    bool Start(Station& station);
    void Finish();
    void LogStart(const Station& station, const Attempt& attempt, bool retry);
    void LogFinish(const Station& station, const Attempt& attempt, bool delivered);
    void Log(std::string text, EventType type = EventType::Info, Address from = 0, Address to = 0, Id task = 0);
    struct Availability
    {
        Id id;
        bool active;
    };
    ArraySequence<Availability> links, terminals;
    Id observedVersion = 0;
    std::string Label(Address) const;
    friend class Playback;
    using Clock = std::chrono::steady_clock;
    std::optional<double> PrepareStep(double limit, Clock::time_point deadline = Clock::time_point::max());
    void Advance(double next);
    void RatesChanged();
    Network net;
    Protocol protocol;
    Policy policy;
    double now = 0;

    ArraySequence<Record> log;
    ArraySequence<Attempt> history;

  public:
    const Network& Net() const { return net; }
    Network& EditNetwork()
    {
        net.RequireIdle();
        return net;
    }
    double Now() const { return now; }
    const auto& Active() const { return executor.Active(); }
    const auto& History() const { return history; }
    const auto& LogEntries() const { return log; }
    const Protocol& Transport() const { return protocol; }
    const Policy& GetPolicy() const { return policy; }
    void SetPolicy(Policy next);
    void SetTimeout(double seconds)
    {
        if (!(seconds > 0 && std::isfinite(seconds))) throw std::invalid_argument("Тайм-аут");
        protocol.timeout = seconds;
    }
    explicit Simulator(const Config& config = {}, bool demo = true);
    // Capture availability after a batch of manual network edits.
    void Observe();
    void Trigger(Source source);
    void SetAutomatic(bool enable)
    {
        if (net.automatic == enable) return;
        net.automatic = enable;
        RatesChanged();
    }
    void ConfigureSource(int id, Source source);

    void Step();
    Id Submit(Request request);
    Id ImportFile(Address id, std::string name, std::string bytes)
    {
        return protocol.Import(net.MutableStation(id), std::move(name), std::move(bytes));
    }
    Id SendFile(Address source, Address to, Id file, double lifetime, int priority = 0,
                double deadline = INFINITY);
    // Callers may set an event budget for bounded batch runs.
    void RunUntil(double time, int maxSteps = -1);
};

// Keep presentation time between two events. Frame boundaries never split a physics step.
class Playback
{
    double shown = 0, due = 0;

  public:
    double Time() const { return shown; }
    bool Step(Simulator&, std::chrono::steady_clock::time_point deadline, double target = INFINITY);
    bool Tick(Simulator&, double target, std::chrono::steady_clock::time_point deadline,
              bool pauseOnSend = false, Id follow = 0);
    void Sync(Simulator&);
};
} // namespace solar
