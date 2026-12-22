#pragma once
#include "../physics/World.hpp"
#include "../graph/GraphAlgorithms.hpp"
#include <array>
#include <random>
#include <string_view>

namespace solar
{
using Id=std::uint64_t;
using Address=int;
struct Interval { double begin=0,end=0; };
enum class Hazard { Storm, Noise, Terminal, Power };
struct Source
{
    Hazard kind=Hazard::Storm;
    double perDay=0, duration=600, strength=1;
    Address target=0;
    int band=-1;
    double radius=0;
    double Probability(double seconds) const { return -std::expm1(-perDay*seconds/Day); }
};
struct Episode { Id id; Source source; double start; };
struct Mode
{
    double rate, watts, transmit, receive, frequency, bandwidth, maxBer;
    std::string name;
};
struct Window { int mode; Interval time; double delay,ber; };
struct Channel { bool enabled=true; ArraySequence<Window> contacts; };
inline constexpr double FrameProcessingTime=.1;
struct Hop
{
    Address from=0,to=0;
    Id arc=0;
    int mode=0;
    Interval tx,rx,window;
    double ready=0,ber=0;
    std::size_t frameBytes=0;
    double chargeAfterReception=0;
};
struct Plan
{
    ArraySequence<Hop> hops;
    double seconds=0,probability=0,score=0;
    std::string rejection;
};

struct Choice
{
    ArraySequence<Plan> alternatives;
    int selected=-1;
    std::string reason;
};
enum class Kind : std::uint8_t { Camera=0, Telemetry=1, Fetch=2, Command=3, Manifest=4, Block=5, Ack=6, Missing=7 };
inline const char* KindName(Kind k)
{
    static const char* names[]={"Снимок","Телеметрия","Чтение","Команда","Описание","Блок","Подтверждение","Запрос блоков"};
    return names[int(k)];
}
struct Request
{
    Id id=0, file=0;
    Kind science=Kind::Telemetry;
    Address client=0,worker=0;
    int target=3,priority=0;
    double created=0,deadline=INFINITY,expires=0;
};
inline constexpr std::size_t FrameHeaderSize=4+2+5*4+4*8+3*8+4+8;
inline constexpr std::size_t FrameChecksumSize=sizeof(std::uint32_t);
struct Job
{
    Kind kind=Kind::Command;
    Request request;
    Address destination=0;
    Id version=0;
    std::size_t index=0;
    std::string bytes;
    ArraySequence<Address> visited;
    double since=0,wake=0;
    std::size_t Size() const { return FrameHeaderSize+4*visited.GetLength()+bytes.size()+FrameChecksumSize; }
    bool Local() const { return kind==Kind::Camera || kind==Kind::Telemetry || kind==Kind::Fetch; }
};
struct File
{
    Id id=0;
    std::string name,bytes,hash;
    Id task=0;
};
struct Outbox
{
    Request request;
    Id version=0;
    double retry=0;
    bool confirmed=false;
    ArraySequence<std::size_t> pending;
    std::size_t cursor=0;
};
struct Assembly
{
    Request request;
    Id version=0;
    std::string name,hash,bytes;
    ArraySequence<bool> received;
    std::size_t count=0;
    bool done=false;
};
struct StationSettings
{
    bool enabled=true, relay=true, science=true;
    ArraySequence<bool> bands;
    bool Supports(int id) const { return id>=0 && std::size_t(id)<bands.GetLength() && bands.Get(id); }
    double gain=72,noiseK=40,peak=160,independent=12,area=1,efficiency=.24;
    double base=5,charge=1e6,capacity=1e6;
    std::size_t memory=64*1024*1024;
    double every=0,next=INFINITY,threshold=0;
    bool low=false, observe=false,visible=false;
    Address reportTo=0;
    int watch=3;
};
struct Station : StationSettings
{
    Address id=0;
    std::string name;
    Site site;
    ArraySequence<Job> queue;
    ArraySequence<File> files;
    ArraySequence<Outbox> sent;
    ArraySequence<Assembly> inbox;
    struct CommandRecord { Id id; double expires; };
    ArraySequence<CommandRecord> commands;
    Choice last;
    std::string decision;
    std::size_t reserved=0;
    std::size_t Used() const;
    std::size_t Free() const { return memory-std::min(memory,Used()); }
    const File* Find(Id version) const;
};
using Graph=DynamicGraph<Address,Address,Channel>;
enum class Phase { Contact, Transmit, Receive };
struct Radio { double delay=0,ber=0; bool usable=false; };
Radio EvaluateRadio(const Mode&,double antennaGain,double noiseK,double distance,double lossDb);
inline double StormDelay(Vec a,Vec b,bool plasma)
{
    return plasma ? SegmentDistance(a,b,{})/800 : std::min(a.Length(),b.Length())/C;
}
class Network
{
    friend class Protocol;
    friend class Simulator;
    friend class Executor;
    friend struct NetworkFixture;
    bool busy=false;
    void RequireIdle() const { if (busy) throw std::logic_error("Исполнитель занят"); }
    Station& MutableStation(Address a);
    ArraySequence<Mode> modes;
    Address nextAddress=1;
    double validUntil=-1;
    double cachedAt=-1;
    double NextProbe(Address from,Address to,double start,double end) const;
    bool CanUse(Address from,Address to,int mode,Interval span,Phase phase) const;
    Channel Profile(Address a,Address b,double now,double end) const;
    World world;
    Graph graph;
    ArraySequence<Station> stations;
public:
    const World& Environment() const { return world; }
    const Graph& Topology() const { return graph; }
    const ArraySequence<Station>& Stations() const { return stations; }
    void ConfigureStation(Address id,StationSettings settings);
    void Disconnect(Address a,Address b) { RequireIdle(); graph.RemoveArc(a,b); Invalidate(); }
    int Launch(std::string name,State state,double radius,double t,bool asteroid)
    {
        auto id=world.Launch(name,state,radius,t,asteroid);
        Invalidate();
        return id;
    }
    int ModeCount() const { return int(modes.GetLength()); }
    const Mode& GetMode(int id) const { return modes.Get(id); }
    int AddMode(Mode mode);
    void ConfigureMode(int id,Mode mode);
private:
    bool automatic=true;
    std::array<Source,4> sources{{{Hazard::Storm,.2,1800,1},{Hazard::Noise,.5,360,1,0,0},
                                  {Hazard::Terminal,.1,600,1},{Hazard::Power,.05,900,1}}};
    ArraySequence<Episode> events;
    double horizon=Day, sample=60;
public:
    const auto& Sources() const { return sources; }
    const auto& Events() const { return events; }
    bool AutomaticEvents() const { return automatic; }
    double Horizon() const { return horizon; }
    void SetForecast(double duration,double step=60)
    {
        if (!(duration>0 && step>0 && std::isfinite(duration+step))) throw std::invalid_argument("Интервал прогноза");
        sample=step; horizon=duration; Invalidate();
    }
    bool CanReceive(Address from,Address to,int mode,Interval rx) const { return CanUse(from,to,mode,rx,Phase::Receive); }
    explicit Network(const std::string& date="2027-03-01"):world(date)
    {
        AddMode({1e6,40,100,18,8.4e9,2e6,1e-6,"Быстрый"});
        AddMode({64000,12,32,8,2.3e9,2e5,1e-6,"Экономичный"});
    }
    Address Add(std::string name, Site site,bool connect=true);
    void Remove(Address a);
    void Connect(Address a,Address b,bool enable);

    const Station& Get(Address a) const;
    void Invalidate()
    {
        validUntil=-1;
        for (auto& s:stations) for (auto& j:s.queue) j.wake=0;
    }
    void Refresh(double now);
    bool Affects(const Source& source,Address a,double time,int mode=-1) const;
    bool Failed(Address a,double time,Hazard kind) const;
    bool Online(Address a,double time) const;
    double Generation(Address a,double time) const;
    double Charge(Address a,double energy,double start,double end,double load=0,bool* ok=nullptr) const;
    Radio Link(Address a,Address b,int mode,double time,Phase phase=Phase::Contact) const;
    bool CanStart(const Hop& h,std::size_t size,double now,std::string& error) const;
    double NextChange(double now) const;
};
}
