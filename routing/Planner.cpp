#include "Planner.hpp"

namespace solar
{
static bool Seen(const Job& job, const Plan& prefix, Address a)
{
    for (auto id : job.visited)
        if (a == id) return true;
    for (auto& hop : prefix.hops)
        if (hop.from == a || hop.to == a) return true;
    return false;
}

using View = Graph::ArcView;
constexpr int StartIntervals = 24;
constexpr double StartTolerance = .02;

// Refine the first feasible sample interval to StartTolerance seconds.
template <class Probe> static std::optional<Hop> FirstStart(double first, double last, Probe probe)
{
    double lower = first;
    for (int i = 0; i <= StartIntervals; ++i)
    {
        double time = i == StartIntervals ? last : first + (last - first) * i / StartIntervals;
        auto hop = probe(time);
        if (hop)
        {
            while (time - lower > StartTolerance)
            {
                double mid = (lower + time) * .5;
                if (auto earlier = probe(mid))
                {
                    hop = earlier;
                    time = mid;
                }
                else
                    lower = mid;
            }
            return hop;
        }
        if (time == last) break;
        lower = time;
    }
    return {};
}

template <class Visit>
static void Options(const SearchRequest& request, View arc, double ready, const Hop* previous, bool resources,
                    Visit visit)
{
    const auto& net = request.network;
    if (!arc.Data().enabled) return;
    Address from = net.graph.GetVertexKey(arc.from), to = net.graph.GetVertexKey(arc.to);
    std::size_t bytes = previous ? previous->frameBytes + sizeof(std::uint32_t) : request.job.Size();
    for (const auto& window : arc.Data().contacts)
    {
        double duration = 8. * bytes / net.GetMode(window.mode).rate;
        double first = std::max(window.time.begin, ready);
        double last = std::min(window.time.end, request.end) - duration;
        if (first > last) continue;
        bool permanent = false;
        auto probe = [&](double start) -> std::optional<Hop>
        {
            if (permanent) return {};
            auto radio = net.Link(from, to, window.mode, start);
            Interval rx{start + radio.delay, start + radio.delay + duration};
            double arrival = rx.end + FrameProcessingTime;
            if (!radio.usable || arrival > request.end || !net.CanReceive(from, to, window.mode, rx)) return {};
            auto signal = net.Link(from, to, window.mode, (rx.begin + rx.end) / 2, Phase::Receive);
            if (!signal.usable) return {};
            Hop hop{from, to,          arc.id,  window.mode, {start, start + duration},
                    rx,   window.time, arrival, signal.ber,  bytes};
            if (resources)
            {
                auto result = net.Assess(request.job, hop, request.now, previous);
                if (result.failure != Constraint::None)
                {
                    request.diagnostics.failure = result.failure;
                    permanent = result.failure != Constraint::Energy;
                    return {};
                }
                hop.chargeAfterReception = result.chargeAfterReception;
            }
            return hop;
        };
        if (auto hop = FirstStart(first, last, probe)) visit(*hop);
    }
}

static bool Allowed(const SearchRequest& request, View arc, const Plan& prefix)
{
    auto b = request.network.graph.GetVertexKey(arc.to);
    return b != request.origin && !Seen(request.job, prefix, b) &&
           (b == request.job.destination || request.network.Get(b).relay);
}

static void Snapshot(const SearchRequest& request, const CandidateSink& consider)
{
    const auto& context = request.network;
    const auto& graph = context.graph;
    auto origin = request.origin, goal = request.job.destination;
    double now = request.now, end = request.end;
    auto fastest = [&](View arc)
    {
        Hop hop;
        hop.ready = INFINITY;
        if (Allowed(request, arc, {}))
            Options(request, arc, now, nullptr, false,
                    [&](Hop v)
                    {
                        if (v.tx.begin == now && v.ready < hop.ready) hop = v;
                    });
        return hop;
    };
    auto path = Dijkstra(graph, origin, goal,
                         [&](View arc) -> std::optional<double>
                         {
                             auto hop = fastest(arc);
                             if (!std::isfinite(hop.ready)) return {};
                             return hop.ready - now;
                         });
    if (path.status == SearchStatus::Found)
    {
        Plan plan;
        for (auto& step : path.steps)
            graph.ForEachOutgoing(step->from,
                                  [&](View arc)
                                  {
                                      if (arc.id != step->id) return;
                                      auto hop = fastest(arc);
                                      double dt = plan.hops.GetLength()
                                                      ? plan.hops.Get(plan.hops.GetLength() - 1).ready - now
                                                      : 0.;
                                      auto extra = sizeof(std::uint32_t) * plan.hops.GetLength();
                                      double duration = 8. * extra / context.GetMode(hop.mode).rate;
                                      hop.frameBytes += extra;
                                      hop.tx.end += duration;
                                      hop.rx.end += duration;
                                      hop.ready += duration;
                                      hop.tx.begin += dt;
                                      hop.tx.end += dt;
                                      hop.rx.begin += dt;
                                      hop.rx.end += dt;
                                      hop.ready += dt;
                                      plan.hops.Append(hop);
                                  });
        if (plan.hops.Get(plan.hops.GetLength() - 1).ready <= end) consider(std::move(plan));
    }
}

// Each path retains its own frame size, visited vertices and relay charge.
// No assumption that earlier arrival dominates a later, cheaper reception.
struct Earlier
{
    bool operator()(const Plan& a, const Plan& b) const
    {
        const Hop& x = a.hops.Get(a.hops.GetLength() - 1);
        const Hop& y = b.hops.Get(b.hops.GetLength() - 1);
        if (x.ready != y.ready) return x.ready < y.ready;
        if (x.to != y.to) return x.to < y.to;
        return x.mode < y.mode;
    }
};

// Without resource constraints we can use the library search for the suffix.
// Keep every final window of the resulting route for alternative evaluators.
static void CompleteContacts(const SearchRequest& request, Plan prefix, const CandidateSink& consider)
{
    const auto& graph = request.network.graph;
    const auto first = prefix.hops.Get(0);
    auto rule = [&](View arc, double ready, const Hop* previous)
    {
        std::optional<Transition<Hop>> best;
        if (Allowed(request, arc, prefix))
            Options(request, arc, ready, previous ? previous : &first, false,
                    [&](Hop hop)
                    {
                        if (!best || hop.ready < best->ready)
                            best = Transition<Hop>{hop.tx.begin, hop.ready, hop};
                    });
        return best;
    };
    auto path = FindEarliestArrival<Hop>(graph, first.to, request.job.destination, first.ready, rule);
    if (path.status != SearchStatus::Found) return;
    for (std::size_t i = 0; i + 1 < path.steps.GetLength(); ++i)
        prefix.hops.Append(path.steps.Get(i)->transition.data);
    const auto& last = path.steps.Get(path.steps.GetLength() - 1);
    const auto& previous = prefix.hops.Get(prefix.hops.GetLength() - 1);
    graph.ForEachOutgoing(
        last->from,
        [&](View arc)
        {
            if (arc.id != last->id) return;
            Options(request, arc, previous.ready, &previous, false,
                    [&](Hop hop)
                    {
                        Plan candidate = prefix;
                        candidate.hops.Append(hop);
                        consider(std::move(candidate));
                    });
        },
        ArcFilter::All);
}

static void Temporal(const SearchRequest& request, const CandidateSink& consider, bool resources)
{
    auto& graph = request.network.graph;
    BinaryHeap<Plan, Earlier> directions, alternatives;
    auto expand = [&](const Plan& prefix)
    {
        const Hop* previous = prefix.hops.GetLength() ? &prefix.hops.Get(prefix.hops.GetLength() - 1) : nullptr;
        Address current = previous ? previous->to : request.origin;
        double ready = previous ? previous->ready : request.now;
        graph.ForEachOutgoing(
            *graph.FindVertexIndex(current),
            [&](View arc)
            {
                if (!Allowed(request, arc, prefix)) return;
                std::optional<Plan> first;
                Options(request, arc, ready, previous, resources,
                        [&](Hop hop)
                        {
                            Plan candidate = prefix;
                            candidate.hops.Append(hop);
                            if (hop.to == request.job.destination)
                            {
                                consider(std::move(candidate));
                                return;
                            }
                            // Give each first neighbour a turn before another mode consumes the budget.
                            if (!previous)
                            {
                                if (!first)
                                {
                                    first = std::move(candidate);
                                    return;
                                }
                                if (Earlier{}(candidate, *first)) std::swap(candidate, *first);
                            }
                            alternatives.Push(std::move(candidate));
                        });
                if (first) directions.Push(std::move(*first));
            },
            ArcFilter::All);
    };

    expand({});
    int remaining = request.budget;
    while (!directions.IsEmpty() || !alternatives.IsEmpty())
    {
        if (remaining <= 0)
        {
            request.diagnostics.truncated = true;
            break;
        }
        --remaining;
        auto prefix = directions.IsEmpty() ? alternatives.Pop() : directions.Pop();
        if (resources)
            expand(prefix);
        else
            CompleteContacts(request, std::move(prefix), consider);
    }
}

static void ResourceSearch(const SearchRequest& request, const CandidateSink& consider)
{
    Temporal(request, consider, true);
}

static void ContactSearch(const SearchRequest& request, const CandidateSink& consider)
{
    Temporal(request, consider, false);
}

static std::string Deadline(const PlanningContext&, const Job& job, const Plan& plan, double)
{
    return plan.hops.Get(plan.hops.GetLength() - 1).ready > job.request.deadline ? "Позже срока" : "";
}
static double Time(const Plan& plan, double)
{
    return plan.seconds;
}
static double Risk(const Plan& plan, double alpha)
{
    return plan.seconds + alpha * (1 - plan.probability);
}
const ArraySequence<RoutingStrategy>& Strategies()
{
    static const RoutingStrategy presets[] = {
        {"snapshot", "Текущие каналы", Snapshot, {Deadline}, Time, false},
        {"contacts", "Окна контактов", ContactSearch, {Deadline}, Time, false},
        {"resources", "Окна и ресурсы", ResourceSearch, {Deadline}, Time, false},
        {"risk", "Риск всего пути", ResourceSearch, {Deadline}, Risk, true}};
    static const ArraySequence<RoutingStrategy> registry(presets, std::size(presets));
    return registry;
}
const RoutingStrategy& StrategyById(const std::string& id)
{
    for (auto& strategy : Strategies())
        if (strategy.id == id) return strategy;
    throw std::invalid_argument("Неизвестная стратегия");
}
Choice Decide(const PlanningContext& context, const Job& job, Address origin, double now, const Policy& policy)
{
    return Decide(context, job, origin, now, policy, StrategyById(policy.strategy));
}

Choice Decide(const PlanningContext& context, const Job& job, Address origin, double now, const Policy& policy,
              const RoutingStrategy& strategy)
{
    const auto& graph = context.graph;
    Graph::ReadGuard guard(graph);
    auto goal = job.destination;
    Choice result;
    result.reason = "Нет пути в прогнозе";
    if (!graph.ContainsVertex(goal) || !graph.ContainsVertex(origin) || goal == origin) return result;
    double end = std::min({now + context.horizon, context.world.Limit(), job.request.expires});
    double bits = 8. * job.Size();
    double best = INFINITY;
    auto consider = [&](Plan plan)
    {
        auto& steps = plan.hops;
        plan.seconds = steps.Get(steps.GetLength() - 1).ready - now;
        for (auto validate : strategy.validators)
        {
            plan.rejection = validate(context, job, plan, now);
            if (!plan.rejection.empty()) break;
        }
        plan.probability = Probability(context, plan, now, bits, policy.firstOnly);
        plan.score = strategy.evaluate(plan, policy.alpha);
        if (plan.rejection.empty() && plan.score < best)
        {
            best = plan.score;
            result.status = PlanningStatus::Found;
            result.selected = int(result.alternatives.GetLength());
            result.reason = steps.Get(0).tx.begin > now ? "Ожидание окна"
                            : strategy.usesRisk         ? "Минимальная оценка J"
                                                        : "Раннее прибытие";
        }
        else if (result.selected < 0 && !plan.rejection.empty())
            result.reason = plan.rejection;
        result.alternatives.Append(std::move(plan));
    };
    SearchDiagnostics diagnostics;
    strategy.search({context, job, origin, now, end, policy.maxSearches, diagnostics}, consider);
    result.truncated = diagnostics.truncated;
    if (result.selected < 0)
    {
        if (result.truncated)
        {
            result.status = PlanningStatus::SearchLimitReached;
            result.reason = "Исчерпан бюджет поиска";
        }
        else if (result.alternatives.GetLength())
            result.status = PlanningStatus::DeadlineExceeded;
        else if (diagnostics.failure != Constraint::None)
        {
            result.status = PlanningStatus::ResourceLimit;
            result.reason = TransferRules::Reason(diagnostics.failure);
        }
    }
    return result;
}
} // namespace solar
