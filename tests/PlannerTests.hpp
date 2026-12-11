#pragma once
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
    n.horizon=1200; n.Connect(a,b,true); n.Connect(b,c,true); n.Refresh(0);
    Job j; j.destination=c; j.request.expires=1200;
    Channel profile;
    profile.contacts.Append({0,{10,20},0,0});
    profile.contacts.Append({1,{50,60},0,0});
    n.graph.SetArcData(b,c,profile);
    auto choice=Decide(n,j,a,0,{});
    Check(choice.selected>=0 && choice.alternatives.Get(choice.selected).hops.Get(1).tx.begin==10,"Early");
    n.Get(b).peak=50;
    choice=Decide(n,j,a,0,{});
    Check(choice.selected>=0 && choice.alternatives.Get(choice.selected).hops.Get(1).tx.begin==50,"Late alternative");
    n.Get(b).memory=1;
    Check(Decide(n,j,a,0,{}).selected<0,"Memory limit");
    n.Get(b).memory=5000;
    j.visited.Append(b);
    Check(Decide(n,j,a,0,{}).selected<0,"No cycles");
}
