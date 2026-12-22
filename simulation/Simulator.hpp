#pragma once
#include "../routing/Planner.hpp"
#include "Executor.hpp"

namespace solar
{
struct Record
{
    double time = 0;
    std::string text;
};
struct Config
{
    std::string date = "2027-03-01";
    unsigned environment = 17, errors = 42;
    double rate = 1, battery = 1;
    bool relay = true;
    Policy policy;
};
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
    bool Start(Station& station);

    void Finish();
    void Log(std::string text);
    void StepUntil(double limit);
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
    void RunUntil(double time, int maxSteps = 10000);
};
} // namespace solar
