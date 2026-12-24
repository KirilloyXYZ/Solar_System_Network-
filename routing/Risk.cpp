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

static void AddExposure(const PlanningContext& context, const Source& source, const Hop& hop,
                        Address site, double now, ArraySequence<Interval>& danger)
{
    Interval action = site == hop.from ? hop.tx : hop.rx;
    double t = action.begin;
    auto add = [&](double lag, double duration)
    {
        double begin = std::max(now, action.begin - duration - lag);
        if (begin < action.end - lag) { danger.Append({begin, action.end - lag}); }
    };
    if (source.kind == Hazard::Power || source.kind == Hazard::Terminal)
    {
        if (context.Affects(source, site, t)) { add(0, source.duration); }
        return;
    }
    if (!context.Affects(source, hop.from, t, hop.mode) &&
        !context.Affects(source, hop.to, t, hop.mode))
    {
        return;
    }
    auto sender = context.Get(hop.from), receiver = context.Get(hop.to);
    auto ray = context.world.Signal(sender.site, receiver.site, t, site == hop.to);
    double currentLoss = context.Loss(hop, t, ray);
    auto breaks = [&](double extra)
    {
        double loss = currentLoss + extra * source.strength;
        auto radio = EvaluateRadio(context.GetMode(hop.mode), sender.gain + receiver.gain,
                                   receiver.noiseK, (ray.source - ray.destination).Length(), loss);
        return !radio.usable;
    };
    if (source.kind == Hazard::Noise)
    {
        if (breaks(RadioModel::NoiseDb)) { add(0, source.duration); }
        return;
    }
    double light = StormDelay(ray.source, ray.destination, false);
    double plasma = StormDelay(ray.source, ray.destination, true);
    if (breaks(RadioModel::LightDb)) { add(light, source.duration); }
    if (breaks(RadioModel::PlasmaDb)) { add(plasma, source.duration); }
    double overlap = source.duration - std::abs(light - plasma);
    if (overlap > 0 && breaks(RadioModel::LightDb + RadioModel::PlasmaDb))
    {
        add(std::max(light, plasma), overlap);
    }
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
            AddExposure(context, source, hop, hop.from, now, danger);
            AddExposure(context, source, hop, hop.to, now, danger);
            if (firstOnly) break;
        }
        logP -= source.perDay / Day * UnionDuration(std::move(danger));
    }
    return exp(logP);
}

} // namespace solar
