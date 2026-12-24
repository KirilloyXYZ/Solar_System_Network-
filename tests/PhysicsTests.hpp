#pragma once
#include "../physics/World.hpp"
inline void TestPhysics()
{
    using namespace solar;
    World shifted(42);
    World zero;
    for (int i = 1; i < Natural; ++i)
    {
        double t = 100 * 365.25 * Day;
        auto orbit = Bodies[i].orbit;
        auto state = zero.At(i, t), parent = zero.At(orbit.parent, t);
        auto radius = state.p - parent.p;
        Check(std::abs(radius.Length() - orbit.distance) < 1e-5, "Analytical orbit at 100 years");
        Check(std::abs(radius.Unit().Dot(state.v - parent.v)) < 1e-7, "Tangential velocity");
        Check((shifted.At(i, 123).p - zero.At(i, 42 * Day + 123).p).Length() < 1e-6, "Initial model day");
    }
    CheckThrows<std::out_of_range>([&] { zero.At(3, -1); });
    auto w=std::make_unique<World>();
    for(int i=1;i<Natural;i++)
    {
        auto p=w->Position({i},0);
        Check(p.Length()>1e7 && std::abs((p-w->At(i,0).p).Length()-w->Radius(i))<.01,"Surface");
    }
    auto earth=w->At(3,0);
    Check(earth.v.Length()>28 && earth.v.Length()<31,"Earth speed");
    Check(std::abs((w->At(9,0).p-earth.p).Length()-384000)<35000,"Moon");
    Check(!w->Clear(earth.p + Vec{8000, 0}, earth.p - Vec{8000, 0}, 0), "Occlusion");
    Check(w->Obstruction({-1e6, 0}, {1e6, 0}, 0) == 0 && w->Clear({-1e6, 7e5}, {1e6, 7e5}, 0),
          "Solar disc and grazing ray");
    Check(VisibleDisc(1,2,0)==0 && VisibleDisc(1,.5,0)==.75,"Eclipse");
    auto s=earth;
    s.p.x+=7000; s.v.y+=7.546;
    int ship=w->Launch("A",s,.01,0,false);
    Check(std::abs((w->At(ship,5800).p-w->At(3,5800).p).Length()-7000)<20,"Orbit");
    auto preview = w->Preview(s, .01, 0, 900);
    auto check = w->At(ship, Day + 12);
    Check((preview.track.Get(20).p - w->At(ship, 600).p).Length() == 0, "Preview matches trajectory");
    auto late = w->At(ship, 7 * Day);
    Check((w->At(ship, Day + 12).p - check.p).Length() == 0 && (late.p - w->At(ship, 7 * Day).p).Length() == 0,
          "Checkpoint replay across a day boundary");
    s=earth; s.p.x+=6500; s.v.x-=10;
    int rock=w->Launch("B",s,1,0,true);
    Check(w->Exists(rock,1) && !w->Exists(rock,15),"Collision");
    auto ground = w->StationState({3, 0}, 0);
    auto turn = w->StationState({3, 0}, Bodies[3].spinDays * Day / 2);
    Check(((ground.p - earth.p) + (turn.p - w->At(3, Bodies[3].spinDays * Day / 2).p)).Length() < .001,
          "Station rotates");
    Check(std::abs((ground.v - earth.v).Length() - .465) < .002, "Surface velocity");
    std::cout << "Planar orbits and integrated trajectories passed\n";
}
