#pragma once
#include "Network.hpp"

namespace solar {
inline constexpr int CameraWidth=160,CameraHeight=120;
inline const std::string CameraHeader="P6\n"+std::to_string(CameraWidth)+" "+std::to_string(CameraHeight)+"\n255\n";
struct Instrument { double seconds,watts; std::size_t storage; };
inline Instrument Requirements(Kind kind)
{
    if (kind==Kind::Camera) return {5,20,CameraHeader.size()+CameraWidth*CameraHeight*3};
    if (kind==Kind::Telemetry) return {1,20,512};
    return {1,20,0};
}
std::string Camera(const World&,Site,int,double);
std::string Telemetry(const Network&,const Station&,double);
}
