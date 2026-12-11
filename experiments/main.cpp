#include "Experiments.hpp"
#include <iostream>

int main(int argc,char** argv)
{
    try
    {
        solar::LoadKernels("data/kernels");
        solar::Config cfg;
        if (argc>1) cfg.environment=std::stoul(argv[1]);
        if (argc>2) cfg.errors=std::stoul(argv[2]);
        if (argc>3) cfg.date=argv[3];
        solar::Experiment trial(cfg);
        while (!trial.Done()) trial.Tick();
        trial.Export(std::cout);
    }
    catch (const std::exception& error)
    {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
