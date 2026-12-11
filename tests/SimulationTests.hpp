#pragma once
#include "../simulation/Simulator.hpp"

inline void TestSimulation()
{
    using namespace solar;
    Config cfg; cfg.rate=0;
    auto create=[&]{
        auto sim=std::make_unique<Simulator>(cfg,false);
        sim->net.horizon=3600;
        sim->net.Add("A",{3,0,0,1000});
        sim->net.Add("B",{3,2,0,1000});
        sim->net.Add("C",{3,4,0,1000});
        return sim;
    };
    auto sim=create();
    auto& s=*sim;
    Request r; r.worker=2; r.client=1; r.target=4; r.science=Kind::Camera;
    auto id=s.Submit(r);
    s.Step();
    Check(s.active && s.active->actor==1 && s.net.Get(2).queue.GetLength()==0,"Remote command");
    while (s.active) s.Step();
    Check(s.net.Get(2).files.GetLength()==0 && s.net.Get(2).queue.GetLength()==1,"Causality");
    for (int k=0;k<100 && !std::isfinite(s.protocol.Lookup(id).delivered);++k) s.Step();
    Check(s.net.Get(1).files.GetLength()==1 && s.net.Get(1).files.Get(0).bytes==
        s.net.Get(2).files.Get(0).bytes,"Remote camera");
    double end=0;
    for (auto& op:s.history)
    {
        Check(op.start>=end,"Sequential actions");
        end=op.finish;
    }
    auto rr=create();
    for (int x:{1,1,2,3}) { r.client=r.worker=x; rr->Submit(r); }
    for (int x:{1,2,3,1})
    {
        rr->Step();
        Check(rr->active && rr->active->actor==x,"Round Robin");
        rr->Step();
    }
    auto wait=create();
    wait->Trigger({Hazard::Terminal,0,10,1,1});
    for(int x:{1,2}) { r.client=r.worker=x; wait->Submit(r); }
    wait->Step();
    Check(wait->active && wait->active->actor==2,"Yield");
    wait->Step(); wait->Step();
    Check(wait->now==10,"Advance to event");
    auto loss=create();
    auto file=loss->protocol.Import(loss->net.Get(1),"binary",std::string(10000,'x'));
    loss->protocol.timeout=30;
    auto task=loss->SendFile(1,2,file,400);
    for (int i=0;i<20;++i)
    {
        loss->Step();
        if (loss->active && loss->active->job.kind==Kind::Block) break;
    }
    Check(loss->active && loss->active->job.kind==Kind::Block,"Block starts");
    loss->Step();
    loss->Trigger({Hazard::Terminal,0,1,1,2});
    while(loss->active) loss->Step();
    Check(loss->protocol.metrics.errors==1 && loss->protocol.Lookup(task).delivered==INFINITY,"Lost frame");
    for (int i=0;i<100 && loss->protocol.Lookup(task).delivered==INFINITY;i++) loss->Step();
    Check(loss->protocol.Lookup(task).bytes==10000,"Repair missing block");
    auto demo=std::make_unique<Simulator>(cfg);
    r.client=1; r.worker=2; r.science=Kind::Telemetry;
    auto request=demo->Submit(r);
    for (int i=0;i<500 && !std::isfinite(demo->protocol.Lookup(request).delivered);i++) demo->Step();
    auto& result=demo->protocol.Lookup(request);
    std::cout<<"Earth-Mars "<<result.delivered<<" s, "<<result.bytes<<" bytes, "<<demo->protocol.metrics.frames<<" frames\\n";
    Check(result.bytes>0,"Earth-Mars round trip");
}
