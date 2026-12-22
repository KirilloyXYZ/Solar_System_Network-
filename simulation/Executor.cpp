#include "Executor.hpp"
#include "../network/Science.hpp"

namespace solar {
bool Executor::Prepare(Network& net,const Station& s,const Job& j,double now,Attempt& op,std::string& reason)
{
    if (active) throw std::logic_error("Исполнитель занят");
    if (!j.Local() && !net.CanStart(op.hop,j.Size(),now,reason)) return false;
    op.reservedFor=j.Local() ? s.id : op.hop.to;
    op.reserved=j.Local() ? Requirements(j.kind).storage :
        j.Size()+(op.hop.to!=j.destination ? sizeof(std::uint32_t) : 0);
    if (net.Get(op.reservedFor).Free()<op.reserved) { reason="Недостаточно памяти"; return false; }
    if (j.Local())
    {
        auto instrument=Requirements(j.kind);
        op.finish=now+instrument.seconds;
        bool ok=false;
        if (op.finish>net.world.Limit()) reason="Конец сценария";
        else
        {
            net.Charge(s.id,s.charge,now,op.finish,instrument.watts,&ok);
            if (!ok || s.charge<=0 || (!s.science && j.kind!=Kind::Fetch)) reason="Прибор недоступен";
            else if (j.kind==Kind::Fetch && !s.Find(j.request.file)) reason="Нет версии файла";
        }
        return reason.empty();
    }
    op.finish=op.hop.ready;
    op.frame=Encode(j);
    return true;
}

void Executor::Start(Network& net,Attempt op)
{
    // The scheduler just removed this job. Keep its bytes until a failed send can be retried.
    auto& receiver=net.MutableStation(op.reservedFor);
    auto& sender=net.MutableStation(op.actor);
    receiver.reserved+=op.reserved;
    if (!op.job.Local()) sender.reserved+=op.job.Size();
    active.emplace(std::move(op));
    net.busy=true;
}

Attempt Executor::Finish(Network& net)
{
    Attempt op=std::move(active.value());
    active.reset();
    net.busy=false;
    net.MutableStation(op.reservedFor).reserved-=op.reserved;
    if (!op.job.Local())
    {
        net.MutableStation(op.actor).reserved-=op.job.Size();
        if (op.received!=op.frame.size())
        {
            op.broken=true;
            if (op.reason.empty()) op.reason="Неполный кадр";
        }
    }
    return op;
}

static double Overlap(Interval a,double start,double end)
{
    return std::max(0.,std::min(a.end,end)-std::max(a.begin,start));
}

void Executor::Advance(Network& net,Metrics& stats,double now,double t)
{

    for (auto& s:net.stations)
    {
        Interval work{};
        double power=0;
        if (active)
        {
            auto& op=*active;
            auto& h=op.hop;
            if (op.job.Local() && !op.broken && op.actor==s.id) { work={op.start,op.finish}; power=Requirements(op.job.kind).watts; }
            if (s.id==h.from && !op.txStopped) { work=h.tx; power=net.GetMode(h.mode).transmit; }
            if (s.id==h.to && !op.rxStopped) { work=h.rx; power=net.GetMode(h.mode).receive; }
        }
        double start=std::clamp(work.begin,now,t),end=std::clamp(work.end,now,t);
        s.charge=net.Charge(s.id,s.charge,now,start);
        if (start<end)
        {
            bool online=net.Online(s.id,(start+end)/2),ok;
            double draw=online ? power : 0;
            s.charge=net.Charge(s.id,s.charge,start,end,draw,&ok);
            stats.joules+=draw*(end-start);
            if (!ok || !online)
            {
                active->broken=true;
                if (s.id==active->hop.from) active->txStopped=true;
                if (s.id==active->hop.to) active->rxStopped=true;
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
            auto link=net.Link(h.from,h.to,h.mode,mid,tx ? Phase::Transmit : Phase::Receive);
            bool& stopped=tx ? op.txStopped : op.rxStopped;
            if (!link.usable || stopped)
            {
                if (tx) op.reason="Обрыв излучения";
                else if (op.reason.empty()) op.reason="Обрыв приёма";
                stopped=true;
                op.broken=true;
                return;
            }
            std::size_t limit=t>=span.end ? op.frame.size() :
                std::size_t(op.frame.size()*(t-span.begin)/(span.end-span.begin));
            if (!tx) limit=std::min(limit,op.emitted);
            if (limit<=done) return;
            if (!tx && link.ber>0)
            {
                // Compare the sampled gap with the remaining bits before narrowing.
                // Very small BERs can produce a gap larger than any integer type.
                std::exponential_distribution<double> gap(-std::log1p(-link.ber));
                auto bits=(limit-done)*8;
                for (std::size_t bit=0;bit<bits;)
                {
                    double skip=gap(errors);
                    if (skip>=double(bits-bit)) break;
                    bit+=std::size_t(skip);
                    op.frame[done+bit/8]^=char(1u<<(bit%8));
                    ++bit;
                }
            }
            (tx ? stats.emitted : stats.received)+=limit-done;
            done=limit;
        };
        advance(h.tx,true);
        advance(h.rx,false);
    }

}

}
