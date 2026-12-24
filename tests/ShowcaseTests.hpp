#pragma once
#include "../simulation/Showcase.hpp"
#include "NetworkFixture.hpp"
#include "../network/Science.hpp"

inline void TestDiagnostics()
{
    using namespace solar;
    auto model = std::make_unique<Network>();
    auto& n = *model;
    auto a = n.Add("A", {3, 0, 1000}), b = n.Add("B", {3, 1, 1000}), c = n.Add("C", {3, 180, 1000});
    auto fast = [&]() { return n.Describe(a, b).modes.Get(0); };
    auto graphVersion = n.Current().GetVersion();
    Check(n.Describe(a, c).modes.Get(0).obstruction == 3, "Blocking Earth");
    Check(fast().radio.usable && n.Current().GetVersion() == graphVersion, "Passive diagnosis");
    n.Connect(a, b, false);
    Check(n.Describe(a, b).arc == ArcState::Disabled && fast().radio.usable && !n.Describe(a, b).active &&
              n.Describe(b, a).active,
          "Disabled arc distinct from propagation");
    n.Disconnect(a, b);
    Check(n.Describe(a, b).arc == ArcState::Missing && fast().radio.usable, "Missing arc");
    n.Connect(a, b, true);
    auto settings = n.Get(b).settings;
    settings.bands.Get(0) = false;
    n.ConfigureStation(b, settings);
    Check(!fast().rxSupported && !n.Describe(b, a).modes.Get(0).txSupported && n.Describe(a, b).active,
          "Per band");
    settings.bands.Get(0) = true;
    settings.enabled = false;
    n.ConfigureStation(b, settings);
    Check(fast().receiver == Terminal::Disabled, "Switch");
    settings.enabled = true;
    settings.memory = 0;
    n.ConfigureStation(b, settings, 0);
    Check(!n.Describe(a, b).active && fast().radio.usable, "No charge");
    n.ConfigureStation(b, settings, 1000);
    Check(n.Describe(a, b).active, "Memory only affects transfer");
    NetworkFixture::AddEvent(n, {1, {Hazard::Terminal, 0, 5, 1, b}, 0});
    NetworkFixture::AddEvent(n, {2, {Hazard::Power, 0, 5, 1, a}, 5});
    NetworkFixture::AddEvent(n, {3, {Hazard::Noise, 0, 5, 5, a, 0}, 10});
    NetworkFixture::AddEvent(n, {4, {Hazard::Storm, 0, 900, 5}, 15});
    Check(fast().receiver == Terminal::Failed, "Terminal failure");
    n.Refresh(5);
    Check(fast().sender == Terminal::Power && fast().receiver == Terminal::Ready, "Power loss and recovery");
    n.Refresh(10);
    auto r = fast();
    Check(r.noiseLoss == 300 && r.berExceeded && r.rateExceeded && r.signal < r.minimumPower &&
              !r.radio.usable && n.Describe(a, b).modes.Get(1).radio.usable,
          "Noise and limits");
    n.Refresh(15);
    Check(fast().radio.usable && fast().stormLoss == 0, "Storm has propagation time");
    n.Refresh(600);
    Check(fast().stormLoss > 0 && !fast().radio.usable, "Storm arrival");
    n.Refresh(1600);
    Check(fast().radio.usable, "Storm ends");
    // The plasma reaches Earth after the source has long since stopped.
    const double plasma = 15 + AU / 800 + 400;
    n.Refresh(plasma);
    Check(fast().stormLoss == 100, "Late plasma was discarded");
    n.Refresh(plasma + 1200);
    Check(fast().stormLoss == 0, "Plasma outlived the trailing edge");
    Check(!n.Link(a, b, 0, 600).usable, "Historical queries must still see the storm");
}

inline void TestShowcase()
{
    using namespace solar;
    auto empty = std::make_unique<Simulator>(Config{}, false);
    empty->SetAutomatic(false);
    CheckThrows<std::runtime_error>([&] { empty->RunUntil(Day, 1); });
    empty->RunUntil(400 * Day);
    Check(empty->Now() == 400 * Day, "Long batch run without an implicit event budget");
    auto automatic = Showcase::Create(true);
    auto camera = automatic->Net().Get(Showcase::Ceres).settings;
    camera.observe = true;
    camera.watch = 1; // Mercury triggers a local panorama of Ceres.
    automatic->EditNetwork().ConfigureStation(Showcase::Ceres, camera);
    automatic->RunUntil(6);
    const auto& shotResult = automatic->Transport().Lookup(1);
    const auto& probe = automatic->Net().Get(Showcase::Ceres);
    auto image = probe.Find(shotResult.version);
    Check(shotResult.request.target == probe.site.body && image &&
              image->bytes == Camera(automatic->Net().Environment(), probe.site, probe.site.body,
                                     shotResult.executed),
          "Autonomous camera used the trigger as the subject");

    auto demo = Showcase::Create(true);
    Check(demo->Net().Current().GetVertexCount() == 8 && demo->Net().Current().GetArcCount() == 23,
          "Interactive demo");
    const auto& net8 = demo->Net();
    const auto& world = net8.Environment();
    const auto from = net8.Get(Showcase::Ceres).site, to = net8.Get(Showcase::EarthRelay).site;
    const double sent = 10800;
    auto ray = world.Signal(from, to, sent);
    auto arrival = sent + ray.Delay();
    auto reverse = world.Signal(from, to, arrival, true);
    Check(std::abs(reverse.emitted - sent) < 1e-6 && (reverse.source - ray.source).Length() < 1e-4,
          "Reconstruct emission from reception time");
    Check(net8.Link(8, 2, 0, sent, Phase::Transmit).usable &&
              net8.Link(8, 2, 0, arrival, Phase::Receive).usable &&
              !net8.Link(8, 2, 0, arrival, Phase::Transmit).usable,
          "Ceres rotates out of view after transmission");
    // Deimos crosses between two regular forecast samples in the first model day.
    auto inWindow = [&](double t)
    {
        for (const auto& window : net8.Topology().GetArcData(2, 6).contacts)
            if (window.mode == 0 && window.time.begin <= t && t < window.time.end) return true;
        return false;
    };
    Check(inWindow(56820) && !inWindow(56850) && inWindow(56880) && !net8.Link(2, 6, 0, 56850).usable,
          "Short Deimos transit in both forecast and current radio model");
    const auto solarTransit = world.Signal(to, from, 197 * Day + 18 * 3600 + 50 * 60);
    Check(world.Obstruction(solarTransit.source, solarTransit.destination, solarTransit.emitted, to.body,
                            from.body, solarTransit.Delay()) == 0,
          "Sun blocks Earth relay to Ceres");
    demo->RunUntil(Day);
    Check(demo->Transport().results.GetLength() == 0 && !demo->Net().AutomaticEvents(), "No forced missions");
    for (auto worker : {Showcase::Phobos, Showcase::Ceres})
    {
        auto run = Showcase::Create(true);
        Request request;
        request.client = Showcase::Earth;
        request.worker = worker;
        auto id = run->Submit(request);
        run->RunUntil(Day);
        const auto& result = run->Transport().Lookup(id);
        Check(std::isfinite(result.delivered) && std::isfinite(result.confirmed), "Extra station exchange");
    }
    // The first block leaves before Ceres sets. The next one takes the Mars relay.
    auto photo = Showcase::Create(true);
    photo->RunUntil(9000);
    Request shot;
    shot.client = Showcase::Earth;
    shot.worker = Showcase::Ceres;
    shot.target = from.body;
    shot.science = Kind::Camera;
    auto task = photo->Submit(shot);
    photo->RunUntil(31000);
    bool firstDirect = false, secondRelayed = false;
    for (const auto& op : photo->History())
        if (op.job.kind == Kind::Block && op.actor == shot.worker && !op.broken)
        {
            if (op.job.index == 0 && op.hop.to == Showcase::EarthRelay) firstDirect = true;
            if (op.job.index == 1 && op.hop.to == Showcase::MarsRelay) secondRelayed = true;
        }
    Check(firstDirect && secondRelayed && std::isfinite(photo->Transport().Lookup(task).confirmed),
          "Natural reroute during Ceres photo delivery");
    for (bool failure : {false, true})
    {
        auto sim = Showcase::Create();
        const auto& n = sim->Net();
        const auto& g = n.Topology();
        Check(g.GetVertexCount() == 6 && g.GetArcCount() == 13 && n.Describe(3, 1).active &&
                  !g.ContainsArc(1, 3) && n.Describe(1, 2).active && n.Describe(2, 1).active,
              "Sparse demo");
        for (std::size_t i = 0; i < 6; ++i)
            for (std::size_t j = 0; j < g.GetOutgoingCount(i); ++j)
            {
                auto arc = g.GetOutgoing(i, j);
                Check(g.Available(arc) && arc.Data().contacts.GetLength(), "Initial windows");
            }
        auto id = Showcase::RequestImage(*sim);
        sim->Step();
        Check(sim->Active() && sim->Active()->hop.to == 2, "Primary relay");
        Check(!Showcase::InterruptRelay(*sim, id), "No scripted failure before emission");
        sim->Step();
        Check(sim->Active()->emitted && !sim->Active()->received, "Frame in flight");
        if (failure)
        {
            Check(Showcase::InterruptRelay(*sim, id) && !n.Describe(1, 2).active && n.Describe(1, 4).active,
                  "Outage");
        }
        sim->RunUntil(7500);
        auto& history = sim->History();
        Check(history.Get(0).broken == failure && history.Get(1).hop.to == (failure ? 4 : 6), "Actual reroute");
        Check(n.Describe(1, 2).active && std::isfinite(sim->Transport().Lookup(id).delivered),
              "Delivered and recovered");
        bool ack = false, alternative = false;
        for (auto& op : history)
            if (op.job.kind == Kind::Ack && op.hop.to == 5 && !op.broken) ack = true;
        for (auto& e : sim->LogEntries())
            if (e.text.find("Найден обход") != std::string::npos) alternative = true;
        const auto& result = sim->Transport().Lookup(id);
        if (failure)
            Check(result.interrupted.hops.Get(0).to == 2 && result.retry.hops.Get(0).to == 4,
                  "Retain both plans");
        Check(ack && alternative == failure, "Actual feedback and truthful route log");
        auto& results = sim->Transport().results;
        Check(results.GetLength() == 2 && results.Get(1).request.worker == 3 &&
                  std::isfinite(results.Get(1).delivered),
              "Autonomous telemetry");
    }
    auto recovery = Showcase::Create();
    auto command = Showcase::RequestImage(*recovery);
    recovery->Step();
    recovery->Step();
    Check(Showcase::InterruptRelay(*recovery, command), "Recovery setup");
    while (recovery->Active()) { recovery->Step(); }
    double retry = recovery->Now() + 60;
    recovery->EditNetwork().Add("Extra", {3, 20}, false);
    recovery->SetPolicy(recovery->GetPolicy());
    recovery->RunUntil(retry);
    Check(!recovery->Active() && recovery->History().GetLength() == 1, "Edit cancelled failure delay");
    recovery->Step();
    Check(recovery->Active() && recovery->Active()->start == retry, "Missing scheduled retry");

    auto test = Showcase::Create();
    auto& net = test->EditNetwork();
    auto rock = net.Environment().At(3, 0);
    rock.p = rock.p + Vec{-23000, 5760};
    rock.v = rock.v + Vec{0, 5};
    int index = net.Launch("Rock", rock, 200, 0, true);
    net.Refresh(60);
    Check(net.Describe(1, 2).modes.Get(0).obstruction == index, "Physical asteroid obstruction");
    net.Refresh(95);
    Check(net.Describe(1, 2).active, "Link recovered after rock");
    auto noise = Showcase::Create();
    noise->Trigger(noise->Net().Sources()[1]);
    const auto& link = noise->Net().Describe(2, 6);
    Check(link.active && !link.modes.Get(0).radio.usable && link.modes.Get(1).radio.usable,
          "A single jammed band does not close the arc");
    Check(link.best == 1 && link.modes.Get(1).marginDb >= 0 && link.modes.Get(0).marginDb < 0,
          "Margin and mode");
    noise->RunUntil(360);
    Check(noise->Net().Describe(2, 6).modes.Get(0).radio.usable, "Fast mode restored");
    auto orbit = Showcase::Create();
    orbit->RunUntil(1800);
    double charged = orbit->Net().Get(4).state.charge;
    orbit->RunUntil(10000);
    double low = orbit->Net().Get(4).state.charge;
    orbit->RunUntil(32800);
    Check(charged > low && orbit->Net().Get(4).state.charge > low, "Lunar relay power cycle");
    const auto& lunar = orbit->Net().Describe(3, 4);
    Check(!lunar.active && lunar.modes.Get(1).obstruction == 9, "Lunar occultation");
    auto files = Showcase::Create();
    auto id = files->SendFile(1, 5, files->Net().Get(1).files.Get(0).id, Day);
    files->RunUntil(3600);
    Check(std::isfinite(files->Transport().Lookup(id).delivered), "Demo file delivery");
}
