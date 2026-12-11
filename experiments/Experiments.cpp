#include "Experiments.hpp"

namespace solar
{
Experiment::Experiment(Config config):scenario(std::move(config)) {}

void Experiment::Begin()
{
    auto config=scenario;
    config.policy.strategy=variant<3 ? Strategy(variant) : Strategy::Risk;
    config.policy.firstOnly=variant==5;
    if (variant==4) config.policy.alpha=0;
    run=std::make_unique<Simulator>(config);
    limit=std::min(Day,run->net.world.Limit());
    for (int i=0;i<3;++i)
    {
        Request r;
        r.client=1;
        r.worker=2;
        r.target=3;
        r.priority=i;
        r.science=i==1 ? Kind::Camera : Kind::Telemetry;
        r.expires=limit;
        r.deadline=limit*(.50+.15*i);
        run->Submit(r);
    }
}

double Experiment::Progress() const
{
    return (variant+(run && limit>0 ? std::min(1.,run->now/limit) : 0.))/6.;
}

void Experiment::Collect()
{
    auto& p=run->protocol;
    auto& m=p.metrics;
    Measurement row;
    row.date=scenario.date;
    row.variant=variant;
    row.alpha=variant>=3 ? run->policy.alpha : 0;
    row.environment=scenario.environment;
    row.errors=scenario.errors;
    row.rate=scenario.rate;
    row.battery=scenario.battery;
    row.relay=scenario.relay;
    for (auto& r:p.results)
        row.Observe(r.request.created,r.delivered,r.request.deadline,
                    r.expired || run->now>=r.request.expires,r.bytes);
    row.wait=m.wait;
    row.energy=m.joules;
    row.retries=m.retries;
    row.frames=m.frames;
    row.failures=m.errors;
    row.noRoute=m.unreachable;
    rows.Append(row);
    run.reset();
    ++variant;
}

void Experiment::Tick()
{
    if (Done()) return;
    if (!run) Begin();
    run->Step();
    if (run->now>=limit) Collect();
}

void Experiment::Export(std::ostream& out) const
{
    Measurement::Header(out);
    for (auto& row:rows) row.Write(out);
    if (!out) throw std::runtime_error("Не удалось записать результаты");
}
}
