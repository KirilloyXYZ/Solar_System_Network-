#include "Network.hpp"
namespace solar
{
std::size_t Station::Used() const
{
    std::size_t size=0;
    for (auto& f:files) size+=f.bytes.size();
    for (auto& a:inbox) size+=a.bytes.size();
    for (auto& j:queue) if (!j.Local()) size+=j.Size();
    return size;
}

const File* Station::Find(Id id) const
{
    for (auto& f:files) if (f.id==id) return &f;
    return nullptr;
}

Station& Network::Get(Address a)
{
    auto i=graph.FindVertexIndex(a);
    if (!i) throw std::out_of_range("Станция удалена");
    return stations.Get(*i);
}

const Station& Network::Get(Address a) const
{
    return const_cast<Network*>(this)->Get(a);
}

Address Network::Add(std::string name, Site site,bool connect)
{
    if (site.body<1 || site.body>=world.Count() || name.empty() || site.height<0 ||
        std::abs(site.latitude)>90) throw std::invalid_argument("Проверьте размещение станции");
    Station station;
    station.id=nextAddress++;
    station.name=std::move(name);
    station.site=site;
    auto id=station.id;
    stations.Append(station);
    try
    {
        graph.AddVertex(id,id);
        if (connect) for (auto& other:stations) if (other.id!=id)
        {
            graph.AddArc(id,other.id,{});
            graph.AddArc(other.id,id,{});
        }
    }
    catch (...)
    {
        if (graph.ContainsVertex(id)) graph.RemoveVertex(id);
        stations.RemoveAt(stations.GetLength()-1);
        throw;
    }
    Invalidate();
    return id;
}

void Network::Remove(Address a)
{
    auto index=graph.FindVertexIndex(a);
    if (!index) throw std::out_of_range("Неизвестная станция");
    graph.RemoveVertex(a);
    auto last=stations.GetLength()-1;
    if (*index!=last) std::swap(stations.Get(*index),stations.Get(last));
    stations.RemoveAt(last);
    Invalidate();
}

void Network::Connect(Address a,Address b,bool enable)
{
    if (graph.ContainsArc(a,b)) graph.SetArcData(a,b,{enable,{}});
    else graph.AddArc(a,b,{enable,{}});
    Invalidate();
}

bool Network::Affects(const Source& source,Address a,double t,int mode) const
{
    if (mode>=0 && source.band>=0 && source.band!=mode) return false;
    if (!source.target || source.target==a) return true;
    if (source.radius<=0 || !graph.ContainsVertex(source.target)) return false;
    return (world.Position(Get(source.target).site,t)-world.Position(Get(a).site,t)).Length()<=source.radius;
}

bool Network::Failed(Address a,double t,Hazard kind) const
{
    for (auto& e:events)
        if (e.source.kind==kind && t>=e.start && t<e.start+e.source.duration &&
            e.source.strength>0 && Affects(e.source,a,t)) return true;
    return false;
}

bool Network::Online(Address a,double t) const
{
    auto& s=Get(a);
    return s.enabled && world.Exists(s.site.body,t) && !Failed(a,t,Hazard::Terminal) && !Failed(a,t,Hazard::Power);
}

double Network::Generation(Address a,double t) const
{
    auto& s=Get(a);
    if (!world.Exists(s.site.body,t) || Failed(a,t,Hazard::Power)) return 0;
    if (!s.area) return s.independent;
    auto p=world.Position(s.site,t);
    double r=p.Length()/AU;
    return s.independent+1361*s.area*s.efficiency*world.Sunlight(p,t,s.site.body)/(r*r);
}

double Network::Charge(Address a,double energy,double start,double end,double load,bool* ok) const
{
    auto& s=Get(a);
    if (ok) *ok=s.base+load<=s.peak;
    for (double t=start;t<end;)
    {
        double next=std::min(t+120,end);
        for (auto& e:events) if (e.source.kind==Hazard::Power)
            for (double edge:{e.start,e.start+e.source.duration}) if (edge>t) next=std::min(next,edge);
        double mid=(t+next)*.5;
        energy+=(Generation(a,mid)-s.base-load)*(next-t);
        if (ok && (energy<0 || Failed(a,mid,Hazard::Power))) *ok=false;
        energy=std::clamp(energy,0.,s.capacity);
        t=next;
    }
    return energy;
}

Radio Network::Link(Address a,Address b,int m,double t) const
{
    const auto& x=Get(a);
    const auto& y=Get(b);
    const auto& mode=modes.at(m);
    if (!(x.bands&y.bands&(1<<m)) || !Online(a,t) || !Online(b,t)) return {};
    Vec p=world.Position(x.site,t),q=world.Position(y.site,t);
    double distance=(p-q).Length();
    if (distance<.001 || !world.Clear(p,q,t,x.site.body,y.site.body)) return {};
    double loss=2;
    for (auto& event:events)
    {
        auto& s=event.source;
        if (s.kind!=Hazard::Storm && s.kind!=Hazard::Noise) continue;
        if (!Affects(s,a,t,m) && !Affects(s,b,t,m)) continue;
        double age=t-event.start;
        auto active=[&](double delay){return age>=delay && age<delay+s.duration;};
        if (s.kind==Hazard::Noise && active(0)) loss+=s.strength*60;
        if (s.kind==Hazard::Storm)
        {
            double r=std::min(p.Length(),q.Length());
            if (active(r/C)) loss+=35*s.strength;
            if (active(SegmentDistance(p,q,{})/800)) loss+=20*s.strength;
        }
    }
    double ratio=C/(4*Pi*distance*mode.frequency);
    double signal=mode.watts*std::pow(10.,(x.gain+y.gain-loss)/10)*ratio*ratio;
    double density=1.380649e-23*y.noiseK;
    double limit=mode.bandwidth*std::log2(1+signal/(density*mode.bandwidth));
    double ber=.5*std::erfc(std::sqrt(signal/(density*mode.rate)));
    return {distance/C,ber,mode.rate<=limit && ber<=mode.maxBer};
}

Channel Network::Profile(Address a,Address b,double now,double end) const
{
    Channel out;
    for (int m=0;m<2;++m)
    {
        auto last=Link(a,b,m,now);
        double open=now;
        for (double t=now;t<end;)
        {
            double next=std::min(end,t+sample);
            for (auto& e:events) for (double edge:{e.start,e.start+e.source.duration})
                if (edge>t) next=std::min(next,edge);
            auto r=Link(a,b,m,next);
            if (last.usable!=r.usable)
            {
                double lo=t,hi=next;
                while (hi-lo>.02)
                {
                    double mid=(lo+hi)/2;
                    if (Link(a,b,m,mid).usable==last.usable) lo=mid;
                    else hi=mid;
                }
                if (last.usable) out.contacts.Append({m,{open,hi},last.delay,last.ber});
                else open=hi;
            }
            if (r.usable && next==end) out.contacts.Append({m,{open,end},r.delay,r.ber});
            last=r; t=next;
        }
    }
    return out;
}

void Network::Refresh(double now)
{
    double end=std::min(now+horizon,world.Limit());
    bool rebuild=now<cachedAt || now>=validUntil || validUntil-now<horizon*.5;
    for (auto& s:stations) graph.SetVertexActive(s.id,Online(s.id,now) && s.charge>0);
    for (auto& x:stations) for (auto& y:stations)
    {
        auto a=x.id,b=y.id;
        if (!graph.ContainsArc(a,b)) continue;
        bool enabled=graph.GetArcData(a,b).enabled;
        if (enabled && rebuild) graph.SetArcData(a,b,Profile(a,b,now,end));
        bool active=enabled && graph.IsVertexActive(a) && graph.IsVertexActive(b) &&
                    (Link(a,b,0,now).usable || Link(a,b,1,now).usable);
        graph.SetArcActive(a,b,active);
    }
    if (rebuild) { validUntil=end; cachedAt=now; }
}

bool Network::CanStart(const Hop& h,std::size_t size,double now,std::string& error) const
{
    auto fail=[&](const char* why){error=why; return false;};
    if (!graph.ContainsArc(h.from,h.to) || graph.GetArcId(h.from,h.to)!=h.arc ||
        !graph.GetArcData(h.from,h.to).enabled) return fail("Канал удалён или заменён");
    auto& x=Get(h.from);
    auto& y=Get(h.to);
    auto& mode=modes.at(h.mode);
    if (y.Free()<size) return fail("Недостаточно памяти");
    if (h.tx.begin!=now || h.ready>world.Limit() || h.tx.end>h.window.end ||
        !Link(h.from,h.to,h.mode,now).usable) return fail("Окно закрыто");
    bool tx,rx;
    Charge(h.from,x.charge,now,h.tx.end,mode.transmit,&tx);
    double arrival=Charge(h.to,y.charge,now,h.rx.begin);
    Charge(h.to,arrival,h.rx.begin,h.rx.end,mode.receive,&rx);
    if (!tx || !rx || x.charge<=0 || arrival<=0) return fail("Недостаточно энергии или мощности");
    return true;
}

double Network::NextChange(double t) const
{
    double result=world.Limit();
    for (auto& e:events)
        if (e.start+e.source.duration>t) result=std::min(result,e.start+e.source.duration);
    for (std::size_t i=0;i<graph.GetVertexCount();++i)
        graph.ForEachOutgoing(i,[&](auto arc){
            for (auto& w:arc.data.contacts) for (double time:{w.time.begin,w.time.end})
                if (time>t) result=std::min(result,time);
        },ArcFilter::All);
    return result;
}
}
