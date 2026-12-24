#include "Experiments.hpp"

namespace solar
{
Experiment::Experiment(Config config,TrialScenario trial):scenario(std::move(config)),trial(trial)
{
    for (const auto& strategy:Strategies())
    {
        Policy p=scenario.policy;
        p.strategy=strategy.id;
        p.firstOnly=false;
        if (!strategy.usesRisk) p.alpha=0;
        variants.Append({p,strategy.name});
        if (strategy.usesRisk)
        {
            auto noPenalty=p;
            noPenalty.alpha=0;
            variants.Append({noPenalty,std::string(strategy.name)+" · α = 0"});
            p.firstOnly=true;
            variants.Append({p,std::string(strategy.name)+" · первый переход"});
        }
    }
}

void Experiment::Begin()
{
    auto config=scenario;
    config.policy=variants.Get(variant).policy;
    bool baseline=trial==TrialScenario::EarthMars;
    run=std::make_unique<Simulator>(config,baseline);
    limit = baseline ? Day : 900.;
    if (!baseline)
    {
        auto& net=run->EditNetwork();
        net.SetForecast(limit);
        // Two disjoint two-hop paths. Relay 3 is closer to the direct line.
        net.Add("Центр", {3, 0, 2000}, false);
        net.Add("Исполнитель", {3, 4, 2000}, false);
        net.Add("Ближний узел", {3, 2, 2000}, false);
        net.Add("Дальний узел", {3, 16, 2000}, false);
        for (const auto& station:net.Stations())
        {
            StationSettings settings=station.settings;
            settings.capacity*=config.battery;
            double charge=settings.capacity;
            net.ConfigureStation(station.id,std::move(settings),charge);
        }
        for (Address relay:{3,4}) for (Address end:{1,2})
        {
            net.Connect(end,relay,true);
            net.Connect(relay,end,true);
        }
        if (trial==TrialScenario::RelayLimits)
        {
            StationSettings relay=net.Get(3).settings;
            relay.memory=256; // Commands fit, image blocks do not.
            relay.peak=55;   // Only the economical transmitter fits.
            net.ConfigureStation(3,relay);
        }
        else
        {
            auto noise=net.Sources()[1];
            noise.target=3; noise.band=-1; noise.duration=45; noise.strength=3; noise.perDay=2400*config.rate;
            if(trial==TrialScenario::DownstreamRisk){
                // A command meets interference only on the fast link into its destination.
                noise.target=2;
                noise.band=0;
                for(Address relay:{3,4}){
                    auto settings=net.Get(relay).settings;
                    settings.bands.Get(relay==3 ? 1 : 0)=false;
                    net.ConfigureStation(relay,std::move(settings));
                }
            }
            run->ConfigureSource(1,noise);
        }
    }
    int tasks=trial==TrialScenario::Interference ? 12 : 3;
    for (int i=0;i<tasks;++i)
    {
        Request r;
        r.client=1;
        r.worker=2;
        r.target = run->Net().Get(r.worker).site.body;
        r.priority=i;
        r.science=i%3==1 ? Kind::Camera : Kind::Telemetry;
        r.expires=limit;
        r.deadline=limit*(.50+.15*(i%3));
        run->Submit(r);
    }
}

double Experiment::Progress() const
{
    return (variant+(run && limit>0 ? std::min(1.,run->Now()/limit) : 0.))/variants.GetLength();
}

void Experiment::Collect()
{
    auto& p=run->Transport();
    auto& m=p.metrics;
    Measurement row;
    row.startDay = scenario.startDay;
    row.strategy=run->GetPolicy().strategy;
    row.firstOnly=run->GetPolicy().firstOnly;
    row.scenario=int(trial);
    row.emitted=m.emitted;
    row.received=m.received;
    row.variant=variant;
    row.alpha=run->GetPolicy().alpha;
    row.environment=scenario.environment;
    row.errors=scenario.errors;
    row.rate=scenario.rate;
    row.battery=scenario.battery;
    row.relay=trial!=TrialScenario::EarthMars || scenario.relay;
    for (auto& r:p.results)
        row.Observe(r.request.created,r.delivered,r.request.deadline,
                    r.expired || run->Now()>=r.request.expires,r.bytes);
    row.wait=m.wait;
    row.energy=m.joules;
    row.retries=m.retries;
    row.frames=m.frames;
    row.failures=m.errors;
    row.noRoute=m.unreachable;
    row.refused=m.refused;
    row.limited=m.limited;
    rows.Append(row);
    run.reset();
    ++variant;
}

void Experiment::Tick()
{
    if (Done()) return;
    if (!run) Begin();
    run->Step();
    if (run->Now()>=limit) Collect();
}

void Experiment::Export(std::ostream& out) const
{
    Measurement::Header(out);
    for (auto& row:rows) row.Write(out);
    if (!out) throw std::runtime_error("Не удалось записать результаты");
}
}
