#pragma once
#include "../routing/Planner.hpp"
#include "../network/Protocol.hpp"

namespace solar
{
struct Attempt
{
    Job job;
    Address actor=0;
    Hop hop;
    double start=0,finish=0;
    std::size_t emitted=0,received=0;
    std::string frame,reason;
    std::uint32_t crc=0;
    bool broken=false;
};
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
    std::mt19937 errors;
    std::array<double,4> nextEvent;
    std::size_t cursor=0;
    Id episode=1;
    double nextCheck=0;
    void Schedule(int k);
    void Automatic();
    bool Start(Station& s);
    void Advance(double t);
    void Finish();
    void Log(std::string text);
    void Retry(Station& s,Job& j,const std::string& why);
public:
    Network net;
    Protocol protocol;
    Policy policy;
    double now=0;
    bool automatic=true;
    std::optional<Attempt> active;
    ArraySequence<Record> log;
    ArraySequence<Attempt> history;
    explicit Simulator(const Config& config={},bool demo=true);
    void Trigger(Source source);
    void RatesChanged();
    void Changed();
    void Step();
    Id Submit(Request request);
    Id SendFile(Address source,Address to,Id file,double lifetime,int priority=0,double deadline=INFINITY);
    void RunUntil(double time,int maxSteps=10000);
};
}
