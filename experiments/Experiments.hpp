#pragma once
#include "../simulation/Simulator.hpp"
#include "Measurements.hpp"

namespace solar
{
inline constexpr const char* Variants[]={
    "Текущие каналы","Окна контактов","Окна и ресурсы","Риск всего пути",
    "Весь путь, α = 0","Риск первого шага"
};
class Experiment
{
    Config scenario;
    std::unique_ptr<Simulator> run;
    int variant=0;
    double limit=0;
    void Begin();
    void Collect();
public:
    ArraySequence<Measurement> rows;
    explicit Experiment(Config config);
    bool Done() const { return variant==6; }
    double Progress() const;
    void Tick();
    void Export(std::ostream& out) const;
};
}
