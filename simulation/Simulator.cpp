#include "Simulator.hpp"
#include <sstream>

namespace solar
{
Simulator::Simulator(const Config& config,bool demo)
    :errors(config.errors),net(config.date),policy(config.policy)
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
            auto& s=net.Get(net.Add(body==3 ? "Релей-1":"Релей-2",{ship}));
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
    nextEvent[k]=automatic && rate>0 ? now+std::exponential_distribution<double>(rate/Day)(generators[k]) : INFINITY;
}

void Simulator::RatesChanged()
{
    for (int k=0;k<4;++k) Schedule(k);
    Changed();
}

void Simulator::Changed()
{
    net.Invalidate();
    for (auto& s:net.stations) for (auto& j:s.queue) j.wake=now;
}

void Simulator::Trigger(Source source)
{
    if (!(source.duration>0) || source.strength<0) throw std::invalid_argument("Параметры воздействия");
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
    if (!net.Online(s.id,now) || s.charge<=0)
    {
        s.decision="Станция недоступна";
        for (auto& j:q) if (j.wake<=now) j.wake=std::min(now+120,net.NextChange(now));
        return false;
    }
    for (std::size_t pass=0;pass<q.GetLength();++pass)
    {
        std::size_t index=q.GetLength();
        auto priority=[&](const Job& j){return j.request.priority+floor((now-j.since)/600);};
        for (std::size_t i=0;i<q.GetLength();++i)
        {
            auto& j=q.Get(i);
            if (j.wake>now) continue;
            if (index==q.GetLength() || priority(j)>priority(q.Get(index)) ||
                (priority(j)==priority(q.Get(index)) && j.request.deadline<q.Get(index).request.deadline))
                index=i;
        }
        if (index==q.GetLength()) return false;
        auto& j=q.Get(index);
        Attempt op;
        op.actor=s.id; op.start=now;
        if (j.Local())
        {
            bool photo=j.kind==Kind::Camera;
            double dt=photo ? 5 : 1;
            bool ok=false;
            if (now+dt>net.world.Limit()) return false;
            net.Charge(s.id,s.charge,now,now+dt,20,&ok);
            if (!ok || (j.kind!=Kind::Fetch && !s.science)) { Retry(s,j,"Прибор недоступен"); continue; }
            if (s.Free()<(photo ? 57615u : j.kind==Kind::Telemetry ? 512u : 0u))
                { Retry(s,j,"Нет места для результата"); continue; }
            if (j.kind==Kind::Fetch && !s.Find(j.request.file)) { Retry(s,j,"Нет версии файла"); continue; }
            op.finish=now+dt; s.decision=KindName(j.kind);
        }
        else
        {
            s.last=Decide(net,j,s.id,now,policy);
            s.decision=s.last.reason;
            if (s.last.selected<0)
            {
                if (!s.last.alternatives.GetLength()) ++protocol.metrics.unreachable;
                Retry(s,j,s.last.reason);
                continue;
            }
            op.hop=s.last.alternatives.Get(s.last.selected).hops.Get(0);
            if (op.hop.tx.begin>now)
            {
                j.wake=op.hop.tx.begin;
                continue;
            }
            std::string error;
            if (!net.CanStart(op.hop,j.Size(),now,error)) { Retry(s,j,error); continue; }
            op.finish=op.hop.ready;
            op.frame=Encode(j);
            op.crc=Crc32c(op.frame);
            ++protocol.metrics.frames;
        }
        if (op.finish>j.request.expires) { j.wake=j.request.expires; continue; }
        protocol.metrics.wait+=now-j.since;
        op.job=j;
        q.RemoveAt(index);
        active=std::move(op);
        Log(s.name+" · "+KindName(active->job.kind)+" №"+std::to_string(active->job.request.id));
        return true;
    }
    return false;
}

static double Overlap(Interval a,double start,double end)
{
    return std::max(0.,std::min(a.end,end)-std::max(a.begin,start));
}

void Simulator::Advance(double t)
{
    auto& stats=protocol.metrics;
    for (auto& s:net.stations)
    {
        Interval work{};
        double power=0;
        if (active)
        {
            auto& op=*active;
            auto& h=op.hop;
            if (op.job.Local() && op.actor==s.id) { work={op.start,op.finish}; power=20; }
            if (s.id==h.from) { work=h.tx; power=net.modes[h.mode].transmit; }
            if (s.id==h.to) { work=h.rx; power=net.modes[h.mode].receive; }
        }
        double start=std::clamp(work.begin,now,t),end=std::clamp(work.end,now,t);
        s.charge=net.Charge(s.id,s.charge,now,start);
        if (start<end)
        {
            bool ok;
            s.charge=net.Charge(s.id,s.charge,start,end,power,&ok);
            stats.joules+=power*(end-start);
            if (!ok || !net.Online(s.id,(start+end)/2))
            {
                active->broken=true;
                active->reason="Срыв операции";
            }
        }
        s.charge=net.Charge(s.id,s.charge,end,t);
    }
    if (active && !active->job.Local())
    {
        auto& op=*active;
        auto& h=op.hop;
        auto advance=[&](Interval span,bool tx){
            double dt=Overlap(span,now,t);
            if (dt<=0) return;
            auto& done=tx ? op.emitted : op.received;
            double mid=std::max(now,span.begin)+dt*.5;
            auto link=net.Link(h.from,h.to,h.mode,mid);
            if (!link.usable || op.broken)
            {
                if (tx) op.reason="Обрыв излучения";
                else if (op.reason.empty()) op.reason="Обрыв приёма";
                op.broken=true;
                return;
            }
            std::size_t limit=t>=span.end ? op.frame.size() :
                std::size_t(op.frame.size()*(t-span.begin)/(span.end-span.begin));
            if (!tx) limit=std::min(limit,op.emitted);
            if (limit<=done) return;
            if (!tx && link.ber>0)
            {
                std::geometric_distribution<std::uint64_t> skip(link.ber);
                for (auto bit=skip(errors);bit<(limit-done)*8;bit+=1+skip(errors))
                    op.frame[done+bit/8]^=char(1u<<(bit%8));
            }
            (tx ? stats.emitted : stats.received)+=limit-done;
            done=limit;
        };
        advance(h.tx,true);
        advance(h.rx,false);
    }
    now=t;
}

void Simulator::Finish()
{
    Attempt op=std::move(*active);
    active.reset();
    auto& s=net.Get(op.actor);
    auto& j=op.job;
    if (j.Local())
    {
        if (!op.broken) protocol.Execute(net,s,j.request,now);
    }
    else
    {
        if (op.received!=op.frame.size() || Crc32c(op.frame)!=op.crc)
        {
            op.broken=true;
            if (op.reason.empty()) op.reason="Ошибка CRC-32C";
        }
        if (!op.broken)
        {
            j.visited.Append(op.actor);
            j.bytes=op.frame.substr(88);
            protocol.Receive(net.Get(op.hop.to),j,now);
        }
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
    Advance(next);
    if (active && now>=active->finish) Finish();
    for (int i=0;i<4;++i) if (now>=nextEvent[i]) { Trigger(net.sources[i]); Schedule(i); }
}

void Simulator::RunUntil(double time,int maxSteps)
{
    while (now<time && now<net.world.Limit() && maxSteps-->0) Step();
}
}
