#pragma once
#include "Network.hpp"
#include "../graph/BinaryHeap.hpp"

namespace solar
{
constexpr std::size_t BlockSize = 32768;
std::uint32_t Crc32c(std::string_view data);
std::string Sha256(std::string_view data);
std::optional<Job> Decode(std::string_view frame);
std::string Encode(const Job& job);
struct Result
{
    Request request;
    double delivered = INFINITY, executed = INFINITY;
    std::size_t bytes = 0;
    bool expired = false, direct = false;
    Id version = 0;
    double confirmed = INFINITY;
    // Retain the route involved in a failure even after data and ACK take new paths.
    Plan plan{}, interrupted{}, retry{};
    std::string reason{}, failure{};
};
struct Metrics
{
    int frames = 0, errors = 0, retries = 0, refused = 0, unreachable = 0, limited = 0;
    double joules = 0, wait = 0;
    std::size_t emitted = 0, received = 0;
};

class Protocol
{
    Id nextFile = 1;
    BinaryHeap<std::pair<double, Id>> expirations;
    Job Message(Kind kind, const Request& request, Address to, double now, Id version = 0) const;
    void Manifest(Station& station, Outbox& box, double now);
    bool QueueBlocks(Station& station, Outbox& box, double now);
    void ReceiveCommand(Station&, const Request&, double);
    void ReceiveFeedback(Station&, const Job&, double);
    void ReceiveData(Station&, const Job&, double);
    void ReceiveManifest(Station&, const Job&, double);
    void Complete(Station& station, Assembly& assembly, double now);

  public:
    ArraySequence<Result> results;
    Metrics metrics;
    double timeout = 14400;
    // Results are appended in task order and kept for the entire simulation.
    Result& Lookup(Id id) { return results.Get(id - 1); }
    const Result& Lookup(Id id) const { return results.Get(id - 1); }
    Id Submit(Network& network, Request request, double now, bool local = false);
    Id Import(Station& station, std::string name, std::string bytes, Id task = 0);
    void Execute(Network& network, Station& station, const Request& request, double now);
    void Receive(Station& station, Job job, double now);
    bool OnStarted(Station& sender, const Job& job, double now);
    void OnFailure(Station& station, Job& job, Address next, const std::string& reason, double now);
    void Maintain(Network& network, double now);
    double Next(const Network& network, double now) const;
};
} // namespace solar
