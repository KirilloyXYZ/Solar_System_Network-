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
double ContactForecast::NextProbe(const Network& net, Address from, Address to, double start, double end) const
{
    double next = std::min(end, start + sample);
    const auto x = net.Get(from).site, y = net.Get(to).site;
    for (const auto& e : net.Events())
        for (double edge : {e.start, e.start + e.source.duration})
        {
            if (edge > start) next = std::min(next, edge);
            if (e.source.kind != Hazard::Storm || edge >= next || !net.Environment().Exists(x.body, start) ||
                !net.Environment().Exists(y.body, start))
                continue;
            for (bool plasma : {false, true})
            {
                auto arrived = [&](double t)
                {
                    return t - edge >= StormDelay(net.Environment().Position(x, t),
                                                  net.Environment().Position(y, t), plasma);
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
    return net.Environment().OccultationProbe(x, y, start, next);
}

Channel ContactForecast::Profile(const Network& net, Address from, Address to, double now, double end) const
{
    Channel out;
    for (int mode = 0; mode < net.ModeCount(); ++mode)
    {
        auto last = net.Link(from, to, mode, now, Phase::Transmit);
        double open = now;
        for (double t = now; t < end;)
        {
            double next = NextProbe(net, from, to, t, end);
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
                    out.contacts.Append({mode, {open, hi}, last.delay, last.ber});
                else
                    open = hi;
            }
            if (r.usable && next == end) out.contacts.Append({mode, {open, end}, r.delay, r.ber});
            last = r;
            t = next;
        }
    }
    return out;
}

void ContactForecast::Update(const Network& net, Graph& graph, double now)
{
    // Cache a margin so a later decision can reuse the full forecast horizon.
    const double required = std::min(now + horizon, net.Environment().Limit());
    const bool rebuild = now < cachedAt || validUntil < required;
    const double end = std::min(required + horizon * .5, net.Environment().Limit());
    for (auto& station : net.Stations())
        graph.SetVertexActive(station.id, net.Online(station.id, now) && station.state.charge > 0);
    for (std::size_t i = 0; i < graph.GetVertexCount(); ++i)
        for (std::size_t j = 0; j < graph.GetOutgoingCount(i); ++j)
        {
            auto arc = graph.GetOutgoing(i, j);
            auto from = graph.GetVertexKey(i), to = graph.GetVertexKey(arc.to);
            bool enabled = arc.Data().enabled;
            bool active = false;
            if (enabled && graph.IsVertexActive(from) && graph.IsVertexActive(to))
                for (int mode = 0; mode < net.ModeCount() && !active; ++mode)
                    active = net.Link(from, to, mode, now).usable;
            std::optional<Channel> profile;
            if (enabled && rebuild) profile = Profile(net, from, to, now, end);
            graph.UpdateOutgoing(i, j, active, std::move(profile));
        }
    if (rebuild)
    {
        validUntil = end;
        cachedAt = now;
    }
}

bool ContactForecast::CanUse(const Network& net, Address from, Address to, int mode, Interval span,
                             Phase phase) const
{
    if (!(span.begin >= 0 && span.end >= span.begin && span.end <= net.Environment().Limit())) return false;
    // An outage at the end of a half-open interval leaves the last byte intact.
    for (double t = span.begin; t < span.end;)
    {
        if (!net.Link(from, to, mode, t, phase).usable) return false;
        double next = NextProbe(net, from, to, t, span.end);
        if (!net.Link(from, to, mode, std::nextafter(next, t), phase).usable) return false;
        t = next;
    }
    return true;
}

} // namespace solar
