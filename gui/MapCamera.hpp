#pragma once
#include "../physics/World.hpp"
#include "imgui.h"
#include <optional>

namespace mapview
{
// Osculating ellipse in the orbital plane. Drawing it never advances the model.
struct Ellipse
{
    solar::Vec radial, tangent, eccentricity;
    double parameter;
    static std::optional<Ellipse> From(solar::Vec p, solar::Vec v, double mu)
    {
        auto h = p.Cross(v);
        if (mu <= 0 || std::abs(h) < 1e-9) return {};
        auto e = v.Perpendicular() * (-h / mu) - p.Unit();
        if (!(e.Length() < 1)) return {}; // Open trajectories have no closed orbit.
        return Ellipse{p.Unit(), p.Unit().Perpendicular(), e, h * h / mu};
    }
    solar::Vec Point(double angle) const
    {
        auto direction = radial * std::cos(angle) + tangent * std::sin(angle);
        return direction * (parameter / (1 + eccentricity.Dot(direction)));
    }
};

struct Camera
{
    int focus = 0;
    bool network = true;
    double span = 3.7 * solar::AU; // Height in km
    solar::Vec pan{};

    void Frame(int body, double height)
    {
        network = false;
        focus = body;
        pan = {};
        span = std::clamp(height, 1., 90 * solar::AU);
    }
};

// A single linear projection, also used for placing objects.
struct View
{
    ImVec2 centre;
    solar::Vec origin;
    double km;
    ImVec2 Project(solar::Vec p) const
    {
        return {centre.x + float((p.x - origin.x) / km), centre.y - float((p.y - origin.y) / km)};
    }
    solar::Vec Point(ImVec2 p) const
    {
        return origin + solar::Vec{(p.x - centre.x) * km, (centre.y - p.y) * km};
    }
};
} // namespace mapview
