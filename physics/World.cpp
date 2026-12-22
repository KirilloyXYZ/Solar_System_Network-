#include "World.hpp"
#include <SpiceUsr.h>

namespace solar
{
static void CheckSpice()
{
    if (!failed_c()) return;
    char error[1024];
    getmsg_c("LONG",sizeof(error),error);
    reset_c();
    throw std::runtime_error(error);
}

void LoadKernels(const std::filesystem::path& folder)
{
    char action[]="RETURN", output[]="NONE";
    erract_c("SET",0,action);
    errprt_c("SET",0,output);
    kclear_c();
    for (auto file: {"de432s.bsp","jup365_2027.bsp","selected.bsp","rotation.tpc","asteroids.tf"})
    {
        furnsh_c((folder/file).c_str());
        CheckSpice();
    }
}

// Время сценария в секундах TDB от начальной даты.
double Epoch(const std::string& date)
{
    double et;
    char error[256]={}; tparse_c(date.c_str(),sizeof(error),&et,error); if (*error) throw std::invalid_argument(error);
    CheckSpice();
    return et;
}

std::string Calendar(double et)
{
    char s[64];
    etcal_c(et,sizeof(s),s);
    CheckSpice();
    return s;
}

// The scenario editor and telemetry both use the TDB calendar.
static constexpr double KernelEndTdb=883569600.0;

World::World(const std::string& start):epoch(Epoch(start))
{
    if (epoch<Epoch("2027-01-01") || epoch>=Epoch("2027-12-31"))
        throw std::invalid_argument("Выберите дату с 1 января по 30 декабря 2027 года");
}

double World::Limit() const { return KernelEndTdb-epoch; }

State World::SampleAt(int body,long tick) const
{
    auto& slot=cache[body][tick%Slots];
    if (slot.tick!=tick)
    {
        double s[6],lt;
        spkez_c(Bodies[body].id,std::min(epoch+tick*300,KernelEndTdb),
                "ECLIPJ2000","NONE",10,s,&lt);
        CheckSpice();
        slot={tick,{{s[0],s[1],s[2]},{s[3],s[4],s[5]}}};
    }
    return slot.state;
}

static State Interpolate(State a,State b,double u,double dt)
{
    Vec d=b.p-a.p;
    Vec c2=d*3-(a.v*2+b.v)*dt, c3=(a.v+b.v)*dt-d*2;
    return {a.p+(a.v*dt+(c2+c3*u)*u)*u,a.v+(c2*2+c3*(3*u))*(u/dt)};
}

constexpr double Step=30;
State World::At(int i,double t) const
{
    if (i<0 || i>=Count() || !(t>=0 && t<=Limit())) throw std::out_of_range("Вне интервала модели");
    if (!i) return {};
    if (i<Natural)
    {
        long k=long(t/300);
        double dt=std::min(300.,Limit()-300*k);
        if (dt<=0) return SampleAt(i,k);
        return Interpolate(SampleAt(i,k),SampleAt(i,k+1),(t-k*300)/dt,dt);
    }
    auto& obj=objects.Get(i-Natural);
    if (t<obj.born) throw std::out_of_range("Объект ещё не запущен");
    double k=(t-obj.born)/Step;
    auto n=std::size_t(k);
    while (obj.track.GetLength()<=n+1 && std::isinf(obj.collision)) Integrate(obj);
    if (n+1>=obj.track.GetLength()) return obj.track.Get(obj.track.GetLength()-1);
    double dt=std::min(Step,Limit()-obj.born-n*Step);
    return Interpolate(obj.track.Get(n),obj.track.Get(n+1),(t-obj.born-n*Step)/dt,dt);
}

Vec World::Gravity(Vec p,double t) const
{
    Vec a;
    for (int i=0;i<Natural;++i)
    {
        Vec d=At(i,t).p-p;
        double r=std::max(d.Length(),Bodies[i].radius);
        a=a+d*(Bodies[i].mu/(r*r*r));
    }
    return a;
}

void World::Integrate(const Object& o) const
{
    auto i=o.track.GetLength()-1;
    auto s=o.track.Get(i);
    double t=o.born+Step*i,dt=std::min(Step,Limit()-t);
    if (dt<=0) { o.collision=Limit()+1; return; }
    Vec half=s.v+Gravity(s.p,t)*(.5*dt);
    Vec p=s.p+half*dt;
    for (int j=0;j<Natural;++j)
    {
        Vec a=s.p-At(j,t).p,b=p-At(j,t+dt).p;
        double r=Bodies[j].radius+o.radius;
        if (SegmentDistance(a,b,{})<=r)
        {
            Vec d=b-a;
            double q=a.Dot(d),v=d.Dot(d);
            double u=(-q-std::sqrt(std::max(0.,q*q-v*(a.Dot(a)-r*r))))/std::max(1e-30,v);
            o.collision=std::min(o.collision,t+dt*std::clamp(u,0.,1.));
        }
    }
    o.track.Append({p,half+Gravity(p,t+dt)*(.5*dt)});
}

int World::Launch(const std::string& name,State initial,double radius,double t,bool asteroid)
{
    if (!(t>=0 && t<=Limit() && radius>0 && std::isfinite(radius+initial.p.Length()+initial.v.Length())) || name.empty())
        throw std::invalid_argument("Некорректные параметры запуска");
    for (int j=0;j<Count();++j)
        if (Exists(j,t) && (At(j,t).p-initial.p).Length()<=radius+Radius(j))
            throw std::invalid_argument("Начальная точка внутри объекта");
    Object obj;
    obj.name=name; obj.radius=radius; obj.born=t; obj.asteroid=asteroid;
    obj.track.Append(initial);
    objects.Append(obj);
    return Count()-1;
}

bool World::Exists(int i,double t) const
{
    if (i<Natural) return i>=0;
    auto& o=objects.Get(i-Natural);
    if (t<o.born) return false;
    At(i,t);
    return t<o.collision;
}

Vec World::Position(Site s,double t) const
{
    auto p=At(s.body,t).p;
    if (s.body>=Natural) return p;
    double lon=s.longitude*Pi/180, lat=s.latitude*Pi/180;
    double r=Radius(s.body)+s.height+.001;
    if (s.body>=16) lon+=2*Pi*(epoch+t)/(Day*Bodies[s.body].period);
    Vec local{r*cos(lat)*cos(lon),r*cos(lat)*sin(lon),r*sin(lat)};
    if (s.body>=16) return p+local;
    double m[3][3],in[]={local.x,local.y,local.z},out[3];
    int id=Bodies[s.body].id;
    tipbod_c("J2000",id<10 ? id*100+99 : id,epoch+t,m);
    CheckSpice();
    mtxv_c(m,in,out);
    double rot[3][3],ecl[3];
    pxform_c("J2000","ECLIPJ2000",epoch+t,rot);
    mxv_c(rot,out,ecl);
    return p+Vec{ecl[0],ecl[1],ecl[2]};
}

double SegmentDistance(Vec a,Vec b,Vec centre)
{
    Vec d=b-a;
    double u=std::clamp((centre-a).Dot(d)/std::max(d.Dot(d),1e-30),0.,1.);
    return (a+d*u-centre).Length();
}

double World::OccultationProbe(Site from,Site to,double start,double end) const
{
    // For a moving obstacle, probe its estimated closest approach between samples.
    // Linear relative motion guides sampling; curved trajectories still have finite resolution.
    if (end-start<0.04 || !objects.GetLength() || !Exists(from.body,start) || !Exists(to.body,start)) return end;
    auto offset=[&](int body,double t){
        Vec a=Position(from,t),d=Position(to,t)-a,relative=At(body,t).p-a;
        return relative-d*std::clamp(relative.Dot(d)/std::max(d.Dot(d),1e-30),0.,1.);
    };
    double probe=end;
    for (int body=Natural;body<Count();++body)
    {
        if (body==from.body || body==to.body || !Exists(body,start) || !Exists(body,end)) continue;
        Vec first=offset(body,start),delta=offset(body,end)-first;
        double u=-first.Dot(delta)/std::max(delta.Dot(delta),1e-30);
        double moment=start+u*(end-start);
        if (moment>start+.02 && moment<probe-.02 && (first+delta*u).Length()<=Radius(body)*1.1)
            probe=moment;
    }
    return probe;
}

bool World::Clear(Vec a,Vec b,double t,int from,int to) const
{
    for (int i=0;i<Count();++i)
    {
        if (i>=Natural && (i==from || i==to)) continue;
        if (Exists(i,t) && SegmentDistance(a,b,At(i,t).p)<Radius(i)) return false;
    }
    return true;
}

double VisibleDisc(double a,double b,double d)
{
    if (d>=a+b) return 1;
    if (d<=std::abs(a-b)) return std::max(0.,1-b*b/(a*a));
    auto segment=[](double r,double x)
    { return r*r*acos(std::clamp(x/r,-1.,1.))-x*sqrt(std::max(0.,r*r-x*x)); };
    double x=(d*d+a*a-b*b)/(2*d);
    return std::clamp(1-(segment(a,x)+segment(b,d-x))/(Pi*a*a),0.,1.);
}

double World::Sunlight(Vec p,double t,int self) const
{
    double r=p.Length(), visible=1;
    if (r<=Radius(0)) return 0;
    for (int j=1;j<Count();++j)
    {
        if ((j==self && j>=Natural) || !Exists(j,t)) continue;
        Vec d=At(j,t).p-p;
        double l=d.Length();
        if (l>=r || d.Dot(p)>0) continue;
        double angle=acos(std::clamp(-d.Dot(p)/(r*l),-1.,1.));
        visible=std::min(visible,VisibleDisc(asin(Radius(0)/r),asin(std::min(1.,Radius(j)/l)),angle));
    }
    return visible;
}
}
