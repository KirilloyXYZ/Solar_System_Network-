#include "Protocol.hpp"
#include "Science.hpp"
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
    auto& client=n.MutableStation(r.client);
    auto& worker=n.MutableStation(r.worker);
    if (!worker.science && r.science!=Kind::Fetch) throw std::invalid_argument("Нет прибора");
    if ((r.science!=Kind::Telemetry && r.science!=Kind::Camera && r.science!=Kind::Fetch) || !std::isfinite(r.expires) || std::isnan(r.deadline) || r.target<0 || r.target>=n.world.Count() || r.expires<=t)
        throw std::invalid_argument("Проверьте параметры задания");
    r.id=nextTask; r.created=t;
    bool remote=!local && client.id!=worker.id;
    auto j=Message(remote ? Kind::Command : r.science,r,r.worker,t);
    if (remote && client.Free()<j.Size()) throw std::runtime_error("Нет памяти для команды");
    (local ? worker : client).queue.Append(j);
    try { results.Append({r}); }
    catch (...) { auto& q=(local ? worker : client).queue; q.RemoveAt(q.GetLength()-1); throw; }
    ++nextTask;
    return r.id;
}

Id Protocol::Import(Station& s,std::string name,std::string bytes,Id task)
{
    if (s.Free()<bytes.size()) throw std::runtime_error("Недостаточно памяти для файла");
    File f{nextFile,std::move(name),std::move(bytes),{},task};
    f.hash=Sha256(f.bytes);
    s.files.Append(std::move(f));
    return nextFile++;
}

static std::size_t Blocks(std::size_t size) { return size/BlockSize+(size%BlockSize!=0); }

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
    auto fileCount=s.files.GetLength();
    auto queued=s.queue.GetLength();
    try
    {
        Id version=r.file;
        auto name=std::to_string(r.id);
        if (r.science==Kind::Camera)
            version=Import(s,"image-"+name+".ppm",Camera(n.world,s.site,r.target,t),r.id);
        if (r.science==Kind::Telemetry)
            version=Import(s,"telemetry-"+name+".csv",Telemetry(n,s,t),r.id);
        auto file=s.Find(version);
        if (!file) throw std::invalid_argument("Файл отсутствует у исполнителя");
        if (s.id==r.client)
        {
            result.delivered=t;
            result.bytes=file->bytes.size();
        }
        else
        {
            Outbox box;
            box.request=r; box.version=version;
            for (std::size_t i=0;i<Blocks(file->bytes.size());++i) box.pending.Append(i);
            Manifest(s,box,t);
            Fill(s,box,t);
            s.sent.Append(std::move(box));
        }
        result.executed=t;
    }
    catch (...)
    {
        while (s.queue.GetLength()>queued) s.queue.RemoveAt(s.queue.GetLength()-1);
        if (s.files.GetLength()>fileCount) s.files.RemoveAt(fileCount);
        throw;
    }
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
    // A final block verified exactly at expiry may complete; no new work starts then.
    if (t>r.expires || (t==r.expires && j.kind!=Kind::Block && j.kind!=Kind::Ack)) return;
    if (s.id!=j.destination)
    {
        j.since=j.wake=t;
        if (s.relay && s.Free()>=j.Size()) s.queue.Append(j);
        return;
    }
    if (j.kind==Kind::Command)
    {
        for (auto id:s.commands) if (id.id==r.id)
        {
            for (auto& box:s.sent) if (box.request.id==id.id) Manifest(s,box,t);
            return;
        }
        s.commands.Append({r.id,r.expires});
        try { s.queue.Append(Message(r.science,r,s.id,t)); }
        catch (...) { s.commands.RemoveAt(s.commands.GetLength()-1); throw; }
        return;
    }
    if (j.kind==Kind::Ack || j.kind==Kind::Missing)
    {
        for (auto& box:s.sent) if (box.request.id==r.id && box.version==j.version && !box.confirmed)
        {
            if (j.kind==Kind::Ack) { box.confirmed=true; return; }
            std::istringstream ids(j.bytes);
            std::size_t i;
            const auto* file=s.Find(j.version);
            if (!file) return;
            ArraySequence<std::size_t> missing;
            auto count=Blocks(file->bytes.size());
            while (ids>>i) if (i<count) missing.Append(i);
            if (!ids.eof() || !missing.GetLength()) return;
            std::sort(missing.begin(),missing.end());
            auto length=std::size_t(std::unique(missing.begin(),missing.end())-missing.begin());
            while (missing.GetLength()>length) missing.RemoveAt(missing.GetLength()-1);
            box.pending=std::move(missing); box.cursor=0;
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
    s.inbox.Append(std::move(a));
    if (!count) Complete(s,s.inbox.Get(s.inbox.GetLength()-1),t);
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
        for (auto i=s.commands.GetLength();i>0;--i)
            if (s.commands.Get(i-1).expires<=t) s.commands.RemoveAt(i-1);
        for (auto i=s.sent.GetLength();i>0;--i)
        {
            auto& box=s.sent.Get(i-1);
            if (box.confirmed || box.request.expires<=t) { s.sent.RemoveAt(i-1); continue; }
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
