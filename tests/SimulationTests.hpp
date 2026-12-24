#pragma once
#include "../simulation/Simulator.hpp"

inline void TestSimulation()
{
    using namespace solar;
    Config cfg; cfg.rate=0;
    auto create=[&]{
        auto sim=std::make_unique<Simulator>(cfg,false);
        sim->EditNetwork().SetForecast(3600);
        sim->EditNetwork().Add("A", {3, 0, 1000});
        sim->EditNetwork().Add("B", {3, 2, 1000});
        sim->EditNetwork().Add("C", {3, 4, 1000});
        return sim;
    };
    auto sim=create();
    auto& s=*sim;
    Request r; r.worker=2; r.client=1; r.target=4; r.science=Kind::Camera;
    auto id=s.Submit(r);
    s.Step();
    Check(s.Active() && s.Active()->actor==1 && s.Net().Get(2).queue.GetLength()==0,"Remote command");
    while (s.Active()) s.Step();
    Check(s.Net().Get(2).files.GetLength()==0 && s.Net().Get(2).queue.GetLength()==1,"Causality");
    for (int k=0;k<100 && !std::isfinite(s.Transport().Lookup(id).delivered);++k) s.Step();
    Check(s.Net().Get(1).files.GetLength()==1 && s.Net().Get(1).files.Get(0).bytes==
        s.Net().Get(2).files.Get(0).bytes,"Remote camera");
    double end=0;
    for (auto& op:s.History())
    {
        Check(op.start>=end,"Sequential actions");
        end=op.finish;
    }
    auto rr=create();
    for (int x:{1,1,2,3}) { r.client=r.worker=x; rr->Submit(r); }
    for (int x:{1,2,3,1})
    {
        rr->Step();
        Check(rr->Active() && rr->Active()->actor==x,"Round Robin");
        rr->Step();
    }
    auto wait=create();
    wait->Trigger({Hazard::Terminal,0,10,1,1});
    for(int x:{1,2}) { r.client=r.worker=x; wait->Submit(r); }
    wait->Step();
    Check(wait->Active() && wait->Active()->actor==2,"Yield");
    wait->Step(); wait->Step();
    Check(wait->Now()==10,"Advance to event");
    auto charging=create();
    StationSettings empty=charging->Net().Get(1).settings;
    empty.area=0; empty.independent=20;
    charging->EditNetwork().ConfigureStation(1,empty,0);
    Request urgent; urgent.client=1; urgent.worker=2; urgent.expires=10;
    auto urgentId=charging->Submit(urgent);
    for (int i=0;i<48 && charging->Now()<10 && !std::isfinite(charging->Transport().Lookup(urgentId).delivered);++i)
        charging->Step();
    Check(charging->Transport().Lookup(urgentId).delivered<10,"Controller schedules a depleted sender before expiry");
    auto loss=create();
    auto file=loss->ImportFile(1,"binary",std::string(10000,'x'));
    loss->SetTimeout(30);
    auto task=loss->SendFile(1,2,file,400);
    for (int i=0;i<20;++i)
    {
        loss->Step();
        if (loss->Active() && loss->Active()->job.kind==Kind::Block) break;
    }
    Check(loss->Active() && loss->Active()->job.kind==Kind::Block,"Block starts");
    loss->Step();
    loss->Trigger({Hazard::Terminal,0,1,1,2});
    while(loss->Active()) loss->Step();
    Check(loss->Transport().metrics.errors==1 && loss->Transport().Lookup(task).delivered==INFINITY,"Lost frame");
    for (int i=0;i<100 && loss->Transport().Lookup(task).delivered==INFINITY;i++) loss->Step();
    Check(loss->Transport().Lookup(task).bytes==10000,"Repair missing block");
    // Short transmission, long propagation: turning off TX must not erase bytes in flight.
    auto flight=std::make_unique<Simulator>(cfg);
    r.client=1; r.worker=2; r.science=Kind::Telemetry;
    flight->Submit(r); flight->Step();
    Check(flight->Active().has_value(),"Transmission started");
    flight->Step();
    auto hop=flight->Active()->hop;
    Check(flight->Now()==hop.tx.end && hop.rx.begin>flight->Now(),"Bytes in flight");
    flight->Trigger({Hazard::Terminal,0,600,1,hop.from});
    while (flight->Active()) flight->Step();
    auto& finished=flight->History().Get(0);
    Check(!finished.broken && finished.received==finished.emitted && finished.received>0,"Signal survived TX failure");

    auto interrupted=std::make_unique<Simulator>(cfg);
    interrupted->Submit(r);
    interrupted->Trigger({Hazard::Noise,0,0.0003,0});
    interrupted->Step(); interrupted->Step();
    Check(interrupted->Active() && interrupted->Active()->emitted>0 &&
          interrupted->Active()->emitted<interrupted->Active()->frame.size(),"Partial emission");
    interrupted->Trigger({Hazard::Terminal,0,600,1,interrupted->Active()->hop.from});
    while (interrupted->Active()) interrupted->Step();
    auto& partial=interrupted->History().Get(0);
    Check(partial.broken && partial.received==partial.emitted && partial.received>0,"In-flight prefix arrived");

    auto reserved=create();
    auto settings=reserved->Net().Get(1).settings;
    settings.memory=Job{}.Size();
    reserved->EditNetwork().ConfigureStation(1,settings);
    reserved->Submit(r); reserved->Step();
    Check(reserved->Active() && !reserved->Net().Get(1).Free(),"Sender keeps retry memory");
    CheckThrows<std::runtime_error>([&]{reserved->ImportFile(1,"extra","x");});
    while (reserved->Active()) reserved->Step();
    Check(reserved->Net().Get(1).Free()==settings.memory,"Sender releases retry memory");

    auto risk=create();
    auto source=risk->Net().Sources()[2]; source.perDay=1000; source.target=2;
    risk->ConfigureSource(2,source);
    Plan plan;
    Hop link; link.from=1; link.to=2; link.tx={0,10}; link.rx={1,11}; link.ber=.001;
    plan.hops.Append(link);
    auto hazard=Probability(risk->Net(),plan,0,100,false);
    risk->SetAutomatic(false);
    auto bitsOnly=Probability(risk->Net(),plan,0,100,false);
    Check(hazard<bitsOnly && std::abs(bitsOnly-std::pow(.999,100))<1e-10,"Automatic risk switch");
    // Neither storm effect alone breaks this link. Only their common active time counts.
    auto storm=create();
    const double t=400000;
    auto& net=storm->EditNetwork();
    auto a=net.Environment().Position(net.Get(1).site,t), b=net.Environment().Position(net.Get(2).site,t);
    StationSettings radio=net.Get(1).settings;
    auto usable=[&](double loss){
        return EvaluateRadio(net.GetMode(0),radio.gain+net.Get(2).settings.gain,net.Get(2).settings.noiseK,(a-b).Length(),loss).usable;
    };
    while (usable(55)) --radio.gain;
    Check(usable(35),"Storm threshold fixture");
    net.ConfigureStation(1,radio);
    auto profile=net.Sources()[0];
    profile.perDay=1; profile.duration=std::abs(StormDelay(a,b,true)-StormDelay(a,b,false))+1000;
    storm->ConfigureSource(0,profile);
    Hop exposure; exposure.from=1; exposure.to=2; exposure.tx=exposure.rx={t,t+1};
    Plan correlated; correlated.hops.Append(exposure);
    Check(std::abs(Probability(net,correlated,0,8,false)-std::exp(-1001./Day))<1e-9,
          "Overlapping effects from one storm counted once");
    auto demo=std::make_unique<Simulator>(cfg);
    r.client=1; r.worker=2; r.science=Kind::Telemetry;
    auto request=demo->Submit(r);
    for (int i=0;i<500 && !std::isfinite(demo->Transport().Lookup(request).delivered);i++) demo->Step();
    auto& result=demo->Transport().Lookup(request);
    std::cout<<"Earth-Mars "<<result.delivered<<" s, "<<result.bytes<<" bytes, "<<demo->Transport().metrics.frames<<" frames\n";
    Check(result.bytes>0,"Earth-Mars round trip");
}
