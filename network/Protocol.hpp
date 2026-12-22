#pragma once
#include "Network.hpp"
namespace solar
{
constexpr std::size_t BlockSize=32768;
std::uint32_t Crc32c(std::string_view data);
std::string Sha256(std::string_view data);
std::optional<Job> Decode(std::string_view frame);
std::string Encode(const Job& j);
struct Result
{
    Request request;
    double delivered=INFINITY,executed=INFINITY;
    std::size_t bytes=0;
    bool expired=false;
};
struct Metrics
{
    int frames=0,errors=0,retries=0,refused=0,unreachable=0;
    double joules=0,wait=0;
    std::size_t emitted=0,received=0;
};

class Protocol
{
    Id nextTask=1,nextFile=1;
    Job Message(Kind k,const Request& r,Address to,double t,Id version=0) const;
    void Manifest(Station& s,Outbox& box,double t);
    void Fill(Station& s,Outbox& box,double t);
    void Complete(Station& s,Assembly& a,double t);
public:
    ArraySequence<Result> results;
    Metrics metrics;
    double timeout=14400;
    Result& Lookup(Id id);
    Id Submit(Network& n,Request r,double t,bool local=false);
    Id Import(Station& s,std::string name,std::string bytes,Id task=0);
    void Execute(Network& n,Station& s,const Request& r,double t);
    void Receive(Station& s,Job j,double t);
    void Maintain(Network& n,double t);
    double Next(const Network& n,double t) const;
};
}
