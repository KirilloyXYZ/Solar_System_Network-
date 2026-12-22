#pragma once
#include "../routing/Planner.hpp"
#include "Executor.hpp"

namespace solar
{
struct Record { double time=0; std::string text; };
struct Config
{
    std::string date="2027-03-01";
    unsigned environment=17,errors=42;
    double rate=1,battery=1;
    bool relay=true;
    Policy policy;
};
class Simulator
{
    std::array<std::mt19937,4> generators;
    Executor executor;
    std::array<double,4> nextEvent;
    std::size_t cursor=0;
    Id episode=1;
    double nextCheck=0;
    void Schedule(int k);
    void Automatic();
    bool Start(Station& s);

    void Finish();
    void Log(std::string text);
    void Retry(Station& s,Job& j,const std::string& why);
public:
    Network net;
    Protocol protocol;
    Policy policy;
    double now=0;

    const std::optional<Attempt>& active=executor.Active();
    ArraySequence<Record> log;
    ArraySequence<Attempt> history;
    explicit Simulator(const Config& config={},bool demo=true);
    void Trigger(Source source);
    void RatesChanged();
    void SetAutomatic(bool enable)
    {
        if (net.automatic==enable) return;
        net.automatic=enable; RatesChanged();
    }
    void ConfigureSource(int id,Source source);

    void Changed();
    void Step();
    Id Submit(Request request);
    Id ImportFile(Address id,std::string name,std::string bytes)
    {
        return protocol.Import(net.MutableStation(id),std::move(name),std::move(bytes));
    }
    Id SendFile(Address source,Address to,Id file,double lifetime,int priority=0,double deadline=INFINITY);
    void RunUntil(double time,int maxSteps=10000);
};
}
