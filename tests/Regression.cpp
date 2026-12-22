#include "NetworkFixture.hpp"
#include "../simulation/Simulator.hpp"
#include <stdexcept>
#include <iostream>
#include <cmath>

namespace
{
using namespace solar;

void Require(bool value,const char* reason)
{
    if (!value) throw std::runtime_error(reason);
}

std::unique_ptr<Simulator> TestNet(unsigned seed)
{
    Config cfg;
    cfg.environment=seed;
    cfg.rate=0;
    auto sim=std::make_unique<Simulator>(cfg,false);
    sim->EditNetwork().SetForecast(1800);
    sim->EditNetwork().Add("A",{3,0,0,1000});
    sim->EditNetwork().Add("B",{3,1,0,1000});
    sim->EditNetwork().Add("C",{3,2,0,1000});
    sim->EditNetwork().Refresh(0);
    return sim;
}

void CheckIdentity()
{
    auto s=TestNet(7);
    auto& n=s->EditNetwork();
    Job job;
    job.destination=2;
    job.request.expires=300;
    auto choice=Decide(n,job,1,0,{});
    Require(choice.selected>=0,"No initial route");
    auto hop=choice.alternatives.Get(choice.selected).hops.Get(0);
    std::string reason;
    Require(n.CanStart(hop,job,0,reason),"Valid hop rejected");
    auto tooShort=hop;
    tooShort.tx.end=tooShort.tx.begin;
    Require(!n.CanStart(tooShort,job,0,reason),"Truncated transmission interval accepted");
    n.Disconnect(hop.from,hop.to);
    n.Connect(hop.from,hop.to,true);
    n.Refresh(0);
    Require(!n.CanStart(hop,job,0,reason) && !reason.empty(),"Old arc accepted");
}

void CheckRepeatability()
{
    auto first=TestNet(71),second=TestNet(71);
    for (auto* s:{first.get(),second.get()})
    {
        auto source=s->Net().Sources()[2]; source.target=3; source.perDay=500;
        s->ConfigureSource(2,source);
        auto file=s->ImportFile(1,"sample",std::string(60000,'a'));
        s->SendFile(1,2,file,900);
    }
    for (int i=0;i<100;++i) first->Step();
    for (int i=0;i<10;++i) for (int j=0;j<10;++j) second->Step();
    Require(first->Now()==second->Now(),"Clock depends on batch size");
    Require(first->Net().Events().GetLength()>0,"No events generated");
    Require(first->Net().Events().GetLength()==second->Net().Events().GetLength(),"Event count differs");
    for (std::size_t i=0;i<first->Net().Events().GetLength();++i)
        Require(first->Net().Events().Get(i).start==second->Net().Events().Get(i).start,"Event sequence differs");
    Require(first->Transport().results.Get(0).bytes==60000 &&
            first->Transport().results.Get(0).delivered==second->Transport().results.Get(0).delivered,"Delivery differs");
}

void CheckIntegrity()
{
    auto sim=TestNet(9);
    Protocol p;
    auto& a=NetworkFixture::StationAt(sim->EditNetwork(),1);
    auto& b=NetworkFixture::StationAt(sim->EditNetwork(),2);
    auto id=p.Import(a,"binary",std::string("a\0b",3));
    Request request; request.worker=1; request.client=2; request.science=Kind::Fetch;
    request.file=id; request.expires=300;
    p.Submit(sim->EditNetwork(),request,0,true);
    auto r=a.queue.Get(0).request;
    a.queue.Clear();
    p.Execute(sim->EditNetwork(),a,r,1);
    p.OnStarted(a,a.queue.Get(0),1);
    p.Maintain(sim->EditNetwork(),1);
    auto manifest=a.queue.Get(0),block=a.queue.Get(1);
    auto copy=block;
    copy.bytes[0]^=1;
    auto wire=Encode(block);
    wire[FrameHeaderSize]^=1;
    Require(!Decode(wire),"Bit flip was not detected");
    p.Receive(b,manifest,2);
    p.Receive(b,copy,3);
    Require(!b.Find(id) && b.queue.GetLength() && b.queue.Get(0).kind==Kind::Missing,"Corrupt file accepted");
    p.Receive(b,block,4);
    Require(b.Find(id) && b.Find(id)->bytes==std::string("a\0b",3),"Repair failed");
}

void CheckHiddenFuture()
{
    auto s=TestNet(1), t=TestNet(99);
    for (auto* run:{s.get(),t.get()})
    {
        auto source=run->Net().Sources()[1]; source.perDay=50;
        run->ConfigureSource(1,source);
        Request r;
        r.client=1; r.worker=2;
        run->Submit(r);
        run->Step();
        Require(run->Active().has_value(),"No command");
    }
    auto& x=s->Active()->hop;
    auto& y=t->Active()->hop;
    Require(x.to==y.to && x.mode==y.mode && x.ready==y.ready,"Planner saw hidden future");
}
}

int main()
{
    try
    {
        solar::LoadKernels("data/kernels");
        CheckIdentity();
        CheckRepeatability();
        CheckIntegrity();
        CheckHiddenFuture();
        std::cout<<"Regression tests passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
