#include "Simulator.hpp"
#include "StationController.hpp"
#include "../network/Science.hpp"
#include <sstream>

namespace solar
{
Simulator::Simulator(const Config& config,bool demo)
    :executor(config.errors),net(config.date),policy(config.policy)
{
    for (unsigned i=0;i<generators.size();++i)
    {
        generators[i].seed(config.environment+i*2654435761u);
        net.sources[i].perDay*=config.rate;
    }
    RatesChanged();
    if (!demo) return;
    auto earth=net.Add("Земля · Центр",{3,10,35,0});
    net.Add("Марс · Арес",{4,54,14,0});
    if (config.relay)
    {
        for (int body:{3,4})
        {
            auto state=net.world.At(body,0);
            double radius=body==3 ? 42164 : 20428;
            state.p.z+=radius;
            state.v.x+=sqrt(Bodies[body].mu/radius);
            int ship=net.world.Launch(body==3 ? "Орбита Земли":"Орбита Марса",state,.01,0,false);
            auto& s=net.MutableStation(net.Add(body==3 ? "Релей-1":"Релей-2",{ship}));
            s.science=false;
        }
    }
    for (auto& s:net.stations)
    {
        s.charge=s.capacity=1e6*config.battery;
        s.reportTo=earth;
    }
    net.sources[1].target=2;
    net.sources[2].target=earth;
    net.sources[3].target=2;
    net.Refresh(now);
    Log("Сеть готова");
}

void Simulator::Log(std::string text)
{
    if (log.GetLength()>=180) log.RemoveAt(0);
    log.Append({now,std::move(text)});
}

void Simulator::Schedule(int k)
{
    auto rate=net.sources.at(k).perDay;
    nextEvent[k]=net.automatic && rate>0 ? now+std::exponential_distribution<double>(rate/Day)(generators[k]) : INFINITY;
}

void Simulator::RatesChanged()
{
    for (int k=0;k<4;++k) Schedule(k);
    Changed();
}

static bool ValidSource(const Network& n,const Source& source)
{
    return unsigned(source.kind)<=unsigned(Hazard::Power) && source.band>=-1 && source.band<n.ModeCount() &&
           source.target>=0 && source.perDay>=0 && source.duration>0 && source.strength>=0 && source.radius>=0 &&
           std::isfinite(source.perDay+source.duration+source.strength+source.radius);
}

void Simulator::ConfigureSource(int id,Source source)
{
    if (source.kind!=net.sources.at(id).kind || !ValidSource(net,source))
        throw std::invalid_argument("Параметры источника");
    bool rateChanged=net.sources.at(id).perDay!=source.perDay;
    net.sources.at(id)=source;
    if (rateChanged) Schedule(id);
    Changed();
}

void Simulator::Changed()
{
    net.Invalidate();
}

void Simulator::Trigger(Source source)
{
    if (!ValidSource(net,source)) throw std::invalid_argument("Параметры воздействия");
    net.events.Append({episode++,source,now});
    static const char* names[]={"Солнечная буря","Радиопомеха","Отказ терминала","Сбой питания"};
    Log(names[int(source.kind)]);
    Changed();
}

Id Simulator::Submit(Request r)
{
    if (!r.expires) r.expires=now+2*Day;
    auto id=protocol.Submit(net,r,now);
    Log("Задание №"+std::to_string(id)+" · "+KindName(r.science));
    return id;
}

Id Simulator::SendFile(Address from,Address to,Id file,double lifetime,int priority,double deadline)
{
    if (!net.Get(from).Find(file) || from==to) throw std::invalid_argument("Проверьте файл и адресата");
    Request r;
    r.worker=from; r.client=to; r.science=Kind::Fetch; r.file=file;
    r.priority=priority; r.expires=now+lifetime; r.deadline=deadline;
    return protocol.Submit(net,r,now,true);
}

void Simulator::Automatic()
{
    for (auto& s:net.stations)
    {
        if (!s.science || !net.graph.ContainsVertex(s.reportTo) || !net.Online(s.id,now)) continue;
        bool low=s.threshold>0 && s.charge<=s.capacity*s.threshold;
        bool visible=false;
        if (s.observe && s.watch!=s.site.body && net.world.Exists(s.watch,now))
        {
            auto p=net.world.Position(s.site,now),c=net.world.At(s.watch,now).p;
            visible=net.world.Clear(p,c+(p-c).Unit()*(net.world.Radius(s.watch)+.01),now,s.site.body,s.watch);
        }
        bool photo=visible && !s.visible;
        if ((low && !s.low) || photo || (s.every>0 && now>=s.next))
        {
            Request r;
            r.client=s.reportTo; r.worker=s.id; r.target=s.watch;
            r.science=photo ? Kind::Camera : Kind::Telemetry;
            r.expires=now+Day;
            auto id=protocol.Submit(net,r,now,true);
            Log(s.name+" · автономное задание №"+std::to_string(id));
            if (now>=s.next) s.next=now+s.every;
        }
        s.low=low; s.visible=visible;
    }
    nextCheck=now+120;
}

void Simulator::Retry(Station& s,Job& j,const std::string& why)
{
    j.wake=std::min(now+300,net.NextChange(now));
    s.decision=why;
    ++protocol.metrics.refused;
    Log(s.name+" · "+why);
}

bool Simulator::Start(Station& s)
{
    auto& q=s.queue;
    if (!q.GetLength()) return false;
    if (!net.Online(s.id,now))
    {
        s.decision="Станция недоступна";
        for (auto& j:q) if (j.wake<=now) j.wake=std::min(now+120,net.NextChange(now));
        return false;
    }
    for (std::size_t pass=0;pass<q.GetLength();++pass)
    {
        auto action=StationController::Select(s,net,now,policy);
        if (!action) return false;
        auto index=action->index;
        auto& j=q.Get(index);
        Attempt op;
        op.actor=s.id; op.start=now;
        op.hop=action->hop;
        if (!j.Local())
        {
            s.last=std::move(action->choice);
            s.decision=s.last.reason;
            if (s.last.selected<0)
            {
                if (!s.last.alternatives.GetLength()) ++protocol.metrics.unreachable;
                Retry(s,j,s.last.reason);
                continue;
            }
            if (op.hop.tx.begin>now) { j.wake=op.hop.tx.begin; continue; }
        }
        else s.decision=KindName(j.kind);
        std::string reason;
        if (!executor.Prepare(net,s,j,now,op,reason)) { Retry(s,j,reason); continue; }
        if (op.finish>j.request.expires) { j.wake=j.request.expires; continue; }
        op.job=j;
        q.RemoveAt(index);
        if (!op.job.Local()) ++protocol.metrics.frames;
        protocol.metrics.wait+=now-op.job.since;
        executor.Start(net,std::move(op));
        Log(s.name+" · "+KindName(active->job.kind)+" №"+std::to_string(active->job.request.id));
        return true;
    }
    return false;
}

void Simulator::Finish()
{
    Attempt op=executor.Finish(net);
    auto& s=net.MutableStation(op.actor);
    auto& j=op.job;
    if (j.Local())
    {
        if (!op.broken) protocol.Execute(net,s,j.request,now);
    }
    else if (!op.broken)
    {
        auto message=Decode(op.frame);
        if (message)
        {
            message->visited.Append(op.actor);
            protocol.Receive(net.MutableStation(op.hop.to),std::move(*message),now);
        }
        else { op.broken=true; op.reason="Ошибка формата кадра или CRC-32C"; }
    }
    if (op.broken)
    {
        ++protocol.metrics.errors;
        if (j.kind!=Kind::Ack && j.kind!=Kind::Block && j.kind!=Kind::Manifest && j.kind!=Kind::Missing)
        {
            j.wake=now+60;
            s.queue.Append(j);
            ++protocol.metrics.retries;
        }
    }
    Log(op.broken ? op.reason : j.Local() ? "Прибор завершил работу" : "Кадр проверен");
    op.frame.clear(); op.job.bytes.clear();
    if (history.GetLength()>=128) history.RemoveAt(0);
    history.Append(op);
}

void Simulator::Step()
{
    if (now>=net.world.Limit()) return;
    if (!active)
    {
        protocol.Maintain(net,now);
        if (now>=nextCheck) Automatic();
        net.Refresh(now);
        auto count=net.stations.GetLength();
        for (std::size_t i=0;i<count;++i)
        {
            cursor%=count;
            auto& s=net.stations.Get(cursor);
            cursor=(cursor+1)%count;
            if (Start(s)) return;
        }
    }
    double next=std::min(net.world.Limit(),*std::min_element(nextEvent.begin(),nextEvent.end()));
    if (active)
    {
        next=std::min(next,active->finish);
        auto& h=active->hop;
        for (double edge:{h.tx.end,h.rx.begin,h.rx.end}) if (edge>now) next=std::min(next,edge);
        if (!active->job.Local() && (now<h.tx.end || (now>=h.rx.begin && now<h.rx.end)))
            next=net.NextProbe(h.from,h.to,now,next);
    }
    else
    {
        next=std::min({next,net.NextChange(now),protocol.Next(net,now),now+1800});
        for (auto& s:net.stations)
        {
            if (s.observe || s.threshold>0) next=std::min(next,nextCheck);
            if (s.every>0) next=std::min(next,s.next>now ? s.next : nextCheck);
        }
    }
    for (auto& e:net.events) if (e.start+e.source.duration>now) next=std::min(next,e.start+e.source.duration);
    if (next<=now) throw std::logic_error("Время не продвигается");
    executor.Advance(net,protocol.metrics,now,next);
    now=next;
    if (active && now>=active->finish) Finish();
    for (int i=0;i<4;++i) if (now>=nextEvent[i]) { Trigger(net.sources[i]); Schedule(i); }
}

void Simulator::RunUntil(double time,int maxSteps)
{
    while (now<time && now<net.world.Limit() && maxSteps-->0) Step();
}
}
