#include "Network.hpp"
namespace solar
{
std::size_t Station::Used() const
{
    std::size_t size=reserved;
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

Station& Network::MutableStation(Address a)
{
    auto i=graph.FindVertexIndex(a);
    if (!i) throw std::out_of_range("Станция удалена");
    return stations.Get(*i);
}

const Station& Network::Get(Address a) const
{
    auto i=graph.FindVertexIndex(a);
    if (!i) throw std::out_of_range("Станция удалена");
    return stations.Get(*i);
}

static void ValidateMode(const Mode& m)
{
    if (!(m.rate>0 && m.frequency>0 && m.bandwidth>0 && m.watts>0 && m.transmit>=m.watts &&
          m.receive>=0 && m.maxBer>=0 && m.maxBer<=1) || !std::isfinite(m.rate+m.frequency+m.bandwidth+m.watts+m.transmit+m.receive) || m.name.empty())
        throw std::invalid_argument("Некорректный радиорежим");
}

int Network::AddMode(Mode mode)
{
    ValidateMode(mode);
    modes.Append(std::move(mode));
    Invalidate();
    return ModeCount()-1; // IDs are append-only.
}

void Network::ConfigureMode(int id,Mode mode)
{
    RequireIdle();
    ValidateMode(mode);
    modes.Get(id)=std::move(mode);
    Invalidate();
}

void Network::ConfigureStation(Address id,StationSettings settings)
{
    RequireIdle();
    auto& s=MutableStation(id);
    if (!(settings.capacity>0 && settings.charge>=0 && settings.charge<=settings.capacity &&
          settings.peak>=0 && settings.base>=0 && settings.independent>=0 && settings.area>=0 &&
          settings.every>=0 && settings.threshold>=0 && settings.threshold<=1 &&
          std::isfinite(settings.capacity+settings.peak+settings.base+settings.independent+settings.area+
                        settings.noiseK+std::abs(settings.gain)+settings.every) && settings.memory>=s.Used() && settings.noiseK>0 && settings.efficiency>=0 && settings.efficiency<=1))
        throw std::invalid_argument("Некорректные параметры станции");
    static_cast<StationSettings&>(s)=std::move(settings);
    Invalidate();
}

Address Network::Add(std::string name, Site site,bool connect)
{
    RequireIdle();
    if (site.body<1 || site.body>=world.Count() || name.empty() || site.height<0 ||
        !std::isfinite(site.height+std::abs(site.longitude)+std::abs(site.latitude)) ||
        std::abs(site.latitude)>90) throw std::invalid_argument("Проверьте размещение станции");
    if (nextAddress==std::numeric_limits<Address>::max()) throw std::length_error("Station address overflow");
    Station station;
    station.id=nextAddress;
    for (int m=0;m<ModeCount();++m) station.bands.Append(true);
    station.name=std::move(name);
    station.site=site;
    auto id=station.id;
    stations.Append(std::move(station));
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
    ++nextAddress;
    return id;
}

void Network::Remove(Address a)
{
    RequireIdle();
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
    RequireIdle();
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

Radio Network::Link(Address a,Address b,int m,double t,Phase phase) const
{
    const auto& x=Get(a);
    const auto& y=Get(b);
    const auto& mode=GetMode(m);
    if ((phase!=Phase::Receive && !world.Exists(x.site.body,t)) || !world.Exists(y.site.body,t) || (!x.Supports(m) || !y.Supports(m)) || (phase!=Phase::Receive && !Online(a,t)) || (phase!=Phase::Transmit && !Online(b,t))) return {};
    Vec p=world.Position(x.site,t),q=world.Position(y.site,t);
    double distance=(p-q).Length();
    if (distance<.001 || !world.Clear(p,q,t,x.site.body,y.site.body)) return {};
    double loss=0;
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
            if (active(StormDelay(p,q,false))) loss+=35*s.strength;
            if (active(StormDelay(p,q,true))) loss+=20*s.strength;
        }
    }
    return EvaluateRadio(mode,x.gain+y.gain,y.noiseK,distance,loss);
}

Radio EvaluateRadio(const Mode& mode,double antennaGain,double noiseK,double distance,double lossDb)
{
    constexpr double systemLossDb=2;
    double ratio=C/(4*Pi*distance*mode.frequency);
    double signal=mode.watts*std::pow(10.,(antennaGain-systemLossDb-lossDb)/10)*ratio*ratio;
    double density=1.380649e-23*noiseK;
    double limit=mode.bandwidth*std::log2(1+signal/(density*mode.bandwidth));
    double ber=.5*std::erfc(std::sqrt(signal/(density*mode.rate)));
    return {distance/C,ber,mode.rate<=limit && ber<=mode.maxBer};
}

double Network::NextProbe(Address a,Address b,double start,double end) const
{
    double next=std::min(end,start+sample);
    const auto x=Get(a).site,y=Get(b).site;
    for (const auto& e:events) for (double edge:{e.start,e.start+e.source.duration})
    {
        if (edge>start) next=std::min(next,edge);
        if (e.source.kind!=Hazard::Storm || edge>=next || !world.Exists(x.body,start) || !world.Exists(y.body,start)) continue;
        for (bool plasma:{false,true})
        {
            auto arrived=[&](double t){
                return t-edge>=StormDelay(world.Position(x,t),world.Position(y,t),plasma);
            };
            if (arrived(start) || !arrived(next)) continue;
            double lo=start,hi=next;
            while (hi-lo>1e-6)
            {
                double mid=(lo+hi)*.5;
                if (arrived(mid)) hi=mid; else lo=mid;
            }
            next=hi;
        }
    }
    return world.OccultationProbe(x,y,start,next);
}

Channel Network::Profile(Address a,Address b,double now,double end) const
{
    Channel out;
    for (int m=0;m<ModeCount();++m)
    {
        auto last=Link(a,b,m,now,Phase::Transmit);
        double open=now;
        for (double t=now;t<end;)
        {
            double next=NextProbe(a,b,t,end);
            auto r=Link(a,b,m,next,Phase::Transmit);
            if (last.usable!=r.usable)
            {
                double lo=t,hi=next;
                while (hi-lo>.02)
                {
                    double mid=(lo+hi)/2;
                    if (Link(a,b,m,mid,Phase::Transmit).usable==last.usable) lo=mid;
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
    bool rebuild=now<cachedAt || validUntil<now || (validUntil<world.Limit() && validUntil-now<horizon*.5);
    for (auto& s:stations) graph.SetVertexActive(s.id,Online(s.id,now) && s.charge>0);
    for (std::size_t i=0;i<graph.GetVertexCount();++i)
        for (std::size_t j=0;j<graph.GetOutgoingCount(i);++j)
        {
            auto arc=graph.GetOutgoing(i,j);
            auto a=graph.GetVertexKey(i), b=graph.GetVertexKey(arc.to);
            bool enabled=arc.Data().enabled;
            bool active=false;
            if (enabled && graph.IsVertexActive(a) && graph.IsVertexActive(b))
                for (int m=0;m<ModeCount() && !active;++m) active=Link(a,b,m,now).usable;
            std::optional<Channel> profile;
            if (enabled && rebuild) profile=Profile(a,b,now,end);
            graph.UpdateOutgoing(i,j,active,std::move(profile));
        }
    if (rebuild) { validUntil=end; cachedAt=now; }
}

bool Network::CanUse(Address from,Address to,int mode,Interval span,Phase phase) const
{
    if (!(span.begin>=0 && span.end>=span.begin && span.end<=world.Limit())) return false;
    // Half-open intervals allow a terminal failure exactly after the last byte.
    for (double t=span.begin;t<span.end;)
    {
        if (!Link(from,to,mode,t,phase).usable) return false;
        double next=NextProbe(from,to,t,span.end);
        if (!Link(from,to,mode,std::nextafter(next,t),phase).usable) return false;
        t=next;
    }
    return true;
}

bool Network::CanStart(const Hop& h,std::size_t size,double now,std::string& error) const
{
    auto fail=[&](const char* why){error=why; return false;};
    if (!graph.ContainsArc(h.from,h.to) || graph.GetArcId(h.from,h.to)!=h.arc ||
        !graph.GetArcData(h.from,h.to).enabled) return fail("Канал удалён или заменён");
    auto& x=Get(h.from);
    auto& y=Get(h.to);
    if (h.mode<0 || h.mode>=ModeCount()) return fail("Радиорежим недоступен");
    auto& mode=GetMode(h.mode);
    auto radio=Link(h.from,h.to,h.mode,now,Phase::Transmit);
    double duration=8.*size/mode.rate;
    double rxStart=now+radio.delay;
    if (!radio.usable || h.tx.begin!=now || h.tx.end!=now+duration ||
        h.rx.begin!=rxStart || h.rx.end!=rxStart+duration || h.ready!=h.rx.end+FrameProcessingTime)
        return fail("Параметры передачи изменились");
    if (y.Free()<size) return fail("Недостаточно памяти");
    if (h.tx.begin<h.window.begin || h.ready>world.Limit() || h.tx.end>h.window.end ||
        !CanUse(h.from,h.to,h.mode,h.tx,Phase::Transmit) || !CanReceive(h.from,h.to,h.mode,h.rx)) return fail("Окно закрыто");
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
            for (auto& w:arc.Data().contacts) for (double time:{w.time.begin,w.time.end})
                if (time>t) result=std::min(result,time);
        },ArcFilter::All);
    return result;
}
}
