#include "Experiments.hpp"
#include <iostream>

int main(int argc,char** argv)
{
    try
    {
        solar::Config cfg;
        if (argc>1) cfg.environment=std::stoul(argv[1]);
        if (argc>2) cfg.errors=std::stoul(argv[2]);
        if (argc > 3)
        {
            std::string day = argv[3];
            auto value = std::stoul(day);
            if (day.find_first_not_of("0123456789") != std::string::npos || value > UINT32_MAX || argc > 5)
                throw std::invalid_argument("Укажите номер начальных суток и сценарий 0–3");
            cfg.startDay = unsigned(value);
        }
        int scenario=argc>4 ? std::stoi(argv[4]) : 0;
        if (scenario<0 || std::size_t(scenario)>=std::size(solar::TrialNames)) throw std::invalid_argument("Номер сценария");
        solar::Experiment trial(cfg,solar::TrialScenario(scenario));
        while (!trial.Done()) trial.Tick();
        trial.Export(std::cout);
    }
    catch (const std::exception& error)
    {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
