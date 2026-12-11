#pragma once
#include "../network/Network.hpp"

namespace solar
{
struct Policy
{
    Strategy strategy=Strategy::Risk;
    double alpha=3600;
    bool firstOnly=false;
    int maxSearches=64;
};

double UnionDuration(ArraySequence<Interval> intervals);
double Probability(const Network& n,const Plan& plan,double now,double bits,bool firstOnly);
Choice Decide(const Network& n,const Job& job,Address origin,double now,Policy policy);
}
