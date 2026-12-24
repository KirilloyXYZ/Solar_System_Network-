#include "Network.hpp"
namespace solar
{
void ContactForecast::Configure(double duration, double step)
{
    if (!(duration > 0 && step > 0 && std::isfinite(duration + step)))
        throw std::invalid_argument("Интервал прогноза");
    sample = step;
    horizon = duration;
    Invalidate();
}
double ContactForecast::NextProbe(const Network& net, Address from, Address to, double start, double end,
                                  Phase phase) const
{
    double next = std::min(end, start + sample);
    const auto x = net.Get(from).site, y = net.Get(to).site;
    const auto& world = net.Environment();
    const bool receiving = phase == Phase::Receive;
    std::optional<Ray> ray;
    if (net.HasStorm() && world.Exists(x.body, start) && world.Exists(y.body, start))
    {
        ray = world.Signal(x, y, start, receiving);
    }
    for (const auto& e : net.EventsFrom(start, ray ? &*ray : nullptr))
        for (double edge : {e.start, e.start + e.source.duration})
        {
            if (edge > start) next = std::min(next, edge);
            if (!ray || e.source.kind != Hazard::Storm || edge >= next) { continue; }
            for (bool plasma : {false, true})
            {
                auto arrived = [&](double t)
                {
                    auto signal = t == start ? *ray : world.Signal(x, y, t, receiving);
                    return t - edge >= StormDelay(signal.source, signal.destination, plasma);
                };
                if (arrived(start) || !arrived(next)) continue;
                double lo = start, hi = next;
                while (hi - lo > 1e-6)
                {
                    double mid = (lo + hi) * .5;
                    if (arrived(mid))
                        hi = mid;
                    else
                        lo = mid;
                }
                next = hi;
            }
        }
    if (next <= start && end > start) throw std::logic_error("Слишком малый шаг прогноза");
    return world.OccultationProbe(x, y, start, next, receiving);
}

bool ContactForecast::Valid(const Channel& c, double now) const
{
    return c.generation == generation && c.begin <= now && c.until >= now + horizon;
}

Channel ContactForecast::Extend(const Network& net, Address from, Address to, const Channel& previous,
                                double now, bool full, Clock::time_point deadline) const
{
    const bool resume = Valid(previous, now);
    Channel out;
    out.generation = generation;
    out.begin = resume ? previous.begin : now;
    out.until = resume ? previous.until : now + 1.5 * horizon;
    double start = resume ? previous.through : now;
    const double target = full ? out.until : std::min(now + IdleStep, out.until);

    // Every mode sees the same geometric probes. Stop only on the original grid,
    // so an idle prefix followed by planning gives exactly the same boundaries.
    ArraySequence<double> times;
    out.through = start;
    while (out.through < target)
    {
        out.through = NextProbe(net, from, to, out.through, out.until);
        times.Append(out.through);
        // A cold first link can also be integrating the spacecraft trajectories.
        if (times.GetLength() % 256 == 0 && deadline != Clock::time_point::max() && Clock::now() >= deadline)
            break;
    }
    std::size_t old = 0;
    for (int mode = 0; mode < net.ModeCount(); ++mode)
    {
        auto last = net.Link(from, to, mode, start, Phase::Transmit);
        double open = start;
        while (resume && old < previous.contacts.GetLength() && previous.contacts.Get(old).mode == mode)
        {
            const auto& window = previous.contacts.Get(old++);
            if (last.usable && window.time.end == start)
                open = window.time.begin;
            else
                out.contacts.Append(window);
        }
        double t = start;
        for (double next : times)
        {
            auto r = net.Link(from, to, mode, next, Phase::Transmit);
            if (last.usable != r.usable)
            {
                double lo = t, hi = next;
                while (hi - lo > .02)
                {
                    double mid = (lo + hi) / 2;
                    if (net.Link(from, to, mode, mid, Phase::Transmit).usable == last.usable)
                        lo = mid;
                    else
                        hi = mid;
                }
                if (last.usable)
                    out.contacts.Append({mode, {open, hi}});
                else
                    open = hi;
            }
            last = r;
            t = next;
        }
        if (last.usable) out.contacts.Append({mode, {open, t}});
    }
    return out;
}

void ContactForecast::Update(const Network& net, Graph& graph, double now) const
{
    for (const auto& station : net.Stations())
        graph.SetVertexActive(station.id, net.Online(station.id, now) && station.state.charge > 0);
    for (std::size_t i = 0; i < graph.GetVertexCount(); ++i)
        for (std::size_t j = 0; j < graph.GetOutgoingCount(i); ++j)
        {
            auto arc = graph.GetOutgoing(i, j);
            auto from = graph.GetVertexKey(i), to = graph.GetVertexKey(arc.to);
            bool active = false;
            if (arc.Data().enabled && graph.IsVertexActive(from) && graph.IsVertexActive(to))
                for (int mode = 0; mode < net.ModeCount() && !active; ++mode)
                    active = net.Link(from, to, mode, now).usable;
            graph.UpdateOutgoing(i, j, active, {});
        }
}

bool ContactForecast::Prepare(const Network& net, Graph& graph, double now, bool full,
                              Clock::time_point deadline) const
{
    for (std::size_t i = 0; i < graph.GetVertexCount(); ++i)
        for (std::size_t j = 0; j < graph.GetOutgoingCount(i); ++j)
        {
            auto arc = graph.GetOutgoing(i, j);
            const auto& c = arc.Data();
            if (!c.enabled ||
                (Valid(c, now) && c.through >= (full ? c.until : std::min(now + IdleStep, c.until))))
                continue;
            auto profile =
                Extend(net, graph.GetVertexKey(i), graph.GetVertexKey(arc.to), c, now, full, deadline);
            graph.UpdateOutgoing(i, j, arc.active, std::move(profile));
            if (deadline != Clock::time_point::max() && Clock::now() >= deadline) return false;
        }
    return true;
}

const Channel& ContactForecast::Inspect(const Network& net, const Graph& graph, Address from, Address to,
                                        double now, Clock::time_point deadline)
{
    const auto& c = graph.GetArcData(from, to);
    if (!c.enabled || (Valid(c, now) && c.through == c.until)) return c;
    // Opening an inspector must never choose the sampling grid for a future decision.
    auto id = graph.GetArcId(from, to);
    const bool reuse = id == previewId && Valid(preview, now) && (!Valid(c, now) || preview.begin == c.begin);
    if (!reuse || preview.through < preview.until)
    {
        preview = Extend(net, from, to, reuse ? preview : c, now, true, deadline);
        previewId = id;
    }
    return preview;
}

bool ContactForecast::CanUse(const Network& net, Address from, Address to, int mode, Interval span,
                             Phase phase) const
{
    if (!(span.begin >= 0 && span.end >= span.begin && std::isfinite(span.end))) return false;
    // An outage at the end of a half-open interval leaves the last byte intact.
    for (double t = span.begin; t < span.end;)
    {
        if (!net.Link(from, to, mode, t, phase).usable) return false;
        double next = NextProbe(net, from, to, t, span.end, phase);
        if (!net.Link(from, to, mode, std::nextafter(next, t), phase).usable) return false;
        t = next;
    }
    return true;
}

} // namespace solar
