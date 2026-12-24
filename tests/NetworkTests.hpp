#pragma once
#include "NetworkFixture.hpp"
#include "../network/Network.hpp"
inline void TestNetwork()
{
    using namespace solar;
    auto model=std::make_unique<Network>();
    auto& n=*model;
    auto a = n.Add("A", {3, 0, 1000});
    auto b = n.Add("B", {3, 1, 1000});
    n.SetForecast(1200);
    n.Refresh(0);
    Check(n.Topology().IsArcActive(a,b),"Line of sight");
    auto id=n.Topology().GetArcId(a,b);
    NetworkFixture::AddEvent(n,{1,{Hazard::Terminal,0,10,1,b},0});
    n.Invalidate(); n.Refresh(0);
    Check(!n.Topology().IsArcActive(a,b) && n.NextChange(0)==10,"Failure");
    n.Refresh(10);
    Check(n.Topology().IsArcActive(a,b) && n.Topology().GetArcId(a,b)==id,"Recovery");
    n.Connect(a,b,false); n.Refresh(10);
    Check(!n.Topology().IsArcActive(a,b) && n.Topology().IsArcActive(b,a),"One way");
    NetworkFixture::StationAt(n,a).settings.area=0; NetworkFixture::StationAt(n,a).settings.independent=0;
    Check(n.Charge(a,100,0,10)==50,"Battery");
    NetworkFixture::AddEvent(n,{2,{Hazard::Noise,0,1,5,a},16});
    Check(!n.CanReceive(a,b,0,{14,20}) && n.CanReceive(a,b,0,{14,16}),
          "Short noise inside reception and half-open end");
    n.Connect(a,b,true);
    n.Refresh(10);
    Check(!n.CanReceive(a,b,0,{8,10}) && n.CanReceive(a,b,0,{10,11}),"Receiver recovers at event end");
    n.Remove(a);
    Check(n.Get(b).name=="B","Station index");

    auto occultation=std::make_unique<Network>();
    auto& crossing=*occultation;
    Site left{3, 0, 1000}, right{3, 1, 1000};
    a=crossing.Add("Left",left); b=crossing.Add("Right",right);
    crossing.SetForecast(60,60);
    const auto& world=crossing.Environment();
    auto centre=[&](double t){ return (world.Position(left,t)+world.Position(right,t))*.5; };
    auto normal = (world.Position(left, 0) - world.Position(right, 0)).Perpendicular().Unit();
    crossing.Launch("Crossing",{centre(0)-normal*15,centre(1)-centre(0)+normal},2,0,true);
    crossing.Refresh(0);
    const auto& windows=crossing.Topology().GetArcData(a,b).contacts;
    int count=0;
    for (auto& w:windows) if (!w.mode) ++count;
    Check(count==2,"Short asteroid occultation between equal samples");
}
