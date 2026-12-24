#pragma once
#include <cstddef>
#include <cmath>
#include <limits>
#include <iomanip>
#include <ostream>
#include <string>

namespace solar
{
struct Measurement
{
    int variant=0;
    unsigned environment=0,errors=0;
    double alpha=0,rate=0,battery=0;
    bool relay=true;
    int total=0, onTime=0, late=0, expired=0, pending=0;
    int failures=0, retries=0, noRoute=0, frames=0,refused=0,limited=0;
    std::size_t useful=0;
    double elapsed=0, wait=0, energy=0;
    unsigned startDay = 0;
    std::string strategy;
    int scenario=0;
    bool firstOnly=false;
    std::size_t emitted=0,received=0;

    void Observe(double created,double delivered,double deadline,bool timedOut,std::size_t size)
    {
        ++total;
        if (std::isfinite(delivered))
        {
            if (delivered<=deadline) ++onTime;
            else ++late;
            elapsed+=delivered-created;
            useful+=size;
        }
        else if (timedOut) ++expired;
        else ++pending;
    }
    double Success() const { return total ? 100.*onTime/total : 0.; }
    double Mean() const { return onTime+late ? elapsed/(onTime+late) : std::numeric_limits<double>::infinity(); }

    static void Header(std::ostream& out)
    {
        out << "variant,start_day,environment_seed,error_seed,alpha_s,rate_factor,battery_factor,relays,"
               "tasks,on_time,late,expired,pending,on_time_pct,mean_s,queue_wait_s,useful_bytes,"
               "operation_j,retries,frames,failed_frames,no_route_decisions,strategy,first_only,scenario,"
               "emitted_bytes,received_bytes,refused_decisions,truncated_searches\n";
    }
    void Write(std::ostream& out) const
    {
        out << std::setprecision(15) << variant << ',' << startDay << ',' << environment << ',' << errors << ','
            << alpha << ',' << rate << ',' << battery << ',' << relay << ',' << total << ',' << onTime << ','
            << late << ',' << expired << ',' << pending << ',' << Success() << ',';
        if (std::isfinite(Mean())) out<<Mean();
        out<<','<<wait<<','<<useful<<','<<energy<<','<<retries<<','<<frames<<','<<failures<<','<<noRoute
           <<','<<strategy<<','<<firstOnly<<','<<scenario<<','<<emitted<<','<<received<<','<<refused<<','<<limited<<'\n';
    }
};
}
