#include "Network.hpp"
namespace solar
{
constexpr double PowerStep = 120;
double PowerModel::Generation(const Network& net, Address id, double t)
{
    auto& station = net.Get(id);
    if (!net.Environment().Exists(station.site.body, t) || net.Failed(id, t, Hazard::Power)) return 0;
    if (!station.settings.area) return station.settings.independent;
    auto p = net.Environment().Position(station.site, t);
    double r = p.Length() / AU;
    return station.settings.independent + 1361 * station.settings.area * station.settings.efficiency *
                                              net.Environment().Sunlight(p, t, station.site.body) / (r * r);
}

double PowerModel::Charge(const Network& net, Address id, double energy, double start, double end, double load,
                          bool* ok)
{
    auto& station = net.Get(id);
    if (ok) *ok = station.settings.base + load <= station.settings.peak;
    // At capacity the independent supply alone may cover the entire idle interval.
    if (!ok && load == 0 && energy == station.settings.capacity &&
        station.settings.independent >= station.settings.base)
    {
        bool outage = false;
        for (const auto& event : net.EventsFrom(start))
            if (event.source.kind == Hazard::Power && event.start < end &&
                event.start + event.source.duration > start)
                outage = true;
        if (!outage && net.Environment().Exists(station.site.body, start) &&
            net.Environment().Exists(station.site.body, end))
            return energy;
    }
    for (double t = start; t < end;)
    {
        double next = std::min(t + PowerStep, end);
        for (auto& e : net.EventsFrom(start))
            if (e.source.kind == Hazard::Power)
                for (double edge : {e.start, e.start + e.source.duration})
                    if (edge > t) next = std::min(next, edge);
        double mid = (t + next) * .5;
        energy += (Generation(net, id, mid) - station.settings.base - load) * (next - t);
        if (ok && (energy < 0 || net.Failed(id, mid, Hazard::Power))) *ok = false;
        energy = std::clamp(energy, 0., station.settings.capacity);
        t = next;
    }
    return energy;
}

} // namespace solar
