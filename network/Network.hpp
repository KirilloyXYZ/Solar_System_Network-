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
};
struct Window { int mode; Interval time; double delay,ber; };
struct Channel { bool enabled=true; ArraySequence<Window> contacts; };
struct Hop
{
    Address from=0,to=0;
    Id arc=0;
    int mode=0;
    Interval tx,rx,window;
    double ready=0,ber=0;
};
struct Plan
{
    ArraySequence<Hop> hops;
    double seconds=0,probability=0,score=0;
    std::string rejection;
};
enum class Strategy { Snapshot, Contacts, Resources, Risk };
struct Choice
{
    ArraySequence<Plan> alternatives;
    int selected=-1;
    std::string reason;
};
enum class Kind { Camera, Telemetry, Fetch, Command, Manifest, Block, Ack, Missing };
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
    std::size_t Size() const { return bytes.size()+88; }
    bool Local() const { return kind<=Kind::Fetch; }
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
struct Station
{
    Address id=0;
    std::string name;
    Site site;
    bool enabled=true, relay=true, science=true;
    int bands=3;
    double gain=72,noiseK=40,peak=160,independent=12,area=1,efficiency=.24;
    double base=5,charge=1e6,capacity=1e6;
    std::size_t memory=64*1024*1024;
    double every=0,next=INFINITY,threshold=0;
    bool low=false, observe=false,visible=false;
    Address reportTo=0;
    int watch=3;
    ArraySequence<Job> queue;
    ArraySequence<File> files;
    ArraySequence<Outbox> sent;
    ArraySequence<Assembly> inbox;
    ArraySequence<Id> commands;
    Choice last;
    std::string decision;
    std::size_t Used() const;
    std::size_t Free() const { return memory-std::min(memory,Used()); }
    const File* Find(Id version) const;
};
using Graph=DynamicGraph<Address,Address,Channel>;
struct Radio { double delay=0,ber=0; bool usable=false; };
class Network
{
    Address nextAddress=1;
    double validUntil=-1;
    double cachedAt=-1;
    Channel Profile(Address a,Address b,double now,double end) const;
public:
    World world;
    Graph graph;
    ArraySequence<Station> stations;
    std::array<Mode,2> modes{{{1e6,40,100,18,8.4e9,2e6,1e-6},{64000,12,32,8,2.3e9,2e5,1e-6}}};
    std::array<Source,4> sources{{{Hazard::Storm,.2,1800,1},{Hazard::Noise,.5,360,1,0,0},
                                  {Hazard::Terminal,.1,600,1},{Hazard::Power,.05,900,1}}};
    ArraySequence<Episode> events;
    double horizon=Day, sample=300;
    explicit Network(const std::string& date="2027-03-01"):world(date) {}
    Address Add(std::string name, Site site,bool connect=true);
    void Remove(Address a);
    void Connect(Address a,Address b,bool enable);
    Station& Get(Address a);
    const Station& Get(Address a) const;
    void Invalidate() { validUntil=-1; }
    void Refresh(double now);
    bool Affects(const Source& source,Address a,double time,int mode=-1) const;
    bool Failed(Address a,double time,Hazard kind) const;
    bool Online(Address a,double time) const;
    double Generation(Address a,double time) const;
    double Charge(Address a,double energy,double start,double end,double load=0,bool* ok=nullptr) const;
    Radio Link(Address a,Address b,int mode,double time) const;
    bool CanStart(const Hop& h,std::size_t size,double now,std::string& error) const;
    double NextChange(double now) const;
};
}
