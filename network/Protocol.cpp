#include "Protocol.hpp"
#include <CommonCrypto/CommonDigest.h>
#include <iomanip>
#include <sstream>
namespace solar
{
std::uint32_t Crc32c(std::string_view bytes)
{
    std::uint32_t crc=~0u;
    for (unsigned char c:bytes)
    {
        crc^=c;
        for (int i=0;i<8;++i) crc=(crc>>1)^((crc&1) ? 0x82f63b78u : 0);
    }
    return ~crc;
}

std::string Sha256(std::string_view bytes)
{
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    if (bytes.size()>UINT32_MAX) throw std::length_error("Слишком большой файл");
    CC_SHA256(bytes.data(),CC_LONG(bytes.size()),digest);
    std::ostringstream out;
    for (auto x:digest) out<<std::hex<<std::setfill('0')<<std::setw(2)<<int(x);
    return out.str();
}

std::string Encode(const Job& j)
{
    std::string bytes;
    auto put=[&](auto v){ bytes.append(reinterpret_cast<const char*>(&v),sizeof(v)); };
    const auto& r=j.request;
    put(j.kind); put(j.destination); put(j.version); put(j.index); put(r.id); put(r.file);
    put(r.client); put(r.worker); put(r.target); put(r.science); put(r.priority);
    put(r.created); put(r.deadline); put(r.expires);
    bytes.resize(88);
    bytes+=j.bytes;
    return bytes;
}

static std::string Camera(const World& w,Site site,int target,double t)
{
    constexpr int width=160,height=120;
    Vec centre=w.At(target,t).p,view=(w.Position(site,t)-centre).Unit();
    Vec u=view.Cross(std::abs(view.z)>.98 ? Vec{0,1,0}:Vec{0,0,1}).Unit(),v=view.Cross(u);
    Vec light=(centre*(-1)).Unit();
    std::string image="P6\n160 120\n255\n";
    for (int y=0;y<height;++y) for (int x=0;x<width;++x)
    {
        double a=(x-80)/53.,b=(y-60)/53.,r=a*a+b*b;
        if (r>1) { image.append("\x04\x08\x13",3); continue; }
        auto normal=u*a+v*b+view*sqrt(1-r);
        double shade=.05+.89*std::max(0.,normal.Dot(light));
        double bands=sin(normal.z*44+2*sin(normal.x*7)+target);
        double base=160+30*bands+20*sin(normal.y*29+normal.x*17);
        for (double value:{target==4 ? 240.:base,base*.87,target==3 ? 245.:base*.72})
            image.push_back(char(int(value*shade)));
    }
    return image;
}

static std::string Telemetry(const Network& n,const Station& s,double t)
{
    auto p=n.world.Position(s.site,t);
    double delta=std::min(1.,n.world.Limit()-t);
    auto v=delta>0 ? (n.world.Position(s.site,t+delta)-p)*(1/delta) : n.world.At(s.site.body,t).v;
    std::ostringstream out;
    out<<"tdb,station,x_km,y_km,z_km,vx_kms,vy_kms,vz_kms,charge_J,generation_W,free_bytes,episodes\n"
       <<std::setprecision(13)<<Calendar(n.world.epoch+t)<<','<<s.id<<','<<p.x<<','<<p.y<<','<<p.z
       <<','<<v.x<<','<<v.y<<','<<v.z<<','<<s.charge<<','<<n.Generation(s.id,t)<<','<<s.Free()<<','
       <<n.events.GetLength()<<'\n';
    return out.str();
}

Result& Protocol::Lookup(Id id)
{
    for (auto& r:results) if (r.request.id==id) return r;
    throw std::out_of_range("Нет задания");
}

Job Protocol::Message(Kind k,const Request& r,Address to,double t,Id version) const
{
    Job j;
    j.kind=k; j.request=r; j.destination=to; j.since=t; j.wake=t; j.version=version;
    if (k==Kind::Ack || k==Kind::Missing) j.request.deadline=INFINITY;
    return j;
}

Id Protocol::Submit(Network& n,Request r,double t,bool local)
{
    auto& client=n.Get(r.client);
    auto& worker=n.Get(r.worker);
    if (!worker.science && r.science!=Kind::Fetch) throw std::invalid_argument("Нет прибора");
    if (r.science>Kind::Fetch || r.target<0 || r.target>=n.world.Count() || r.expires<=t)
        throw std::invalid_argument("Проверьте параметры задания");
    r.id=nextTask++; r.created=t;
    bool remote=!local && client.id!=worker.id;
    auto j=Message(remote ? Kind::Command : r.science,r,r.worker,t);
    if (remote && client.Free()<j.Size()) throw std::runtime_error("Нет памяти для команды");
    (local ? worker : client).queue.Append(j);
    results.Append({r});
    return r.id;
}

Id Protocol::Import(Station& s,std::string name,std::string bytes,Id task)
{
    if (s.Free()<bytes.size()) throw std::runtime_error("Недостаточно памяти для файла");
    File f{nextFile++,std::move(name),std::move(bytes),{},task};
    f.hash=Sha256(f.bytes);
    s.files.Append(f);
    return f.id;
}

static std::size_t Blocks(std::size_t size) { return (size+BlockSize-1)/BlockSize; }

void Protocol::Manifest(Station& s,Outbox& box,double t)
{
    auto f=s.Find(box.version);
    if (!f) return;
    Job j=Message(Kind::Manifest,box.request,box.request.client,t,f->id);
    j.bytes=std::to_string(f->bytes.size())+" "+std::to_string(Blocks(f->bytes.size()))+" "+
            std::to_string(BlockSize)+" "+f->hash+" "+f->name;
    if (s.Free()<j.Size()) { box.retry=t+60; return; }
    s.queue.Append(j);
    box.retry=t+timeout;
}

void Protocol::Fill(Station& s,Outbox& box,double t)
{
    auto f=s.Find(box.version);
    if (!f || box.confirmed) return;
    while (box.cursor<box.pending.GetLength())
    {
        auto index=box.pending.Get(box.cursor);
        Job j=Message(Kind::Block,box.request,box.request.client,t,f->id);
        j.index=index;
        j.bytes=f->bytes.substr(index*BlockSize,BlockSize);
        if (s.Free()<j.Size()) break;
        s.queue.Append(j);
        ++box.cursor;
        if (box.cursor%8==0) break;
    }
}

void Protocol::Execute(Network& n,Station& s,const Request& r,double t)
{
    auto& result=Lookup(r.id);
    if (std::isfinite(result.executed)) return;
    Id version=r.file;
    auto name=std::to_string(r.id);
    if (r.science==Kind::Camera)
        version=Import(s,"image-"+name+".ppm",Camera(n.world,s.site,r.target,t),r.id);
    if (r.science==Kind::Telemetry)
        version=Import(s,"telemetry-"+name+".csv",Telemetry(n,s,t),r.id);
    auto f=s.Find(version);
    if (!f) throw std::invalid_argument("Файл отсутствует у исполнителя");
    result.executed=t;
    if (s.id==r.client)
    {
        result.delivered=t; result.bytes=f->bytes.size();
        return;
    }
    Outbox box;
    box.request=r; box.version=version;
    for (std::size_t i=0;i<Blocks(f->bytes.size());++i) box.pending.Append(i);
    Manifest(s,box,t);
    Fill(s,box,t);
    s.sent.Append(box);
}

void Protocol::Complete(Station& s,Assembly& a,double t)
{
    if (a.done || a.count==a.received.GetLength())
    {
        if (!a.done && Sha256(a.bytes)!=a.hash)
        {
            a.count=0;
            for (auto& bit:a.received) bit=false;
        }
        else
        {
            if (!a.done)
            {
                auto& result=Lookup(a.request.id);
                if (!s.Find(a.version)) s.files.Append({a.version,a.name,a.bytes,a.hash,a.request.id});
                result.delivered=t; result.bytes=a.bytes.size();
                std::string().swap(a.bytes);
                a.done=true;
            }
            auto ack=Message(Kind::Ack,a.request,a.request.worker,t,a.version);
            if (s.Free()>=ack.Size()) s.queue.Append(ack);
            return;
        }
    }
    auto missing=Message(Kind::Missing,a.request,a.request.worker,t,a.version);
    for (std::size_t i=0;i<a.received.GetLength();++i)
        if (!a.received.Get(i)) missing.bytes+=std::to_string(i)+" ";
    if (s.Free()>=missing.Size()) s.queue.Append(missing);
}

void Protocol::Receive(Station& s,Job j,double t)
{
    const auto& r=j.request;
    if (t>r.expires) return;
    if (s.id!=j.destination)
    {
        j.since=j.wake=t;
        if (s.relay && s.Free()>=j.Size()) s.queue.Append(j);
        return;
    }
    if (j.kind==Kind::Command)
    {
        for (auto id:s.commands) if (id==r.id)
        {
            for (auto& box:s.sent) if (box.request.id==id) Manifest(s,box,t);
            return;
        }
        s.commands.Append(r.id);
        s.queue.Append(Message(r.science,r,s.id,t));
        return;
    }
    if (j.kind==Kind::Ack || j.kind==Kind::Missing)
    {
        for (auto& box:s.sent) if (box.request.id==r.id && box.version==j.version && !box.confirmed)
        {
            if (j.kind==Kind::Ack) { box.confirmed=true; return; }
            std::istringstream ids(j.bytes);
            std::size_t i;
            box.pending.Clear(); box.cursor=0;
            while (ids>>i) if (i<Blocks(s.Find(j.version)->bytes.size())) box.pending.Append(i);
            Fill(s,box,t);
            box.retry=t+timeout;
        }
        return;
    }
    for (auto& a:s.inbox) if (a.version==j.version && a.request.id==r.id)
    {
        if (j.kind==Kind::Manifest) { Complete(s,a,t); return; }
        if (j.kind!=Kind::Block || a.done || j.index>=a.received.GetLength() || a.received.Get(j.index)) return;
        auto begin=j.index*BlockSize;
        if (j.bytes.size()!=std::min(BlockSize,a.bytes.size()-begin)) return;
        a.bytes.replace(begin,j.bytes.size(),j.bytes);
        a.received.Get(j.index)=true;
        if (++a.count==a.received.GetLength()) Complete(s,a,t);
        return;
    }
    if (j.kind!=Kind::Manifest) return;
    std::istringstream in(j.bytes);
    std::size_t size,count,block;
    Assembly a;
    if (!(in>>size>>count>>block>>a.hash) || size>s.Free() || count!=Blocks(size) || block!=BlockSize) return;
    std::getline(in>>std::ws,a.name);
    a.request=r; a.version=j.version;
    a.bytes.resize(size);
    for (std::size_t i=0;i<count;++i) a.received.Append(false);
    if (!count) Complete(s,a,t);
    s.inbox.Append(a);
}

void Protocol::Maintain(Network& n,double t)
{
    for (auto& result:results)
        if (result.request.expires<=t && !std::isfinite(result.delivered)) result.expired=true;
    for (auto& s:n.stations)
    {
        for (std::size_t i=s.queue.GetLength();i>0;--i)
            if (s.queue.Get(i-1).request.expires<=t) s.queue.RemoveAt(i-1);
        for (std::size_t i=s.inbox.GetLength();i>0;--i)
            if (s.inbox.Get(i-1).request.expires<=t) s.inbox.RemoveAt(i-1);
        for (auto& box:s.sent)
        {
            if (box.confirmed || box.request.expires<=t) continue;
            Fill(s,box,t);
            if (box.retry<=t) { Manifest(s,box,t); ++metrics.retries; }
        }
    }
}

double Protocol::Next(const Network& n,double t) const
{
    double next=INFINITY;
    for (auto& r:results) if (r.request.expires>t) next=std::min(next,r.request.expires);
    for (auto& s:n.stations)
    {
        for (auto& j:s.queue) if (j.wake>t) next=std::min(next,j.wake);
        for (auto& b:s.sent) if (!b.confirmed && b.retry>t && b.retry<b.request.expires)
            next=std::min(next,b.retry);
    }
    return next;
}
}
