#include "Science.hpp"
#include <sstream>
#include <iomanip>
namespace solar {
std::string Camera(const World& w,Site site,int target,double t)
{
    constexpr int width=CameraWidth,height=CameraHeight;
    Vec centre=w.At(target,t).p,view=(w.Position(site,t)-centre).Unit();
    Vec u=view.Cross(std::abs(view.z)>.98 ? Vec{0,1,0}:Vec{0,0,1}).Unit(),v=view.Cross(u);
    Vec light=(centre*(-1)).Unit();
    std::string image=CameraHeader;
    image.reserve(Requirements(Kind::Camera).storage);
    for (int y=0;y<height;++y) for (int x=0;x<width;++x)
    {
        double a=(x-width*.5)/53.,b=(y-height*.5)/53.,r=a*a+b*b;
        if (r>1) { image.append("\x04\x08\x13",3); continue; }
        auto normal=u*a+v*b+view*sqrt(1-r);
        double shade=.05+.89*std::max(0.,normal.Dot(light));
        double bands=sin(normal.z*44+2*sin(normal.x*7)+target);
        double base=160+30*bands+20*sin(normal.y*29+normal.x*17);
        for (double value:{target==4 ? 240.:base,base*.87,target==3 ? 245.:base*.72})
            image.push_back(char(int(value*shade)));
    }
    return image;
}

std::string Telemetry(const Network& n,const Station& s,double t)
{
    auto p=n.Environment().Position(s.site,t);
    double delta=std::min(1.,n.Environment().Limit()-t);
    auto v=delta>0 ? (n.Environment().Position(s.site,t+delta)-p)*(1/delta) : n.Environment().At(s.site.body,t).v;
    std::ostringstream out;
    out<<"tdb,station,x_km,y_km,z_km,vx_kms,vy_kms,vz_kms,charge_J,generation_W,free_bytes,episodes\n"
       <<std::setprecision(13)<<Calendar(n.Environment().epoch+t)<<','<<s.id<<','<<p.x<<','<<p.y<<','<<p.z
       <<','<<v.x<<','<<v.y<<','<<v.z<<','<<s.state.charge<<','<<n.Generation(s.id,t)<<','<<s.Free()<<','
       <<n.Events().GetLength()<<'\n';
    return out.str();
}

}
