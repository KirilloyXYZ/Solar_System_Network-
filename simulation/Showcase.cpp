#include "Showcase.hpp"

namespace solar::Showcase
{
std::unique_ptr<Simulator> Create(bool interactive)
{
    auto sim = std::make_unique<Simulator>(Config{}, false);
    sim->SetAutomatic(false);
    auto& net = sim->EditNetwork();
    // Only specify the initial geometry. Visibility and route changes follow from motion.
    auto relay = [&](const char* name, Orbit orbit)
    {
        int ship = net.AddOrbiter(name, orbit);
        net.Add(name, {ship}, false);
    };
    net.Add("Земля · Центр", {3, 165}, false);
    relay("Орбита Земли", {3, 42164, 165});
    net.Add("Луна · База", {9, -75}, false);
    relay("Орбита Луны", {9, 7000, -105});
    net.Add("Марс · База", {4, 12}, false);
    relay("Орбита Марса", {4, 20428, 12});
    if (interactive)
    {
        net.Add("Фобос · Пост", {10, -135}, false);
        net.Add("Церера · Зонд", {16, -117}, false);
    }
    for (const auto& station : net.Stations())
    {
        auto settings = station.settings;
        settings.science = station.site.body < Natural;
        settings.reportTo = Earth;
        if (station.id == Ceres) settings.relay = false;
        if (!interactive && station.id == Moon) settings.every = 7200;
        if (station.id == MoonRelay) settings.bands.Get(0) = false;
        if (!settings.science)
        {
            settings.independent = 1;
            settings.area = .05;
        }
        net.ConfigureStation(station.id, settings, 900000);
    }
    auto both = [&](Address a, Address b)
    {
        net.Connect(a, b, true);
        net.Connect(b, a, true);
    };
    both(Earth, EarthRelay);
    both(Earth, MoonRelay);
    both(EarthRelay, MarsRelay);
    both(MoonRelay, MarsRelay);
    both(MarsRelay, Mars);
    both(Moon, MoonRelay);
    net.Connect(Moon, Earth, true);
    if (interactive)
    {
        both(EarthRelay, Phobos);
        both(Phobos, MarsRelay);
        both(Phobos, Mars);
        both(EarthRelay, Ceres);
        both(MarsRelay, Ceres);
    }
    for (int i = 1; i < 4; ++i)
    {
        auto source = net.Sources()[i];
        source.target = EarthRelay;
        source.strength = 2;
        sim->ConfigureSource(i, source);
    }
    sim->ImportFile(Earth, "flight.txt", "Earth - Moon - Mars\n");
    return sim;
}

Id RequestImage(Simulator& sim)
{
    Request request;
    request.client = Earth;
    request.worker = Mars;
    request.target = 4;
    request.science = Kind::Camera;
    return sim.Submit(request);
}

bool InterruptRelay(Simulator& sim, Id task)
{
    const auto& active = sim.Active();
    if (!active || active->job.request.id != task || active->job.kind != Kind::Command ||
        active->actor != Earth || active->hop.to != EarthRelay ||
        sim.Now() < active->hop.tx.end || sim.Now() >= active->hop.rx.begin || !active->emitted)
        return false;
    sim.Trigger({Hazard::Terminal, 0, 1800, 1, EarthRelay});
    return true;
}
} // namespace solar::Showcase
