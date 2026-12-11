#include "../experiments/Measurements.hpp"
#include <cassert>
#include <sstream>
#include <algorithm>

int main()
{
    solar::Measurement m;
    assert(!std::isfinite(m.Mean()));
    m.Observe(20,30,30,false,100);
    m.Observe(10,50,20,false,12);
    m.Observe(20,INFINITY,50,true,0);
    m.Observe(20,INFINITY,50,false,0);
    assert(m.total==4 && m.onTime==1 && m.late==1 && m.pending==1 && m.expired==1);
    assert(m.Success()==25 && m.Mean()==25 && m.useful==112);
    std::ostringstream header,data;
    solar::Measurement::Header(header);
    m.Write(data);
    auto h=header.str(), d=data.str();
    assert(std::count(h.begin(),h.end(),',')==std::count(d.begin(),d.end(),','));
    assert(d.find(",25,25,0,112,")!=std::string::npos);
}
