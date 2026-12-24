#pragma once
#include "../lab1/ArraySequence.hpp"
#include <algorithm>
#include <cmath>
#include <string>
#include <optional>

namespace solar
{
constexpr double Day = 86400, AU = 149597870.7, C = 299792.458, Pi = 3.141592653589793;
struct Vec
{
    double x = 0, y = 0;
    Vec operator+(Vec b) const { return {x + b.x, y + b.y}; }
    Vec operator-(Vec b) const { return {x - b.x, y - b.y}; }
    Vec operator*(double k) const { return {x * k, y * k}; }
    double Dot(Vec b) const { return x * b.x + y * b.y; }
    double Cross(Vec b) const { return x * b.y - y * b.x; }
    Vec Perpendicular() const { return {-y, x}; }
    double Length() const { return std::sqrt(Dot(*this)); }
    Vec Unit() const { return *this * (1 / std::max(Length(), 1e-20)); }
};

struct State
{
    Vec p, v;
};
// Distances in km, angles at day zero in degrees. The period follows from GM and radius.
struct Orbit
{
    int parent;
    double distance, angle;
};
struct Body
{
    const char* name;
    double radius, mu, spinDays;
    Orbit orbit;
};
inline constexpr Body Bodies[] = {{"Солнце", 695700, 1.3271244e11, 25.38, {}},
                                  {"Меркурий", 2440, 22032, 58.65, {0, .3871 * AU, 194}},
                                  {"Венера", 6052, 324859, -243, {0, .7233 * AU, 240}},
                                  {"Земля", 6371, 398600.44, .99727, {0, AU, 137}},
                                  {"Марс", 3390, 42828, 1.026, {0, 1.5237 * AU, 159.5}},
                                  {"Юпитер", 69911, 126686534, .4135, {0, 5.203 * AU, 42}},
                                  {"Сатурн", 58232, 37931187, .444, {0, 9.54 * AU, 203}},
                                  {"Уран", 25362, 5793939, -.718, {0, 19.19 * AU, 316}},
                                  {"Нептун", 24622, 6836529, .671, {0, 30.07 * AU, 73}},
                                  {"Луна", 1737, 4902.8, 27.322, {3, 384400, 135}},
                                  {"Фобос", 11.3, .00071, .319, {4, 9376, 54}},
                                  {"Деймос", 6.2, .0001, 1.263, {4, 23463, 140}},
                                  {"Ио", 1821, 5959, 1.769, {5, 421700, 12}},
                                  {"Европа", 1561, 3203, 3.551, {5, 671100, 98}},
                                  {"Ганимед", 2634, 9888, 7.155, {5, 1070400, 170}},
                                  {"Каллисто", 2410, 7179, 16.689, {5, 1882700, 272}},
                                  {"Церера", 470, 62.6, .378, {0, 2.77 * AU, 110}},
                                  {"Паллада", 256, 14.3, .325, {0, 2.773 * AU, 28}},
                                  {"Веста", 263, 17.3, .223, {0, 2.362 * AU, 349}}};
constexpr int Natural = std::size(Bodies);

struct Object
{
    std::string name;
    double radius = 0, born = 0;
    bool asteroid = false;
    std::optional<Orbit> orbit;
    mutable double collision = INFINITY;
    // Dense samples rotate through four days. One state per day supports older queries.
    mutable ArraySequence<State> track, days;
    mutable std::size_t last = 0;
};

struct Site
{
    int body = 3;
    double longitude = 0, height = 0;
};

struct Ray
{
    Vec source, destination;
    double emitted;
    double Delay() const { return (destination - source).Length() / C; }
};

double SegmentDistance(Vec a, Vec b, Vec centre);
double VisibleDisc(double sun, double obstacle, double angle);

class World
{
    State Circular(Orbit orbit, double mu, double t) const;
    Vec RayOffset(int i, Vec a, Vec b, double t, double flight) const;
    Vec Gravity(Vec p, double t) const;
    State Integrate(State state, double time, double radius, double& collision) const;
    State At(const Object& object, double time) const;
    ArraySequence<Object> objects;
    const unsigned startDay;

  public:
    explicit World(unsigned startDay = 0) : startDay(startDay) {}
    int AddOrbiter(const std::string& name, Orbit orbit);
    double Time(double t) const { return startDay * Day + t; }
    int Count() const { return Natural + int(objects.GetLength()); }
    double Radius(int i) const { return i < Natural ? Bodies[i].radius : objects.Get(i - Natural).radius; }
    std::string Name(int i) const { return i < Natural ? Bodies[i].name : objects.Get(i - Natural).name; }
    int Launch(const std::string& name, State initial, double radius, double t, bool asteroid);
    State At(int i, double t) const;
    double Born(int i) const { return i < Natural ? 0 : objects.Get(i - Natural).born; }
    bool IsAsteroid(int i) const { return i < Natural ? i >= 16 : objects.Get(i - Natural).asteroid; }
    Object Preview(State initial, double radius, double start, double duration) const;
    bool Exists(int i, double t) const;
    // Natural parent or the dominant local body for a user-launched object.
    int Primary(int body, double time) const;
    State StationState(Site site, double t) const;
    Vec Position(Site site, double t) const { return StationState(site, t).p; }
    double OccultationProbe(Site from, Site to, double start, double end, bool receiving = false) const;
    Ray Signal(Site from, Site to, double t, bool receiving = false) const;
    int Obstruction(Vec a, Vec b, double t, int from = -1, int to = -1, double flight = 0) const;
    bool Clear(Vec a, Vec b, double t, int from = -1, int to = -1) const
    {
        return Obstruction(a, b, t, from, to) < 0;
    }
    double Sunlight(Vec p, double t, int self = -1) const;
};
} // namespace solar
