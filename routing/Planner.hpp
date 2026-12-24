#pragma once
#include "../network/Network.hpp"
#include <functional>
#include "../graph/GraphAlgorithms.hpp"

namespace solar
{
struct StationSummary
{
    Site site;
    bool relay;
    double gain, noiseK;
};

class PlanningContext
{
    const Network& network;

  public:
    const Graph& graph;
    const World& world;
    const std::array<Source, 4>& sources;
    const double horizon;
    const bool automatic;
    PlanningContext(const Network& n)
        : network(n), graph(n.Topology()), world(n.Environment()), sources(n.Sources()),
          horizon(n.Horizon()), automatic(n.AutomaticEvents())
    {
    }
    StationSummary Get(Address id) const
    {
        const auto& s = network.Get(id);
        return {s.site, s.settings.relay, s.settings.gain, s.settings.noiseK};
    }
    const Mode& GetMode(int id) const { return network.GetMode(id); }
    bool Affects(const Source& s, Address a, double t, int mode = -1) const
    {
        return network.Affects(s, a, t, mode);
    }
    double Loss(const Hop& hop, double time, const Ray& ray) const
    {
        return RadioModel::Loss(network, hop.from, hop.to, hop.mode, time, ray);
    }
    bool CanReceive(Address a, Address b, int mode, Interval rx) const
    {
        return network.CanReceive(a, b, mode, rx);
    }
    double NextChange(double now) const { return network.NextChange(now); }
    Radio Link(Address a, Address b, int mode, double t, Phase phase = Phase::Transmit) const
    {
        return network.Link(a, b, mode, t, phase);
    }
    TransferAssessment Assess(const Job& job, const Hop& hop, double now, const Hop* previous) const
    {
        return TransferRules::Assess(network, job, hop, now, previous);
    }
};

struct Policy
{
    std::string strategy = "risk";
    double alpha = 3600;
    bool firstOnly = false;
    int maxSearches = 64;
};
using CandidateSink = std::function<void(Plan)>;
struct SearchDiagnostics
{
    bool truncated = false;
    Constraint failure = Constraint::None;
};
struct SearchRequest
{
    const PlanningContext& network;
    const Job& job;
    Address origin;
    double now, end;
    int budget;
    SearchDiagnostics& diagnostics;
};
using Search = void (*)(const SearchRequest&, const CandidateSink&);
using Validator = std::string (*)(const PlanningContext&, const Job&, const Plan&, double);
using Evaluator = double (*)(const Plan&, double);
struct RoutingStrategy
{
    const char* id;
    const char* name;
    Search search;
    ArraySequence<Validator> validators;
    Evaluator evaluate;
    bool usesRisk;
};
const ArraySequence<RoutingStrategy>& Strategies();
const RoutingStrategy& StrategyById(const std::string&);
double UnionDuration(ArraySequence<Interval> intervals);
double Probability(const PlanningContext&, const Plan&, double now, double bits, bool firstOnly);
Choice Decide(const PlanningContext&, const Job&, Address origin, double now, const Policy&);
Choice Decide(const PlanningContext&, const Job&, Address origin, double now, const Policy&,
              const RoutingStrategy&);
} // namespace solar
