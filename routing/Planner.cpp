#include "Planner.hpp"

namespace solar
{
double UnionDuration(ArraySequence<Interval> intervals)
{
    if (!intervals.GetLength()) return 0;
    std::sort(intervals.begin(),intervals.end(),[](auto x,auto y){return x.begin<y.begin;});
    double length=0,end=-INFINITY;
    for (auto i:intervals)
    {
        length+=std::max(0.,i.end-std::max(i.begin,end));
        end=std::max(end,i.end);
    }
    return length;
}

double Probability(const PlanningContext& n,const Plan& plan,double now,double bits,bool firstOnly)
{
    double logP=0;
    for (auto& h:plan.hops)
    {
        logP+=(h.frameBytes ? 8.*h.frameBytes : bits)*std::log1p(-h.ber);
        if (firstOnly) break;
    }
    for (auto& source:n.sources)
    {
        if (!n.automatic || !source.perDay || !source.strength) continue;
        ArraySequence<Interval> danger;
        for (auto& h:plan.hops)
        {
            auto sender=n.Get(h.from),receiver=n.Get(h.to);
            for (Address site:{h.from,h.to})
            {
                Interval action=site==h.from ? h.tx : h.rx;
                double t=action.begin;
                auto add=[&](double lag,double duration){
                    double begin=std::max(now,action.begin-duration-lag);
                    if (begin<action.end-lag) danger.Append({begin,action.end-lag});
                };
                if (source.kind==Hazard::Power || source.kind==Hazard::Terminal)
                {
                    if (n.Affects(source,site,t)) add(0,source.duration);
                    continue;
                }
                if (!n.Affects(source,h.from,t,h.mode) && !n.Affects(source,h.to,t,h.mode)) continue;
                Vec a=n.world.Position(sender.site,t),b=n.world.Position(receiver.site,t);
                auto breaks=[&](double loss){
                    return !EvaluateRadio(n.GetMode(h.mode),sender.gain+receiver.gain,receiver.noiseK,
                                          (a-b).Length(),loss*source.strength).usable;
                };
                if (source.kind==Hazard::Noise)
                {
                    if (breaks(60)) add(0,source.duration);
                    continue;
                }
                double light=StormDelay(a,b,false),plasma=StormDelay(a,b,true);
                if (breaks(35)) add(light,source.duration);
                if (breaks(20)) add(plasma,source.duration);
                double overlap=source.duration-std::abs(light-plasma);
                if (overlap>0 && breaks(55)) add(std::max(light,plasma),overlap);
            }
            if (firstOnly) break;
        }
        logP-=source.perDay/Day*UnionDuration(std::move(danger));
    }
    return exp(logP);
}

static bool Seen(const Job& j,const Plan& prefix,Address a)
{
    for (auto id:j.visited) if (a==id) return true;
    for (auto& h:prefix.hops) if (h.from==a || h.to==a) return true;
    return false;
}

struct Ban { Id arc=0; int mode=-1; double open=0; };
using View=Graph::ArcView;

template<typename Visit>
static void Options(const SearchRequest& q,View arc,double ready,Ban ban,Visit visit,const Hop* previous=nullptr)
{
    const auto& n=q.network;
    if (!arc.Data().enabled) return;
    auto a=n.graph.GetVertexKey(arc.from),b=n.graph.GetVertexKey(arc.to);
    const std::size_t bytes=previous ? previous->frameBytes+sizeof(std::uint32_t) : q.job.Size();
    auto sender=n.Get(a),receiver=n.Get(b);
    for (const auto& w:arc.Data().contacts)
    {
        if (arc.id==ban.arc && (ban.mode<0 || (ban.mode==w.mode && ban.open==w.time.begin))) continue;
        const auto& mode=n.GetMode(w.mode);
        double duration=8.*bytes/mode.rate;
        double first=std::max(w.time.begin,ready),last=std::min(w.time.end,q.end)-duration;
        if (first>last) continue;
        if (q.checkPower && (mode.transmit+sender.base>sender.peak || mode.receive+receiver.base>receiver.peak ||
                            receiver.freeBytes<bytes+(b!=q.job.destination ? sizeof(std::uint32_t) : 0))) continue;
        auto probe=[&](double start)->std::optional<Hop>{
            auto radio=n.Link(a,b,w.mode,start);
            double rx=start+radio.delay,done=rx+duration;
            if (!radio.usable || done+FrameProcessingTime>q.end || !n.CanReceive(a,b,w.mode,{rx,done})) return {};
            double ber=n.Link(a,b,w.mode,(rx+done)*.5,Phase::Receive).ber;
            Hop h{a,b,arc.id,w.mode,{start,start+duration},{rx,done},w.time,done+FrameProcessingTime,ber,bytes};
            if (q.checkPower)
            {
                bool txOk,rxOk;
                auto txCharge=previous ? n.Charge(a,previous->chargeAfterReception,previous->rx.end,start) :
                                         n.Charge(a,sender.charge,q.now,start);
                auto rxCharge=n.Charge(b,receiver.charge,q.now,rx);
                n.Charge(a,txCharge,start,start+duration,mode.transmit,&txOk);
                h.chargeAfterReception=n.Charge(b,rxCharge,rx,done,mode.receive,&rxOk);
                if (txCharge<=0 || rxCharge<=0 || !txOk || !rxOk) return {};
            }
            return h;
        };
        // Probe a bounded grid and refine the first detected feasible start.
        constexpr int intervals=24;
        double lower=first;
        for (int i=0;i<=intervals;++i)
        {
            double t=i==intervals ? last : first+(last-first)*i/intervals;
            auto h=probe(t);
            if (h)
            {
                while (t-lower>.02)
                {
                    double mid=(lower+t)*.5;
                    if (auto earlier=probe(mid)) { h=earlier; t=mid; }
                    else lower=mid;
                }
                visit(*h);
                break;
            }
            if (t==last) break;
            lower=t;
        }
    }
}

static std::string Resources(const PlanningContext& n,const Job& job,const Plan& p,double now)
{
    double remaining=0,previous=now;
    bool first=true;
    std::size_t bytes=job.Size();
    for (auto& h:p.hops)
    {
        auto a=n.Get(h.from);
        auto b=n.Get(h.to);
        if (h.to!=job.destination) bytes+=sizeof(std::uint32_t);
        if (b.freeBytes<bytes) return "Мало памяти у "+b.name;
        auto& m=n.GetMode(h.mode);
        double tx=n.Charge(h.from,first ? a.charge : remaining,previous,h.tx.begin);
        double rx=n.Charge(h.to,b.charge,now,h.rx.begin);
        bool txOk,rxOk;
        n.Charge(h.from,tx,h.tx.begin,h.tx.end,m.transmit,&txOk);
        remaining=n.Charge(h.to,rx,h.rx.begin,h.rx.end,m.receive,&rxOk);
        if (tx<=0 || !txOk) return "Питание передатчика "+a.name;
        if (rx<=0 || !rxOk) return "Питание приёмника "+b.name;
        previous=h.rx.end;
        first=false;
    }
    return {};
}

static bool Allowed(const SearchRequest& q,View arc,const Plan& prefix)
{
    auto b=q.network.graph.GetVertexKey(arc.to);
    return b!=q.origin && !Seen(q.job,prefix,b) && (b==q.job.destination || q.network.Get(b).relay);
}

static void Snapshot(const SearchRequest& q,const CandidateSink& consider)
{
    const auto& n=q.network;
    const auto& g=n.graph;
    auto origin=q.origin, goal=q.job.destination;
    double now=q.now, end=q.end;
    auto fastest=[&](View arc){
        Hop h;
        h.ready=INFINITY;
        if (Allowed(q,arc,{})) Options(q,arc,now,{},[&](Hop v){
            if (v.tx.begin==now && v.ready<h.ready) h=v;
        });
        return h;
    };
    auto path=Dijkstra(g,origin,goal,[&](View arc)->std::optional<double>{
        auto h=fastest(arc);
        if (!std::isfinite(h.ready)) return {};
        return h.ready-now;
    });
    if (path.status==SearchStatus::Found)
    {
        Plan p;
        for (auto& step:path.steps) g.ForEachOutgoing(step->from,[&](View arc){
            if (arc.id!=step->id) return;
            auto h=fastest(arc);
            double dt=p.hops.GetLength() ? p.hops.Get(p.hops.GetLength()-1).ready-now : 0.;
            auto extra=sizeof(std::uint32_t)*p.hops.GetLength();
            double duration=8.*extra/n.GetMode(h.mode).rate;
            h.frameBytes+=extra;
            h.tx.end+=duration; h.rx.end+=duration; h.ready+=duration;
            h.tx.begin+=dt; h.tx.end+=dt; h.rx.begin+=dt; h.rx.end+=dt; h.ready+=dt;
            p.hops.Append(h);
        });
        if (p.hops.Get(p.hops.GetLength()-1).ready<=end) consider(p);
    }
}

static void Temporal(const SearchRequest& q,const CandidateSink& consider)
{
    const auto& n=q.network;
    const auto& g=n.graph;
    auto origin=q.origin, goal=q.job.destination;
    double now=q.now;
    int searches=0;
    auto complete=[&](Plan prefix,Ban ban)->Plan
    {
        auto& last=prefix.hops.Get(prefix.hops.GetLength()-1);
        if (last.to==goal) return prefix;
        if (++searches>q.budget) return {};
        auto path=FindEarliestArrival<Hop>(g,last.to,goal,last.ready,
            [&](View arc,double t,const Hop* previous)->std::optional<Transition<Hop>>{
                if (!Allowed(q,arc,prefix)) return {};
                std::optional<Transition<Hop>> earliest;
                Options(q,arc,t,ban,[&](Hop h){
                    if (!earliest || h.ready<earliest->ready) earliest=Transition<Hop>{h.tx.begin,h.ready,h};
                },previous ? previous : &last);
                return earliest;
            });
        if (path.status!=SearchStatus::Found) return {};
        for (auto& step:path.steps) prefix.hops.Append(step->transition.data);
        return prefix;
    };

    g.ForEachOutgoing(*g.FindVertexIndex(origin),[&](View arc){
        if (!Allowed(q,arc,{})) return;
        Options(q,arc,now,{},[&](Hop first){
            Plan prefix;
            prefix.hops.Append(first);
            auto plan=complete(prefix,{});
            if (!plan.hops.GetLength()) return;
            consider(plan);
            for (std::size_t i=1;i<plan.hops.GetLength() && searches<q.budget;++i)
            {
                auto& h=plan.hops.Get(i);
                for (int mode:{h.mode,-1})
                {
                    auto alt=complete(prefix,{h.arc,mode,h.window.begin});
                    if (alt.hops.GetLength()) consider(alt);
                }
                prefix.hops.Append(h);
            }
        });
    },ArcFilter::All);
}

static std::string Deadline(const PlanningContext&,const Job& job,const Plan& plan,double)
{
    return plan.hops.Get(plan.hops.GetLength()-1).ready>job.request.deadline ? "Позже срока" : "";
}
static double Time(const Plan& plan,double) { return plan.seconds; }
static double Risk(const Plan& plan,double alpha) { return plan.seconds+alpha*(1-plan.probability); }
const ArraySequence<RoutingStrategy>& Strategies()
{
    static const RoutingStrategy presets[]={
        {"snapshot","Текущие каналы",Snapshot,{Deadline},Time,false,false},
        {"contacts","Окна контактов",Temporal,{Deadline},Time,false,false},
        {"resources","Окна и ресурсы",Temporal,{Deadline,Resources},Time,true,false},
        {"risk","Риск всего пути",Temporal,{Deadline,Resources},Risk,true,true}
    };
    static const ArraySequence<RoutingStrategy> registry(presets,std::size(presets));
    return registry;
}
const RoutingStrategy& StrategyById(const std::string& id)
{
    for (auto& strategy:Strategies()) if (strategy.id==id) return strategy;
    throw std::invalid_argument("Неизвестная стратегия");
}
Choice Decide(const PlanningContext& n,const Job& job,Address origin,double now,const Policy& policy)
{
    return Decide(n,job,origin,now,policy,StrategyById(policy.strategy));
}

Choice Decide(const PlanningContext& n,const Job& job,Address origin,double now,const Policy& policy,
              const RoutingStrategy& strategy)
{
    const auto& g=n.graph;
    Graph::ReadGuard guard(g);
    auto goal=job.destination;
    Choice result;
    result.reason="Нет пути в прогнозе";
    if (!g.ContainsVertex(goal) || !g.ContainsVertex(origin) || goal==origin) return result;
    double end=std::min({now+n.horizon,n.world.Limit(),job.request.expires});
    double bits=8.*job.Size();
    double best=INFINITY;
    auto consider=[&](Plan& plan)
    {
        auto& steps=plan.hops;
        plan.seconds=steps.Get(steps.GetLength()-1).ready-now;
        for (auto validate:strategy.validators)
        {
            plan.rejection=validate(n,job,plan,now);
            if (!plan.rejection.empty()) break;
        }
        plan.probability=Probability(n,plan,now,bits,policy.firstOnly);
        plan.score=strategy.evaluate(plan,policy.alpha);
        if (plan.rejection.empty() && plan.score<best)
        {
            best=plan.score;
            result.selected=int(result.alternatives.GetLength());
            result.reason=steps.Get(0).tx.begin>now ? "Ожидание окна" :
                strategy.usesRisk ? "Минимальная оценка J" : "Раннее прибытие";
        }
        else if (result.selected<0 && !plan.rejection.empty()) result.reason=plan.rejection;
        result.alternatives.Append(plan);
    };
    strategy.search({n,job,origin,now,end,policy.maxSearches,strategy.checkPower},consider);
    return result;
}
}
