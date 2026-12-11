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

double Probability(const Network& n,const Plan& plan,double now,double bits,bool firstOnly)
{
    double logP=0;
    for (auto& h:plan.hops)
    {
        logP+=bits*std::log1p(-h.ber);
        if (firstOnly) break;
    }
    for (auto& source:n.sources)
    {
        if (!source.perDay || !source.strength) continue;
        ArraySequence<Interval> danger;
        for (auto& h:plan.hops)
        {
            auto add=[&](Interval action,double lag){
                danger.Append({std::max(now,action.begin-source.duration-lag),action.end-lag});
            };
            auto a=n.world.Position(n.Get(h.from).site,h.tx.begin);
            auto b=n.world.Position(n.Get(h.to).site,h.tx.begin);
            auto& mode=n.modes[h.mode];
            double signal=mode.watts*pow(10.,(n.Get(h.from).gain+n.Get(h.to).gain-2)/10)*
                          pow(C/(4*Pi*mode.frequency*std::max(.001,(a-b).Length())),2);
            auto breaks=[&](double loss){
                double sn=signal*pow(10.,-loss*source.strength/10)/(1.380649e-23*n.Get(h.to).noiseK);
                return .5*erfc(sqrt(sn/mode.rate))>mode.maxBer ||
                       mode.bandwidth*log2(1+sn/mode.bandwidth)<mode.rate;
            };
            for (Address site:{h.from,h.to})
            {
                Interval action=site==h.from ? h.tx : h.rx;
                if (!n.Affects(source,site,action.begin,h.mode)) continue;
                if (source.kind==Hazard::Storm)
                {
                    if (breaks(35)) add(action,std::min(a.Length(),b.Length())/C);
                    if (breaks(20)) add(action,SegmentDistance(a,b,{})/800);
                }
                else if (source.kind!=Hazard::Noise || breaks(60)) add(action,0);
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
static void Options(const Network& n,View arc,double ready,double end,double bits,Ban ban,Visit visit)
{
    if (!arc.data.enabled) return;
    auto a=n.graph.GetVertexKey(arc.from), b=n.graph.GetVertexKey(arc.to);
    for (auto& w:arc.data.contacts)
    {
        if (arc.id==ban.arc && (ban.mode<0 || (ban.mode==w.mode && ban.open==w.time.begin))) continue;
        double start=std::max(w.time.begin,ready);
        double duration=bits/n.modes[w.mode].rate;
        if (start+duration>w.time.end || start+duration>end) continue;
        auto radio=n.Link(a,b,w.mode,start);
        if (!radio.usable) continue;
        double rx=start+radio.delay;
        if (rx+duration+.1>end) continue;
        if (!n.Online(b,rx) || !n.Online(b,rx+duration)) continue;
        bool valid=true;
        for (auto& e:n.events)
            if (e.start<rx+duration && e.start+e.source.duration>rx &&
                (e.source.kind==Hazard::Power || e.source.kind==Hazard::Terminal) &&
                n.Affects(e.source,b,rx) && e.source.strength>0) valid=false;
        if (valid) visit(Hop{a,b,arc.id,w.mode,{start,start+duration},{rx,rx+duration},
                             w.time,rx+duration+.1,radio.ber});
    }
}

static std::string CheckPlan(const Network& n,const Job& job,const Plan& p,double now,Strategy strategy)
{
    if (p.hops.Get(p.hops.GetLength()-1).ready>job.request.deadline) return "Позже срока";
    if (strategy<Strategy::Resources) return {};
    double remaining=0,previous=now;
    bool first=true;
    for (auto& h:p.hops)
    {
        auto& a=n.Get(h.from);
        auto& b=n.Get(h.to);
        if (b.Free()<job.Size()) return "Мало памяти у "+b.name;
        auto& m=n.modes[h.mode];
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

Choice Decide(const Network& n,const Job& job,Address origin,double now,Policy policy)
{
    const auto& g=n.graph;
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
        plan.rejection=CheckPlan(n,job,plan,now,policy.strategy);
        plan.probability=Probability(n,plan,now,bits,policy.firstOnly);
        plan.score=plan.seconds+(policy.strategy==Strategy::Risk ? policy.alpha*(1-plan.probability) : 0);
        if (plan.rejection.empty() && plan.score<best)
        {
            best=plan.score;
            result.selected=int(result.alternatives.GetLength());
            result.reason=steps.Get(0).tx.begin>now ? "Ожидание окна" :
                policy.strategy==Strategy::Risk ? "Минимальная оценка J" : "Раннее прибытие";
        }
        else if (result.selected<0 && !plan.rejection.empty()) result.reason=plan.rejection;
        result.alternatives.Append(plan);
    };
    auto allowed=[&](View arc,const Plan& prefix){
        auto b=g.GetVertexKey(arc.to);
        return b!=origin && !Seen(job,prefix,b) && (b==goal || n.Get(b).relay);
    };
    if (policy.strategy==Strategy::Snapshot)
    {
        auto fastest=[&](View arc){
            Hop h;
            h.ready=INFINITY;
            if (allowed(arc,{})) Options(n,arc,now,end,bits,{},[&](Hop v){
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
                double dt=step->transition.start;
                h.tx.begin+=dt; h.tx.end+=dt; h.rx.begin+=dt; h.rx.end+=dt; h.ready+=dt;
                p.hops.Append(h);
            });
            if (now+path.value<=end) consider(p);
        }
        return result;
    }

    int searches=0;
    auto complete=[&](Plan prefix,Ban ban)->Plan
    {
        auto& last=prefix.hops.Get(prefix.hops.GetLength()-1);
        if (last.to==goal) return prefix;
        if (++searches>policy.maxSearches) return {};
        auto path=FindEarliestArrival<Hop>(g,last.to,goal,last.ready,
            [&](View arc,double t)->std::optional<Transition<Hop>>{
                if (!allowed(arc,prefix)) return {};
                std::optional<Transition<Hop>> earliest;
                Options(n,arc,t,end,bits,ban,[&](Hop h){
                    if (!earliest || h.ready<earliest->ready) earliest=Transition<Hop>{h.tx.begin,h.ready,h};
                });
                return earliest;
            });
        if (path.status!=SearchStatus::Found) return {};
        for (auto& step:path.steps) prefix.hops.Append(step->transition.data);
        return prefix;
    };

    g.ForEachOutgoing(*g.FindVertexIndex(origin),[&](View arc){
        if (!allowed(arc,{})) return;
        Options(n,arc,now,end,bits,{},[&](Hop first){
            Plan prefix;
            prefix.hops.Append(first);
            auto plan=complete(prefix,{});
            if (!plan.hops.GetLength()) return;
            consider(plan);
            for (std::size_t i=1;i<plan.hops.GetLength() && searches<policy.maxSearches;++i)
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
    return result;
}
}
