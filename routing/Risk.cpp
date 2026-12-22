#include "Planner.hpp"

namespace solar
{
double UnionDuration(ArraySequence<Interval> intervals)
{
    if (!intervals.GetLength()) return 0;
    std::sort(intervals.begin(), intervals.end(), [](auto x, auto y) { return x.begin < y.begin; });
    double length = 0, end = -INFINITY;
    for (auto i : intervals)
    {
        length += std::max(0., i.end - std::max(i.begin, end));
        end = std::max(end, i.end);
    }
    return length;
}

double Probability(const PlanningContext& context, const Plan& plan, double now, double bits, bool firstOnly)
{
    double logP = 0;
    for (auto& hop : plan.hops)
    {
        logP += (hop.frameBytes ? 8. * hop.frameBytes : bits) * std::log1p(-hop.ber);
        if (firstOnly) break;
    }
    for (auto& source : context.sources)
    {
        if (!context.automatic || !source.perDay || !source.strength) continue;
        ArraySequence<Interval> danger;
        for (auto& hop : plan.hops)
        {
            auto sender = context.Get(hop.from), receiver = context.Get(hop.to);
            for (Address site : {hop.from, hop.to})
            {
                Interval action = site == hop.from ? hop.tx : hop.rx;
                double t = action.begin;
                auto add = [&](double lag, double duration)
                {
                    double begin = std::max(now, action.begin - duration - lag);
                    if (begin < action.end - lag) danger.Append({begin, action.end - lag});
                };
                if (source.kind == Hazard::Power || source.kind == Hazard::Terminal)
                {
                    if (context.Affects(source, site, t)) add(0, source.duration);
                    continue;
                }
                if (!context.Affects(source, hop.from, t, hop.mode) &&
                    !context.Affects(source, hop.to, t, hop.mode))
                    continue;
                Vec a = context.world.Position(sender.site, t), b = context.world.Position(receiver.site, t);
                auto breaks = [&](double loss)
                {
                    return !EvaluateRadio(context.GetMode(hop.mode), sender.gain + receiver.gain,
                                          receiver.noiseK, (a - b).Length(), loss * source.strength)
                                .usable;
                };
                if (source.kind == Hazard::Noise)
                {
                    if (breaks(60)) add(0, source.duration);
                    continue;
                }
                double light = StormDelay(a, b, false), plasma = StormDelay(a, b, true);
                if (breaks(35)) add(light, source.duration);
                if (breaks(20)) add(plasma, source.duration);
                double overlap = source.duration - std::abs(light - plasma);
                if (overlap > 0 && breaks(55)) add(std::max(light, plasma), overlap);
            }
            if (firstOnly) break;
        }
        logP -= source.perDay / Day * UnionDuration(std::move(danger));
    }
    return exp(logP);
}

} // namespace solar
