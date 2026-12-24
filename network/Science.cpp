#include "Science.hpp"
#include <sstream>
#include <iomanip>
namespace solar
{
// A synthetic panorama for a ground observer. Position fixes the relief, local time the exposure.
static std::string Landscape(const World& w, Site site, double t)
{
    const auto centre = w.At(site.body, t).p;
    auto up = (w.Position(site, t) - centre).Unit();
    double light = std::clamp(.52 - .52 * up.Dot(centre.Unit()), .22, 1.);
    double phase = .13 * site.longitude + site.body;
    bool earth = site.body == 3, mars = site.body == 4;
    using RGB = std::array<double, 3>;
    RGB ground = mars              ? RGB{188, 92, 50}
                 : earth           ? RGB{70, 132, 88}
                 : site.body == 16 ? RGB{137, 127, 111}
                                   : RGB{148, 152, 166};
    RGB sky = mars ? RGB{220, 144, 100} : earth ? RGB{87, 160, 225} : RGB{5, 9, 19};
    unsigned seed = unsigned((site.longitude + 400) * 257) + site.body;
    auto noise = [&]()
    {
        seed = 1664525 * seed + 1013904223;
        return (seed >> 8) / 16777216.;
    };
    std::string image = CameraHeader;
    image.reserve(Requirements(Kind::Camera).storage);
    for (int y = 0; y < CameraHeight; ++y)
        for (int x = 0; x < CameraWidth; ++x)
        {
            double u = x * .052 + phase;
            double ridge = 49 + 8 * sin(u) + 4 * sin(2.7 * u) + 2 * cos(7 * u) + sin(22 * u);
            double near = 68 + 8 * cos(1.4 * u) + 3 * cos(5 * u);
            RGB color = sky;
            double intensity = .55 + y * .009;
            if (y >= ridge)
            {
                double texture = .12 * sin(4 * u + y * .14) + .09 * cos(13 * u - y * .7) + .18 * (noise() - .5);
                color = ground;
                intensity = (y < near ? .55 + texture : .88 + texture + (noise() - .5) * (y - 60) * .007);
                if (y > near && noise() < .025) intensity *= .47;
            }
            else if (!earth && !mars && noise() < .004)
            {
                color = {200, 211, 222};
                intensity = 1;
            }
            for (double c : color)
                image.push_back(char(int(std::clamp(c * intensity * (.48 + .52 * light), 0., 255.))));
        }
    return image;
}

int CameraTarget(const World& world, Site site, double time)
{ return site.body < Natural ? site.body : world.Primary(site.body, time); }

std::string Camera(const World& w, Site site, int target, double t)
{
    if (site.body == target && site.body < Natural && site.height == 0) return Landscape(w, site, t);
    constexpr int width = CameraWidth, height = CameraHeight;
    Vec centre = w.At(target, t).p, view = (w.Position(site, t) - centre).Unit();
    Vec light = (centre * (-1)).Unit();
    std::string image = CameraHeader;
    image.reserve(Requirements(Kind::Camera).storage);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            double a = (x - width * .5) / 53., b = (y - height * .5) / 53., r = a * a + b * b;
            if (r > 1)
            {
                image.append("\x04\x08\x13", 3);
                continue;
            }
            auto normal = view.Perpendicular() * a + view * sqrt(1 - r);
            double shade = target == 0 ? 1 : .05 + .89 * std::max(0., normal.Dot(light));
            double bands = sin(b * 44 + 2 * sin(normal.x * 7) + target);
            double base = 160 + 30 * bands + 20 * sin(normal.y * 29 + normal.x * 17);
            for (double value : {target == 4 ? 240. : base, base * .87, target == 3 ? 245. : base * .72})
                image.push_back(char(int(value * shade)));
        }
    return image;
}

std::string Telemetry(const Network& n, const Station& s, double t)
{
    auto [p, v] = n.Environment().StationState(s.site, t);
    std::ostringstream out;
    out << "time_s,station,x_km,y_km,vx_kms,vy_kms,charge_J,generation_W,free_bytes,episodes\n"
        << std::setprecision(13) << n.Environment().Time(t) << ',' << s.id << ',' << p.x << ',' << p.y << ','
        << v.x << ',' << v.y << ',' << s.state.charge << ',' << n.Generation(s.id, t) << ',' << s.Free() << ','
        << n.Events().GetLength() << '\n';
    return out.str();
}

} // namespace solar
