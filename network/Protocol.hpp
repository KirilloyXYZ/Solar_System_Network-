#pragma once
#include "Network.hpp"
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
    bool expired = false;
};
struct Metrics
{
    int frames = 0, errors = 0, retries = 0, refused = 0, unreachable = 0, limited = 0;
    double joules = 0, wait = 0;
    std::size_t emitted = 0, received = 0;
};

class Protocol
{
    Id nextTask = 1, nextFile = 1;
    Job Message(Kind kind, const Request& request, Address to, double now, Id version = 0) const;
    void Manifest(Station& station, Outbox& box, double now);
    void Fill(Station& station, Outbox& box, double now);
    void ReceiveCommand(Station&, const Request&, double);
    void ReceiveFeedback(Station&, const Job&, double);
    void ReceiveData(Station&, const Job&, double);
    void Complete(Station& station, Assembly& assembly, double now);

  public:
    ArraySequence<Result> results;
    Metrics metrics;
    double timeout = 14400;
    Result& Lookup(Id id);
    const Result& Lookup(Id id) const;
    Id Submit(Network& network, Request request, double now, bool local = false);
    Id Import(Station& station, std::string name, std::string bytes, Id task = 0);
    void Execute(Network& network, Station& station, const Request& request, double now);
    void Receive(Station& station, Job job, double now);
    void OnStarted(Station&, const Job&, double now);
    void Maintain(Network& network, double now);
    double Next(const Network& network, double now) const;
};
} // namespace solar
