#include "GuiApp.hpp"

using namespace solar;
using namespace Theme;
namespace ui = ImGui;

mapview::Camera GuiApp::NetworkView(double aspect) const
{
    const auto& net = sim->Net();
    const auto& w = net.Environment();
    const double t = playback.Time();
    Vec lo, hi;
    int anchor = -1;
    for (const auto& s : net.Stations())
    {
        if (!w.Exists(s.site.body, t)) continue;
        auto p = w.Position(s.site, t);
        if (anchor < 0)
        {
            anchor = s.site.body;
            lo = hi = p;
        }
        lo.x = std::min(lo.x, p.x);
        hi.x = std::max(hi.x, p.x);
        lo.y = std::min(lo.y, p.y);
        hi.y = std::max(hi.y, p.y);
    }
    if (anchor < 0) return {};
    double extent = std::max((hi.x - lo.x) / aspect, hi.y - lo.y);
    // In an interplanetary network leave room for the complete inner orbits.
    if (extent > .1 * AU)
    {
        constexpr double inner = 1.7 * AU;
        lo.x = std::min(-inner, lo.x);
        lo.y = std::min(-inner, lo.y);
        hi.x = std::max(inner, hi.x);
        hi.y = std::max(inner, hi.y);
        extent = std::max((hi.x - lo.x) / aspect, hi.y - lo.y);
        anchor = 0;
    }
    mapview::Camera view;
    view.focus = anchor;
    double minimum = anchor == 0 ? 1 : std::max(100., w.Radius(anchor) * 6);
    view.span = std::max(minimum, extent * (anchor == 0 ? 1.18 : 1.35));
    view.pan = (lo + hi) * .5 - w.At(anchor, t).p;
    return view;
}

void GuiApp::Orbits(const mapview::View& view)
{
    const auto& w = sim->Net().Environment();
    const auto t = playback.Time();
    auto* draw = ui::GetWindowDrawList();
    for (int i = 1; i < w.Count(); ++i)
    {
        if (!w.Exists(i, t)) continue;
        int host = w.Primary(i, t);
        auto centre = w.At(host, t), current = w.At(i, t);
        Vec p = current.p - centre.p, v = current.v - centre.v;
        double pixels = p.Length() / view.km;
        if (pixels < 12 || pixels > 15000) continue;
        auto orbit = mapview::Ellipse::From(p, v, Bodies[host].mu + (i < Natural ? Bodies[i].mu : 0));
        if (!orbit) continue;
        // Start at the measured position and close the loop exactly.
        int segments = std::clamp(int(std::sqrt(pixels) * 11), 64, 480);
        auto first = view.Project(current.p), last = first;
        unsigned tint = host == 0 ? 0x365071 : 0x497096;
        for (int j = 1; j <= segments; ++j)
        {
            auto point = j == segments ? first : view.Project(centre.p + orbit->Point(2 * Pi * j / segments));
            draw->AddLine(last, point, Theme::Color(tint, w.IsAsteroid(i) ? 85 : 150), 1);
            last = point;
        }
    }
}

void GuiApp::Trails(const mapview::View& view)
{
    const auto& w = sim->Net().Environment();
    double t = playback.Time();
    auto* draw = ui::GetWindowDrawList();
    for (int i = 1; i < w.Count(); ++i)
    {
        if (i == camera.focus || !w.Exists(i, t)) continue;
        bool distant = i <= 8 || (i >= 16 && i < Natural);
        if (distant && camera.focus) continue;
        double start = std::max(w.Born(i), t - (distant ? 18 * Day : i < Natural ? Day : 3600));
        start = std::max(start, w.Born(camera.focus));
        if (start >= t) continue;
        if (!camera.focus && !distant && (w.At(i, t).p - w.At(w.Primary(i, t), t).p).Length() < view.km * 15)
            continue;
        auto anchor = w.At(camera.focus, t).p;
        auto point = [&](double time)
        { return view.Project(w.At(i, time).p - w.At(camera.focus, time).p + anchor); };
        auto last = point(t);
        if (!ui::IsRectVisible(last, {last.x + 1, last.y + 1})) continue;
        for (int j = 1; j <= 24; ++j)
        {
            auto p = point(std::max(start, t - (t - start) * j / 24));
            draw->AddLine(last, p, Color(Blue, 150 - 6 * j), 1.6f);
            last = p;
        }
    }
}
