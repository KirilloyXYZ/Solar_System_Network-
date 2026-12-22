#pragma once
#include "GraphTests.hpp"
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
        net.Add(std::to_string(id), {3, double(id), 0, 1000}, false);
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
    CheckSchedule();
    CheckProtocol();
    CheckBudgetAndRisk();
}
