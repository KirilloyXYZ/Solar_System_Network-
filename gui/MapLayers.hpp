#pragma once
#include "../simulation/Executor.hpp"
#include <algorithm>

namespace mapview
{
struct Direction
{
    bool active = false, created = false;
    double margin = NAN;
    int blocker = -1;
    const char* reason = "";

    void Read(const solar::DirectionReport& d)
    {
        using namespace solar;
        active = d.active;
        created = d.arc != ArcState::Missing;
        blocker = -1;
        margin = d.best >= 0 ? d.modes.Get(d.best).marginDb : NAN;
        reason = !created ? "не создан" : d.arc == ArcState::Disabled ? "отключён" : "нет диапазона";
        if (d.arc != ArcState::Enabled) return;
        if (active || d.best >= 0)
        {
            reason = active ? "открыт" : "нет заряда";
            return;
        }
        for (auto& r : d.modes)
        {
            if (!r.txSupported || !r.rxSupported) continue;
            blocker = r.obstruction;
            auto terminal = r.sender != Terminal::Ready ? r.sender : r.receiver;
            reason = terminal == Terminal::Power      ? "отказ питания"
                     : terminal == Terminal::Disabled ? "станция выключена"
                     : terminal == Terminal::Missing  ? "аппарат недоступен"
                     : terminal == Terminal::Failed   ? "отказ терминала"
                     : r.obstruction >= 0             ? "перекрытие"
                     : r.noiseLoss > 0                ? "помеха"
                     : r.stormLoss > 0                ? "буря"
                     : r.coincident                   ? "совпадение"
                                                      : "мощность / BER";
            break;
        }
    }
};

struct Pair
{
    std::size_t a, b;
    bool forward, back, reciprocal;
};
class Links
{
    solar::Id version = 0;
    ArraySequence<Pair> pairs;
    bool all = false;

  public:
    const auto& Visible(const solar::Graph& g, bool includeClosed = false)
    {
        if (version == g.GetVersion() && all == includeClosed) return pairs;
        pairs.Clear();
        all = includeClosed;
        for (std::size_t i = 0; i < g.GetVertexCount(); ++i)
            for (std::size_t j = 0; j < g.GetOutgoingCount(i); ++j)
            {
                auto arc = g.GetOutgoing(i, j);
                if (!includeClosed && !g.Available(arc)) continue;
                auto a = g.GetVertexKey(i), b = g.GetVertexKey(arc.to);
                bool reciprocal = g.ContainsArc(b, a);
                bool back = reciprocal && g.IsArcActive(b, a) && g.IsVertexActive(a) && g.IsVertexActive(b);
                if (i > arc.to && (back || (includeClosed && reciprocal))) continue;
                pairs.Append({i, arc.to, g.Available(arc), back, reciprocal});
            }
        version = g.GetVersion();
        return pairs;
    }
};

struct Pulse
{
    float tail, front;
    bool receiving;
};
inline std::optional<Pulse> Signal(const solar::Attempt& a, double t)
{
    const auto& h = a.hop;
    if (a.job.Local() || a.rxStopped || t < h.tx.begin || t >= h.rx.end) return {};
    const double delay = h.rx.begin - h.tx.begin;
    if (delay <= 0) return {};
    double last = h.tx.end;
    if (a.txStopped)
    {
        if (!a.emitted || a.frame.empty()) return {};
        last = h.tx.begin + (h.tx.end - h.tx.begin) * a.emitted / a.frame.size();
        if (t >= last + delay) return {};
    }
    return Pulse{float(std::clamp((t - last) / delay, 0., 1.)),
                 float(std::clamp((t - h.tx.begin) / delay, 0., 1.)),
                 t >= h.rx.begin && a.received > 0 && !a.broken};
}
} // namespace mapview
