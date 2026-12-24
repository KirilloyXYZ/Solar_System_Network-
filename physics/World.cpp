#include "World.hpp"

namespace solar
{
static Vec Direction(double degrees, double omega, double seconds)
{
    double angle = degrees * (Pi / 180) + omega * seconds;
    return {std::cos(angle), std::sin(angle)};
}

State World::Circular(Orbit orbit, double mu, double t) const
{
    auto parent = At(orbit.parent, t);
    double r = orbit.distance;
    double omega = std::sqrt((Bodies[orbit.parent].mu + mu) / (r * r * r));
    Vec relative = Direction(orbit.angle, omega, Time(t)) * r;
    return {parent.p + relative, parent.v + relative.Perpendicular() * omega};
}

int World::AddOrbiter(const std::string& name, Orbit orbit)
{
    if (name.empty() || orbit.parent < 0 || orbit.parent >= Natural ||
        !std::isfinite(orbit.distance + orbit.angle) || orbit.distance <= Radius(orbit.parent) + .01)
        throw std::invalid_argument("Проверьте орбиту ретранслятора");
    Object obj;
    obj.name = name;
    obj.radius = .01;
    obj.orbit = orbit;
    objects.Append(obj);
    return Count() - 1;
}

static State Interpolate(State a, State b, double u, double dt)
{
    Vec d = b.p - a.p;
    Vec c2 = d * 3 - (a.v * 2 + b.v) * dt, c3 = (a.v + b.v) * dt - d * 2;
    return {a.p + (a.v * dt + (c2 + c3 * u) * u) * u, a.v + (c2 * 2 + c3 * (3 * u)) * (u / dt)};
}

constexpr double Step = 30;
State World::At(int i, double t) const
{
    if (i < 0 || i >= Count() || t < 0 || !std::isfinite(t)) throw std::out_of_range("Вне интервала модели");
    if (!i) return {};
    if (i < Natural) return Circular(Bodies[i].orbit, Bodies[i].mu, t);
    auto& object = objects.Get(i - Natural);
    if (object.orbit) return Circular(*object.orbit, 0, t);
    return At(object, t);
}

State World::At(const Object& obj, double t) const
{
    if (t < obj.born) throw std::out_of_range("Объект ещё не запущен");
    constexpr std::size_t daily = Day / Step, slots = 4 * daily;
    const auto n = std::size_t((t - obj.born) / Step);
    auto& last = obj.last;
    auto& track = obj.track;
    while (last <= n && std::isinf(obj.collision))
    {
        auto state = Integrate(track.Get(last % slots), obj.born + last * Step, obj.radius, obj.collision);
        ++last;
        if (last % daily == 0) obj.days.Append(state);
        if (last < slots)
            track.Append(state);
        else
            track.Get(last % slots) = state;
    }
    if (n >= last) return track.Get(last % slots);
    State a, b;
    if (last - n < slots)
    {
        a = track.Get(n % slots);
        b = track.Get((n + 1) % slots);
    }
    else
    {
        double collision = INFINITY;
        b = obj.days.Get(n / daily);
        for (std::size_t i = n / daily * daily; i <= n; ++i)
        {
            a = b;
            b = Integrate(a, obj.born + i * Step, obj.radius, collision);
        }
    }
    constexpr double dt = Step;
    return Interpolate(a, b, (t - obj.born - n * Step) / dt, dt);
}

Object World::Preview(State initial, double radius, double start, double duration) const
{
    Object path;
    path.born = start;
    path.radius = radius;
    path.track.Append(initial);
    path.days.Append(initial);
    At(path, start + std::clamp(duration, 0., Day));
    return path;
}

Vec World::Gravity(Vec p, double t) const
{
    Vec a;
    for (int i = 0; i < Natural; ++i)
    {
        Vec d = At(i, t).p - p;
        double r = std::max(d.Length(), Bodies[i].radius);
        a = a + d * (Bodies[i].mu / (r * r * r));
    }
    return a;
}

State World::Integrate(State s, double t, double radius, double& collision) const
{
    constexpr double dt = Step;
    Vec half = s.v + Gravity(s.p, t) * (.5 * dt);
    Vec p = s.p + half * dt;
    for (int j = 0; j < Natural; ++j)
    {
        Vec a = s.p - At(j, t).p, b = p - At(j, t + dt).p;
        double r = Bodies[j].radius + radius;
        if (SegmentDistance(a, b, {}) <= r)
        {
            Vec d = b - a;
            double q = a.Dot(d), v = d.Dot(d);
            double u = (-q - std::sqrt(std::max(0., q * q - v * (a.Dot(a) - r * r)))) / std::max(1e-30, v);
            collision = std::min(collision, t + dt * std::clamp(u, 0., 1.));
        }
    }
    return {p, half + Gravity(p, t + dt) * (.5 * dt)};
}

int World::Launch(const std::string& name, State initial, double radius, double t, bool asteroid)
{
    if (!(t >= 0 && std::isfinite(t) && radius > 0 &&
          std::isfinite(radius + initial.p.Length() + initial.v.Length())) ||
        name.empty())
        throw std::invalid_argument("Некорректные параметры запуска");
    for (int j = 0; j < Count(); ++j)
        if (Exists(j, t) && (At(j, t).p - initial.p).Length() <= radius + Radius(j))
            throw std::invalid_argument("Начальная точка внутри объекта");
    Object obj;
    obj.name = name;
    obj.radius = radius;
    obj.born = t;
    obj.asteroid = asteroid;
    obj.track.Append(initial);
    obj.days.Append(initial);
    objects.Append(obj);
    return Count() - 1;
}

bool World::Exists(int i, double t) const
{
    if (i < Natural) return i >= 0;
    auto& o = objects.Get(i - Natural);
    if (t < o.born) return false;
    if (o.orbit) return true;
    At(i, t);
    return t < o.collision;
}

int World::Primary(int body, double time) const
{
    if (body < Natural) return Bodies[body].orbit.parent;
    if (auto& orbit = objects.Get(body - Natural).orbit) return orbit->parent;
    // Compare local gravitational gradients. Used only by the view and camera.
    auto p = At(body, time).p;
    int primary = 0;
    double best = 0;
    for (int i = 0; i < Natural; ++i)
    {
        double r = std::max(Radius(i), (At(i, time).p - p).Length());
        double weight = Bodies[i].mu / (r * r * r);
        if (weight > best)
        {
            best = weight;
            primary = i;
        }
    }
    return primary;
}

State World::StationState(Site site, double t) const
{
    State centre = At(site.body, t);
    if (site.body >= Natural) return centre;
    double omega = 2 * Pi / (Day * Bodies[site.body].spinDays);
    // Put a surface antenna one metre above the ground to avoid rounding at tangency.
    Vec antenna = Direction(site.longitude, omega, Time(t)) * (Radius(site.body) + site.height + .001);
    return {centre.p + antenna, centre.v + antenna.Perpendicular() * omega};
}

static double Along(Vec direction, Vec relative)
{
    return std::clamp(relative.Dot(direction) / std::max(direction.Dot(direction), 1e-30), 0., 1.);
}

static Vec Offset(Vec a, Vec b, Vec centre)
{
    Vec d = b - a;
    return centre - a - d * Along(d, centre - a);
}

double SegmentDistance(Vec a, Vec b, Vec centre)
{
    return Offset(a, b, centre).Length();
}

// The same closest approach drives radio checks and the search for short contact gaps.
Vec World::RayOffset(int i, Vec a, Vec b, double t, double flight) const
{
    auto centre = At(i, t).p;
    Vec d = b - a;
    double u = Along(d, centre - a);
    Vec offset = centre - a - d * u;
    // All catalogue bodies move slower than 60 km/s. Launched objects have no such bound.
    constexpr double maxNaturalSpeed = 60;
    if (!flight || (i < Natural && offset.Length() > Radius(i) + flight * maxNaturalSpeed)) return offset;

    // Approximate the obstacle's motion by its tangent when the signal passes it.
    double moment = t + flight * u;
    if (!Exists(i, moment)) return {INFINITY, 0};
    auto body = At(i, moment);
    Vec drift = body.v * flight;
    return Offset(a + drift * u, b - drift * (1 - u), body.p);
}

double World::OccultationProbe(Site from, Site to, double start, double end, bool receiving) const
{
    if (end - start < .04 || !Exists(from.body, start) || !Exists(to.body, start)) return end;
    const auto firstRay = Signal(from, to, start, receiving), lastRay = Signal(from, to, end, receiving);
    double probe = end;
    for (int i = 1; i < Count(); ++i)
    {
        // Small moons and artificial objects can cross the beam between minute samples.
        if ((i < Natural && Radius(i) > 100) || i == from.body || i == to.body ||
            !Exists(i, firstRay.emitted) || !Exists(i, lastRay.emitted))
            continue;
        auto miss = [&](const Ray& ray)
        { return RayOffset(i, ray.source, ray.destination, ray.emitted, ray.Delay()); };
        Vec first = miss(firstRay), last = miss(lastRay);
        if (!std::isfinite(first.x) || !std::isfinite(last.x)) continue;
        Vec delta = last - first;
        double u = Along(delta, first * (-1));
        if (u <= 0 || u >= 1 || (first + delta * u).Length() > Radius(i) * 1.1) continue;
        // Refine the linear estimate using the actual curved paths.
        for (int k = 0; k < 2; ++k)
        {
            auto ray = Signal(from, to, start + u * (end - start), receiving);
            u = std::clamp(u - miss(ray).Dot(delta) / std::max(delta.Dot(delta), 1e-30), 0., 1.);
        }
        double moment = start + u * (end - start);
        if (moment > start + .02 && moment < probe - .02) probe = moment;
    }
    return probe;
}

Ray World::Signal(Site from, Site to, double t, bool receiving) const
{
    // Fix the known endpoint. Iterate light time to locate the other endpoint.
    Ray ray{Position(from, t), Position(to, t), t};
    for (int i = 0; i < 3; ++i)
    {
        double dt = ray.Delay();
        if (receiving)
        {
            ray.emitted = std::max(Born(from.body), t - dt);
            ray.source = Position(from, ray.emitted);
        }
        else
            ray.destination = Position(to, t + dt);
    }
    return ray;
}

int World::Obstruction(Vec a, Vec b, double t, int from, int to, double flight) const
{
    for (int i = 0; i < Count(); ++i)
    {
        if (i >= Natural && (i == from || i == to)) continue;
        if (Exists(i, t) && RayOffset(i, a, b, t, flight).Length() < Radius(i)) return i;
    }
    return -1;
}

double VisibleDisc(double a, double b, double d)
{
    if (d >= a + b) return 1;
    if (d <= std::abs(a - b)) return std::max(0., 1 - b * b / (a * a));
    auto segment = [](double r, double x)
    { return r * r * acos(std::clamp(x / r, -1., 1.)) - x * sqrt(std::max(0., r * r - x * x)); };
    double x = (d * d + a * a - b * b) / (2 * d);
    return std::clamp(1 - (segment(a, x) + segment(b, d - x)) / (Pi * a * a), 0., 1.);
}

double World::Sunlight(Vec p, double t, int self) const
{
    double r = p.Length(), visible = 1;
    if (r <= Radius(0)) return 0;
    for (int j = 1; j < Count(); ++j)
    {
        if ((j == self && j >= Natural) || !Exists(j, t)) continue;
        Vec d = At(j, t).p - p;
        double l = d.Length();
        if (l >= r || d.Dot(p) > 0) continue;
        // Skip separated discs before computing angular sizes and overlap.
        if (std::abs(d.Cross(p)) > l * Radius(0) + r * Radius(j)) continue;
        double angle = acos(std::clamp(-d.Dot(p) / (r * l), -1., 1.));
        visible = std::min(visible, VisibleDisc(asin(Radius(0) / r), asin(std::min(1., Radius(j) / l)), angle));
    }
    return visible;
}
} // namespace solar
