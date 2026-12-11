#pragma once
#include "../network/Network.hpp"
inline void TestNetwork()
{
    using namespace solar;
    auto model=std::make_unique<Network>();
    auto& n=*model;
    auto a=n.Add("A",{3,0,0,1000});
    auto b=n.Add("B",{3,1,0,1000});
    n.horizon=1200;
    n.Refresh(0);
    Check(n.graph.IsArcActive(a,b),"Line of sight");
    auto id=n.graph.GetArcId(a,b);
    n.events.Append({1,{Hazard::Terminal,0,10,1,b},0});
    n.Invalidate(); n.Refresh(0);
    Check(!n.graph.IsArcActive(a,b) && n.NextChange(0)==10,"Failure");
    n.Refresh(10);
    Check(n.graph.IsArcActive(a,b) && n.graph.GetArcId(a,b)==id,"Recovery");
    n.Connect(a,b,false); n.Refresh(10);
    Check(!n.graph.IsArcActive(a,b) && n.graph.IsArcActive(b,a),"One way");
    n.Get(a).area=0; n.Get(a).independent=0;
    Check(n.Charge(a,100,0,10)==50,"Battery");
    n.Remove(a);
    Check(n.Get(b).name=="B","Station index");
}
