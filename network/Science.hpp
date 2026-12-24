#pragma once
#include "Network.hpp"

namespace solar
{
inline constexpr int CameraWidth = 160, CameraHeight = 120;
inline const std::string CameraHeader =
    "P6\n" + std::to_string(CameraWidth) + " " + std::to_string(CameraHeight) + "\n255\n";
inline bool CameraImage(std::string_view bytes)
{
    return bytes.size() == CameraHeader.size() + CameraWidth * CameraHeight * 3 &&
           bytes.substr(0, CameraHeader.size()) == CameraHeader;
}
struct Instrument
{
    double seconds, watts;
    std::size_t storage;
};
inline Instrument Requirements(Kind kind)
{
    if (kind == Kind::Camera) { return {5, 20, CameraHeader.size() + CameraWidth * CameraHeight * 3}; }
    if (kind == Kind::Telemetry) { return {1, 20, 512}; }
    return {1, 20, 0};
}
int CameraTarget(const World& world, Site site, double time);
std::string Camera(const World& world, Site site, int target, double time);
std::string Telemetry(const Network&, const Station&, double);
} // namespace solar
