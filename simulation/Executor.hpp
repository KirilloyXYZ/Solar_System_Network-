#pragma once
#include "../network/Protocol.hpp"
#include <random>

namespace solar
{
struct Attempt
{
    Job job;
    Address actor = 0, reservedFor = 0;
    std::size_t reserved = 0;
    Hop hop;
    double start = 0, finish = 0;
    std::size_t emitted = 0, received = 0;
    std::string frame, reason;
    bool broken = false, txStopped = false, rxStopped = false;
};
class Executor
{
    std::optional<Attempt> active;
    std::mt19937 errors;

  public:
    explicit Executor(unsigned seed) : errors(seed) {}
    const std::optional<Attempt>& Active() const { return active; }
    bool Prepare(const Network& net, const Station& station, const Job& job, double now, Attempt& attempt,
                 std::string& reason);
    void Start(Station& sender, Station& receiver, Attempt attempt);
    void AdvancePower(const Network&, Station&, Metrics&, double now, double end);
    void AdvanceSignal(const Network&, Metrics&, double now, double end, Phase phase);
    Attempt Finish(Station& sender, Station& receiver);
};
} // namespace solar
