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
    sim->net.SetForecast(1800);
    sim->net.Add("A",{3,0,0,1000});
    sim->net.Add("B",{3,1,0,1000});
    sim->net.Add("C",{3,2,0,1000});
    sim->net.Refresh(0);
    return sim;
}

void CheckIdentity()
{
    auto s=TestNet(7);
    auto& n=s->net;
    Job job;
    job.destination=2;
    job.request.expires=300;
    auto choice=Decide(n,job,1,0,{});
    Require(choice.selected>=0,"No initial route");
    auto hop=choice.alternatives.Get(choice.selected).hops.Get(0);
    std::string reason;
    Require(n.CanStart(hop,job.Size(),0,reason),"Valid hop rejected");
    auto tooShort=hop;
    tooShort.tx.end=tooShort.tx.begin;
    Require(!n.CanStart(tooShort,job.Size(),0,reason),"Truncated transmission interval accepted");
    n.Disconnect(hop.from,hop.to);
    n.Connect(hop.from,hop.to,true);
    n.Refresh(0);
    Require(!n.CanStart(hop,job.Size(),0,reason) && !reason.empty(),"Old arc accepted");
}

void CheckRepeatability()
{
    auto first=TestNet(71),second=TestNet(71);
    for (auto* s:{first.get(),second.get()})
    {
        auto source=s->net.Sources()[2]; source.target=3; source.perDay=500;
        s->ConfigureSource(2,source);
        auto file=s->ImportFile(1,"sample",std::string(60000,'a'));
        s->SendFile(1,2,file,900);
    }
    for (int i=0;i<100;++i) first->Step();
    for (int i=0;i<10;++i) for (int j=0;j<10;++j) second->Step();
    Require(first->now==second->now,"Clock depends on batch size");
    Require(first->net.Events().GetLength()>0,"No events generated");
    Require(first->net.Events().GetLength()==second->net.Events().GetLength(),"Event count differs");
    for (std::size_t i=0;i<first->net.Events().GetLength();++i)
        Require(first->net.Events().Get(i).start==second->net.Events().Get(i).start,"Event sequence differs");
    Require(first->protocol.results.Get(0).bytes==60000 &&
            first->protocol.results.Get(0).delivered==second->protocol.results.Get(0).delivered,"Delivery differs");
}

void CheckIntegrity()
{
    auto sim=TestNet(9);
    auto& p=sim->protocol;
    auto& a=NetworkFixture::StationAt(sim->net,1);
    auto& b=NetworkFixture::StationAt(sim->net,2);
    auto id=p.Import(a,"binary",std::string("a\0b",3));
    sim->SendFile(1,2,id,300);
    auto r=a.queue.Get(0).request;
    a.queue.Clear();
    p.Execute(sim->net,a,r,1);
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
        auto source=run->net.Sources()[1]; source.perDay=50;
        run->ConfigureSource(1,source);
        Request r;
        r.client=1; r.worker=2;
        run->Submit(r);
        run->Step();
        Require(run->active.has_value(),"No command");
    }
    auto& x=s->active->hop;
    auto& y=t->active->hop;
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
