#pragma once
#include "../lab1/ArraySequence.hpp"
#include <algorithm>
#include <cmath>
#include <string>
#include <filesystem>

namespace solar
{
constexpr double Day = 86400, AU = 149597870.7, C = 299792.458, Pi = 3.141592653589793;
struct Vec
{
    double x=0, y=0, z=0;
    Vec operator+(Vec b) const { return {x+b.x,y+b.y,z+b.z}; }
    Vec operator-(Vec b) const { return {x-b.x,y-b.y,z-b.z}; }
    Vec operator*(double k) const { return {x*k,y*k,z*k}; }
    double Dot(Vec b) const { return x*b.x+y*b.y+z*b.z; }
    Vec Cross(Vec b) const { return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x}; }
    double Length() const { return std::sqrt(Dot(*this)); }
    Vec Unit() const { return *this * (1/std::max(Length(),1e-20)); }
};

struct State { Vec p, v; };
struct Body
{
    int id;
    const char* name;
    double radius, mu, period;
};
inline constexpr Body Bodies[] = {
    {10,"Солнце",695700,1.3271244e11,25.38},
    {199,"Меркурий",2440,22032,58.65},{299,"Венера",6052,324859,-243},
    {399,"Земля",6371,398600.44,.99727},{499,"Марс",3390,42828,1.026},
    {599,"Юпитер",69911,126686534,.4135},{6,"Сатурн",58232,37931187,.444},
    {7,"Уран",25362,5793939,-.718},{8,"Нептун",24622,6836529,.671},
    {301,"Луна",1737,4902.8,27.322},{401,"Фобос",11.3,.00071,.319},
    {402,"Деймос",6.2,.0001,1.263},{501,"Ио",1821,5959,1.769},
    {502,"Европа",1561,3203,3.551},{503,"Ганимед",2634,9888,7.155},
    {504,"Каллисто",2410,7179,16.689},{2000001,"Церера",470,62.6,.378},
    {2000002,"Паллада",256,14.3,.326},{2000004,"Веста",263,17.3,.223}
};
constexpr int Natural = std::size(Bodies);

struct Object
{
    std::string name;
    double radius=0, born=0;
    bool asteroid=false;
    mutable double collision=INFINITY;
    mutable ArraySequence<State> track;
};

struct Site
{
    int body=3;
    double longitude=0, latitude=0, height=0;
};

void LoadKernels(const std::filesystem::path& folder);
double Epoch(const std::string& date);
std::string Calendar(double et);
double SegmentDistance(Vec a, Vec b, Vec centre);
double VisibleDisc(double sun, double obstacle, double angle);

class World
{
    struct Sample { long tick=-1; State state; };
    static constexpr int Slots=512;
    mutable Sample cache[Natural][Slots];
    State SampleAt(int body, long tick) const;
    Vec Gravity(Vec p, double t) const;
    void Integrate(const Object& object) const;
    ArraySequence<Object> objects;
public:
    const double epoch;
    explicit World(const std::string& start="2027-03-01");
    double Limit() const;
    int Count() const { return Natural+int(objects.GetLength()); }
    double Radius(int i) const { return i<Natural ? Bodies[i].radius : objects.Get(i-Natural).radius; }
    std::string Name(int i) const { return i<Natural ? Bodies[i].name : objects.Get(i-Natural).name; }
    int Launch(const std::string& name, State initial, double radius, double t, bool asteroid);
    State At(int i, double t) const;
    bool Exists(int i, double t) const;
    Vec Position(Site site, double t) const;
    double OccultationProbe(Site from,Site to,double start,double end) const;
    bool Clear(Vec a, Vec b, double t, int from=-1, int to=-1) const;
    double Sunlight(Vec p, double t, int self=-1) const;
};
}
