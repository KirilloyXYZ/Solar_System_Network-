#pragma once
#include "../network/Protocol.hpp"

namespace solar {
struct Attempt
{
    Job job;
    Address actor=0,reservedFor=0;
    std::size_t reserved=0;
    Hop hop;
    double start=0,finish=0;
    std::size_t emitted=0,received=0;
    std::string frame,reason;
    bool broken=false,txStopped=false,rxStopped=false;
};
class Executor
{
    std::optional<Attempt> active;
    std::mt19937 errors;
public:
    explicit Executor(unsigned seed):errors(seed) {}
    const std::optional<Attempt>& Active() const { return active; }
    bool Prepare(Network& net,const Station& s,const Job& j,double now,Attempt& op,std::string& reason);
    void Start(Network& net,Attempt op);
    void Advance(Network& net,Metrics& stats,double now,double t);
    Attempt Finish(Network& net);
};
}
