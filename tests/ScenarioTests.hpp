#pragma once
#include "GraphTests.hpp"
#include "NetworkFixture.hpp"
#include "../simulation/Simulator.hpp"

namespace scenario_tests
{
using namespace solar;

inline auto Chain(int count)
{
    Config config;
    config.rate = 0;
    auto sim = std::make_unique<Simulator>(config, false);
    auto& net = sim->EditNetwork();
    net.SetForecast(100);
    for (int id = 1; id <= count; ++id)
    {
        net.Add(std::to_string(id), {3, double(id), 1000}, false);
        if (id > 1) net.Connect(id - 1, id, true);
    }
    return sim;
}

inline Job Command(Address destination)
{
    Job job;
    job.destination = destination;
    job.request.expires = 200;
    return job;
}

inline void CheckRelayCharge()
{
    auto sim = Chain(4);
    auto& net = sim->EditNetwork();
    auto fast = net.GetMode(0), slow = net.GetMode(1);
    fast.receive = 100;
    slow.receive = 1;
    net.ConfigureMode(0, fast);
    net.ConfigureMode(1, slow);
    auto relay = net.Get(3).settings;
    relay.area = relay.independent = relay.base = 0;
    net.ConfigureStation(3, relay, .12);
    for (bool fastEnabled : {true, false})
    {
        auto settings = net.Get(2).settings;
        settings.bands.Get(0) = fastEnabled;
        net.ConfigureStation(2, settings);
        for (auto strategy : {"resources", "risk"})
        {
            Policy policy;
            policy.strategy = strategy;
            auto choice = Decide(net, Command(4), 1, 0, policy);
            Check(choice.selected >= 0 && choice.alternatives.Get(choice.selected).hops.Get(1).mode == 1,
                  "Economical reception preserves relay charge");
        }
    }
}

inline void CheckForecast()
{
    auto sim = Chain(2);
    auto& net = sim->EditNetwork();
    for (int id : {0, 1})
    {
        auto mode = net.GetMode(id);
        mode.rate = id ? 500 : 1000;
        net.ConfigureMode(id, mode);
    }
    net.Refresh(0);
    net.Refresh(40);
    Job job = Command(2);
    job.kind = Kind::Block;
    job.bytes.assign(8652, 'a');
    auto cached = Decide(net, job, 1, 40, {});
    net.Invalidate();
    auto fresh = Decide(net, job, 1, 40, {});
    Check(cached.selected >= 0 && fresh.selected >= 0 &&
              cached.alternatives.Get(cached.selected).seconds ==
                  fresh.alternatives.Get(fresh.selected).seconds,
          "Cache covers the full rolling horizon");
    auto a = net.Get(1).settings;
    a.enabled = false;
    net.ConfigureStation(1, a);
    Check(!IsReachable(net.Topology(), 1, 2), "Topology reflects station edits without manual refresh");
}

inline void SameWindows(const Channel& a, const Channel& b)
{
    Check(a.contacts.GetLength() == b.contacts.GetLength(), "Contact count");
    for (std::size_t i = 0; i < a.contacts.GetLength(); ++i)
    {
        const auto& x = a.contacts.Get(i);
        const auto& y = b.contacts.Get(i);
        Check(x.mode == y.mode && x.time.begin == y.time.begin && x.time.end == y.time.end,
              "Incremental contact profile differs");
    }
}

inline void CheckEdits()
{
    auto sim = Chain(3);
    auto& n = sim->EditNetwork();
    n.Refresh(0);
    n.Refresh(10);
    auto start = [&](int a, int b) { return n.Topology().GetArcData(a, b).begin; };
    auto added = n.Add("New", {3, 5, 1000});
    Check(n.Current().GetArcData(1, added).until < 0, "A map read must not build windows");
    Check(n.Inspect(1, added).until >= 110 && n.Current().GetArcData(1, added).until < 0,
          "Inspector is independent of scheduling");
    Check(start(1, 2) == 0 && start(1, added) == 10 && start(added, 1) == 10, "Selective addition");
    n.Remove(added);
    Check(start(1, 2) == 0 && start(2, 3) == 0, "Removal keeps surviving windows");
    auto a = n.Get(1).settings;
    a.memory += 100;
    n.ConfigureStation(1, a);
    Check(start(1, 2) == 0, "Storage has no effect on radio windows");
    a.bands.Get(0) = false;
    n.ConfigureStation(1, a);
    Check(start(1, 2) == 10 && start(2, 3) == 0, "Only affected links are rebuilt");
    for (const auto& window : n.Topology().GetArcData(1, 2).contacts)
        Check(window.mode != 0, "Disabled band");
    n.Refresh(20);
    n.Connect(1, 2, false);
    Check(!n.Current().IsArcActive(1, 2) && !n.Inspect(1, 2).contacts.GetLength(), "Disabled link");
    n.Connect(1, 2, true);
    Check(start(1, 2) == 20 && start(2, 3) == 0, "Reconnected link");
    n.Refresh(30);
    NetworkFixture::AddEvent(n, {1, {Hazard::Terminal, 0, 20, 1, 2}, 30});
    Check(start(2, 3) == 30 && !n.Current().IsArcActive(2, 3), "Event invalidates affected forecasts");
    for (const auto& w : n.Topology().GetArcData(2, 3).contacts)
        Check(w.time.begin >= 50, "Outage in forecast");
    auto cached = n.Topology().GetArcData(2, 3);
    n.Invalidate();
    SameWindows(cached, n.Topology().GetArcData(2, 3));
}

inline void CheckPlayback()
{
    using Clock = std::chrono::steady_clock;
    Config config;
    config.rate = 0;
    auto idle = std::make_unique<Simulator>(config);
    auto full = std::make_unique<Simulator>(config);
    full->Net().Topology();
    const auto& preview = idle->Net().Inspect(1, 2, Clock::time_point::min());
    Check(preview.through < preview.until, "Yield while previewing a link");
    SameWindows(idle->Net().Inspect(1, 2), full->Net().Topology().GetArcData(1, 2));
    for (int i = 0; i < 14; ++i)
    {
        idle->Step();
        full->Step();
        Check(idle->Now() == full->Now(), "Lazy forecast changed an idle event");
    }
    for (const auto& a : idle->Net().Stations())
        for (const auto& b : idle->Net().Stations())
            if (a.id != b.id)
                SameWindows(idle->Net().Topology().GetArcData(a.id, b.id),
                            full->Net().Topology().GetArcData(a.id, b.id));

    auto play = [](double speed, bool yield)
    {
        auto sim = std::make_unique<Simulator>();
        auto source = sim->Net().Sources()[1];
        source.perDay = 240;
        source.strength = .01;
        sim->ConfigureSource(1, source);
        Request r;
        r.client = 1;
        r.worker = 2;
        sim->Submit(r);
        Playback playback;
        for (int frames = 0; playback.Time() < 5000 && frames < 12000; ++frames)
        {
            auto deadline = yield ? Clock::time_point::min() : Clock::time_point::max();
            playback.Tick(*sim, std::min(5000., playback.Time() + speed / 60), deadline);
            if (yield) sim->Net().Inspect(1, 2);
        }
        Check(playback.Time() == 5000, "Playback must make progress");
        playback.Sync(*sim);
        return sim;
    };
    auto slow = play(600, false), fast = play(50000, true);
    Check(slow->Now() == fast->Now() && slow->Net().Events().GetLength() > 0 &&
              slow->Net().Events().GetLength() == fast->Net().Events().GetLength(),
          "Seeded event count");
    for (std::size_t i = 0; i < slow->Net().Events().GetLength(); ++i)
        Check(slow->Net().Events().Get(i).start == fast->Net().Events().Get(i).start, "Seeded event time");
    const auto& a = slow->Transport();
    const auto& b = fast->Transport();
    Check(std::isfinite(a.Lookup(1).delivered) && a.Lookup(1).delivered == b.Lookup(1).delivered &&
              a.metrics.frames == b.metrics.frames && a.metrics.errors == b.metrics.errors &&
              a.metrics.received == b.metrics.received && a.metrics.joules == b.metrics.joules &&
              slow->Net().Get(1).files.Get(0).bytes == fast->Net().Get(1).files.Get(0).bytes,
          "Speed or yielding changed delivery");
    for (const auto& station : slow->Net().Stations())
        Check(station.state.charge == fast->Net().Get(station.id).state.charge, "Playback changed energy");
}

inline void CheckSchedule()
{
    auto sim = Chain(1);
    auto a = sim->Net().Get(1).settings;
    a.reportTo = 1;
    a.every = 30;
    sim->EditNetwork().ConfigureStation(1, a);
    sim->RunUntil(20);
    Check(sim->Now() == 20 && !sim->Transport().results.GetLength(), "Exact stop during idle interval");
    a.gain += 1;
    sim->EditNetwork().ConfigureStation(1, a);
    sim->RunUntil(300);
    auto& jobs = sim->Transport().results;
    Check(jobs.GetLength() == 10, "Periodic tasks are independent of observation polling");
    for (std::size_t i = 0; i < jobs.GetLength(); ++i)
        Check(jobs.Get(i).request.created == 30 * (i + 1), "Cadence survives station edit");

    auto busy = Chain(2);
    auto& net = busy->EditNetwork();
    for (int id : {0, 1})
    {
        auto mode = net.GetMode(id);
        mode.rate = 10;
        net.ConfigureMode(id, mode);
    }
    a.every = 10;
    net.ConfigureStation(1, a);
    Request request;
    request.client = 1;
    request.worker = 2;
    busy->Submit(request);
    busy->RunUntil(25);
    Check(busy->Now() == 25 && busy->Active() && busy->Transport().results.GetLength() == 3,
          "Timer fires while transmitter is occupied");
    CheckThrows<std::logic_error>([&] { net.Remove(2); });
}

inline void CheckProtocol()
{
    auto sim = Chain(2);
    auto& net = sim->EditNetwork();
    net.Connect(2, 1, true);
    net.Disconnect(1, 2);
    sim->SetTimeout(5);
    auto file = sim->ImportFile(1, "  f", "a");
    sim->SendFile(1, 2, file, 600);
    sim->RunUntil(100);
    const auto& stats = sim->Transport().metrics;
    Check(stats.frames == 0 && stats.retries == 0 && net.Get(1).queue.GetLength() == 1 &&
              net.Get(1).queue.Get(0).kind == Kind::Manifest,
          "No timeout or premature blocks for an unsent manifest");
    net.Connect(1, 2, true);
    sim->RunUntil(120);
    Check(stats.frames == 3 && stats.retries == 0 && !net.Get(1).sent.GetLength(),
          "Recovery requires exactly manifest, block and ACK");
    Check(net.Get(2).Find(file) && net.Get(2).Find(file)->name == "  f", "Manifest preserves filename");

    auto receiver = net.Get(2).settings;
    receiver.memory = 40000;
    net.ConfigureStation(2, receiver);
    file = sim->ImportFile(1, "one block", std::string(BlockSize, 'x'));
    auto id = sim->SendFile(1, 2, file, 600);
    sim->RunUntil(140);
    Check(sim->Transport().Lookup(id).bytes == BlockSize && net.Get(2).Used() <= receiver.memory,
          "Assembly space also holds the incoming payload");
    auto second = sim->ImportFile(1, "too big", std::string(8000, 'y'));
    sim->SendFile(1, 2, second, 100);
    sim->RunUntil(160);
    Check(net.Get(1).last.status == PlanningStatus::ResourceLimit && !net.Get(2).Find(second) &&
              net.Get(1).queue.GetLength() == 1 && stats.frames == 6,
          "Manifest reports insufficient assembly space at the sender");
}

inline void CheckFrameGrowth()
{
    auto sim = Chain(5);
    auto& net = sim->EditNetwork();
    net.Connect(2, 4, true);
    auto mode = net.GetMode(0);
    mode.rate = 800;
    net.ConfigureMode(0, mode);
    net.Refresh(0);
    auto window = [&](Address from, Address to, double begin, double end)
    {
        Channel profile;
        profile.contacts.Append({0, {begin, end}});
        NetworkFixture::SetProfile(net, from, to, profile);
    };
    window(1, 2, 0, 5);
    window(2, 3, 0, 6);
    window(3, 4, 0, 7);
    window(2, 4, 5, 10);
    // Earlier via 3 needs 110 bytes. Only the later 106-byte frame fits.
    window(4, 5, 10, 11.08);
    for (auto strategy : {"contacts", "resources", "risk"})
    {
        Policy policy;
        policy.strategy = strategy;
        auto choice = Decide(net, Command(5), 1, 0, policy);
        Check(choice.selected >= 0, "Later short frame was discarded");
        const auto& hops = choice.alternatives.Get(choice.selected).hops;
        Check(hops.GetLength() == 3 && hops.Get(1).to == 4 && hops.Get(2).frameBytes == 106,
              "Wrong path through the last contact");
    }
}

inline void CheckCombinedNoise()
{
    auto sim = Chain(2);
    auto& net = sim->EditNetwork();
    for (int id : {1, 2})
    {
        auto settings = net.Get(id).settings;
        settings.gain = 12;
        net.ConfigureStation(id, settings);
    }
    Source noise{Hazard::Noise, 100, 600, .27};
    sim->ConfigureSource(1, noise);
    Hop hop;
    hop.from = 1;
    hop.to = 2;
    hop.tx = hop.rx = {90, 91};
    Plan plan;
    plan.hops.Append(hop);
    Check(Probability(net, plan, 0, 8, false) == 1, "Single weak interferer");
    NetworkFixture::AddEvent(net, {1, noise, 0});
    double expected = std::exp(-noise.perDay * 91 / Day);
    Check(net.Link(1, 2, 0, 90).usable && std::abs(Probability(net, plan, 0, 8, false) - expected) < 1e-10,
          "Existing interference must count in the forecast");
    NetworkFixture::AddEvent(net, {2, noise, 10});
    Check(!net.Link(1, 2, 0, 90).usable, "Combined interference must close the channel");
}

inline void CheckExpirationOrder()
{
    auto sim = Chain(2);
    sim->Trigger({Hazard::Terminal, 0, 60, 1, 1});
    Request request;
    request.client = 1;
    request.worker = 2;
    request.expires = 40;
    auto first = sim->Submit(request);
    request.expires = 10;
    auto second = sim->Submit(request);
    sim->RunUntil(11);
    const auto& protocol = sim->Transport();
    Check(!protocol.Lookup(first).expired && protocol.Lookup(second).expired, "Independent lifetimes");
    CheckThrows<std::out_of_range>([&] { protocol.Lookup(0); });
    sim->RunUntil(41);
    Check(protocol.Lookup(first).expired && !sim->Net().Get(1).queue.GetLength(), "Later expiration");
}

inline void CheckBlockQueue()
{
    auto sim = Chain(2);
    auto& net = sim->EditNetwork();
    net.Connect(2, 1, true);
    sim->SetTimeout(5);
    std::string data(32 * BlockSize + 1, 'x');
    auto file = sim->ImportFile(1, "large", data);
    auto task = sim->SendFile(1, 2, file, 300);
    const auto& result = sim->Transport().Lookup(task);
    bool interrupted = false;
    for (int i = 0; i < 500 && !std::isfinite(result.confirmed); ++i)
    {
        sim->Step();
        const auto& op = sim->Active();
        if (!interrupted && op && op->job.kind == Kind::Block && op->job.index == 3)
        {
            sim->Trigger({Hazard::Terminal, 0, 0.3, 1, 2});
            interrupted = true;
        }
        std::size_t count = 0;
        for (const auto& job : net.Get(1).queue)
        {
            if (job.kind == Kind::Block) { ++count; }
        }
        Check(count <= 8, "Too many pending file blocks");
    }
    auto copy = net.Get(2).Find(file);
    Check(std::isfinite(result.confirmed) && copy && copy->bytes == data, "Incomplete buffered transfer");
    const auto& stats = sim->Transport().metrics;
    Check(interrupted && stats.errors == 1 && stats.retries == 2, "Expected one manifest and one block retry");

    Request local;
    local.client = local.worker = 1;
    sim->Submit(local);
    sim->Step();
    Check(sim->Active() && sim->Active()->job.Local() && !net.Get(1).last.alternatives.GetLength(),
          "Local action retained a previous route");
}

inline void CheckBudgetAndRisk()
{
    auto sim = Chain(4);
    auto& net = sim->EditNetwork();
    net.Disconnect(2, 3);
    net.Connect(1, 3, true);
    Policy policy;
    policy.maxSearches = 0;
    Check(Decide(net, Command(4), 1, 0, policy).status == PlanningStatus::SearchLimitReached,
          "Budget diagnostic");
    policy.maxSearches = 2;
    for (int i = 0; i < 2; ++i)
    {
        Check(Decide(net, Command(4), 1, 0, policy).selected >= 0, "Fair budget across first neighbours");
        net.Disconnect(1, 2);
        net.Connect(1, 2, true);
    }
    auto end = net.Get(4).settings;
    end.memory = 1;
    net.ConfigureStation(4, end);
    policy.maxSearches = 64;
    Check(Decide(net, Command(4), 1, 0, policy).status == PlanningStatus::ResourceLimit, "Memory diagnostic");
    end.memory = 4096;
    net.ConfigureStation(4, end);
    net.Connect(2, 4, true);
    for (int relay : {2, 3})
    {
        auto settings = net.Get(relay).settings;
        settings.bands.Get(relay == 2 ? 1 : 0) = false;
        net.ConfigureStation(relay, settings);
    }
    auto noise = net.Sources()[1];
    noise.target = 4;
    noise.band = 0;
    noise.strength = 3;
    noise.duration = 45;
    noise.perDay = 2400;
    sim->ConfigureSource(1, noise);
    for (bool firstOnly : {true, false})
    {
        policy.firstOnly = firstOnly;
        auto choice = Decide(net, Command(4), 1, 0, policy);
        Check(choice.selected >= 0 &&
                  choice.alternatives.Get(choice.selected).hops.Get(0).to == (firstOnly ? 2 : 3),
              "Downstream interference changes the first hop only for full-path risk");
    }
}
} // namespace scenario_tests

inline void TestScenarios()
{
    using namespace scenario_tests;
    CheckRelayCharge();
    CheckForecast();
    CheckEdits();
    CheckPlayback();
    CheckSchedule();
    CheckProtocol();
    CheckFrameGrowth();
    CheckCombinedNoise();
    CheckExpirationOrder();
    CheckBlockQueue();
    CheckBudgetAndRisk();
}
