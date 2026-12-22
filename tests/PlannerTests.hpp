#pragma once
#include "NetworkFixture.hpp"
#include "../routing/Planner.hpp"
inline void TestPlanner()
{
    using namespace solar;
    ArraySequence<Interval> times;
    times.Append({5,15}); times.Append({0,10});
    Check(UnionDuration(times)==15,"Risk union");
    auto net=std::make_unique<Network>();
    auto& n=*net;
    auto a=n.Add("A",{3,0,0,1000},false), b=n.Add("B",{3,1,0,1000},false);
    auto c=n.Add("C",{3,2,0,1000},false);
    n.SetForecast(1200); n.Connect(a,b,true); n.Connect(b,c,true); n.Refresh(0);
    Job j; j.destination=c; j.request.expires=1200;
    Channel profile;
    profile.contacts.Append({0,{10,20},0,0});
    profile.contacts.Append({1,{50,60},0,0});
    NetworkFixture::SetProfile(n,b,c,profile);
    auto choice=Decide(n,j,a,0,{});
    Check(choice.selected>=0 && choice.alternatives.Get(choice.selected).hops.Get(1).tx.begin==10,"Early");
    const auto& initial=choice.alternatives.Get(choice.selected).hops;
    Check(initial.Get(1).frameBytes==initial.Get(0).frameBytes+4,"Relay encodes its predecessor");
    auto custom=StrategyById("contacts");
    custom.id="prefer-late";
    custom.evaluate=[](const Plan& plan,double){ return -plan.seconds; };
    auto alternate=Decide(n,j,a,0,{},custom);
    Check(alternate.selected>=0 && alternate.alternatives.Get(alternate.selected).hops.Get(1).tx.begin==50,
          "New evaluator with the same search");
    NetworkFixture::StationAt(n,b).peak=50;
    choice=Decide(n,j,a,0,{});
    Check(choice.selected>=0 && choice.alternatives.Get(choice.selected).hops.Get(1).tx.begin==50,"Late alternative");
    NetworkFixture::StationAt(n,b).memory=1;
    Check(Decide(n,j,a,0,{}).selected<0,"Memory limit");
    NetworkFixture::StationAt(n,b).memory=5000;
    j.visited.Append(b);
    Check(Decide(n,j,a,0,{}).selected<0,"No cycles");

    j.visited.Clear();
    j.destination=b;
    auto settings=static_cast<StationSettings>(n.Get(a));
    settings.charge=0;
    settings.area=0;
    settings.independent=20;
    n.ConfigureStation(a,settings);
    n.Refresh(0);
    choice=Decide(n,j,a,0,{});
    Check(choice.selected>=0 && choice.alternatives.Get(choice.selected).hops.Get(0).tx.begin>0,
          "Recharge inside a single contact");

    auto third=n.GetMode(0);
    third.name="Тестовый";
    auto id=n.AddMode(third);
    for (auto address:{a,b})
    {
        StationSettings cfg=n.Get(address);
        cfg.bands.Get(0)=cfg.bands.Get(1)=false;
        cfg.bands.Append(true);
        n.ConfigureStation(address,cfg);
    }
    n.Refresh(0);
    choice=Decide(n,j,a,0,{});
    Check(choice.selected>=0 && choice.alternatives.Get(choice.selected).hops.Get(0).mode==id,"Third mode");
}
