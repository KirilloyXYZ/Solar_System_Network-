#pragma once
#include "../simulation/Simulator.hpp"
#include "Measurements.hpp"

namespace solar
{
enum class TrialScenario { EarthMars, RelayLimits, Interference, DownstreamRisk };
inline constexpr const char* TrialNames[]={"Земля — Марс","Ограниченный ретранслятор","Помехи и нагрузка","Риск второго перехода"};
class Experiment
{
    struct Variant { Policy policy; std::string name; };
    ArraySequence<Variant> variants;
    Config scenario;
    TrialScenario trial;
    std::unique_ptr<Simulator> run;
    int variant=0;
    double limit=0;
    void Begin();
    void Collect();
public:
    ArraySequence<Measurement> rows;
    explicit Experiment(Config config,TrialScenario trial=TrialScenario::EarthMars);
    bool Done() const { return std::size_t(variant)==variants.GetLength(); }
    const std::string& VariantName(int i) const { return variants.Get(i).name; }
    double Progress() const;
    void Tick();
    void Export(std::ostream& out) const;
};
}
