#pragma once
#include "../physics/World.hpp"
inline void TestPhysics()
{
    using namespace solar;
    LoadKernels("data/kernels");
    auto w=std::make_unique<World>();
    for(int i=1;i<Natural;i++)
    {
        auto p=w->Position({i},0);
        Check(p.Length()>1e7 && std::abs((p-w->At(i,0).p).Length()-w->Radius(i))<.01,"Surface");
    }
    auto earth=w->At(3,0);
    Check(earth.v.Length()>28 && earth.v.Length()<31,"Earth speed");
    Check(std::abs((w->At(9,0).p-earth.p).Length()-384000)<35000,"Moon");
    Check(!w->Clear(earth.p+Vec{8000,0,0},earth.p-Vec{8000,0,0},0),"Occlusion");
    Check(VisibleDisc(1,2,0)==0 && VisibleDisc(1,.5,0)==.75,"Eclipse");
    auto s=earth;
    s.p.x+=7000; s.v.y+=7.546;
    int ship=w->Launch("A",s,.01,0,false);
    Check(std::abs((w->At(ship,5800).p-w->At(3,5800).p).Length()-7000)<20,"Orbit");
    s=earth; s.p.x+=6500; s.v.x-=10;
    int rock=w->Launch("B",s,1,0,true);
    Check(w->Exists(rock,1) && !w->Exists(rock,15),"Collision");
    CheckThrows<std::invalid_argument>([]{ World bad("2026-01-01"); });
    std::cout<<"CSPICE "<<Calendar(w->epoch)<<" Earth "<<earth.p.Length()/AU<<" AU\n";
}
