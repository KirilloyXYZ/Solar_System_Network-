#pragma once
#include "Station.hpp"
#include "../graph/DynamicGraph.hpp"

namespace solar
{
class Network;
enum class Hazard
{
    Storm,
    Noise,
    Terminal,
    Power
};
struct Source
{
    Hazard kind = Hazard::Storm;
    double perDay = 0, duration = 600, strength = 1;
    Address target = 0;
    int band = -1;
    double radius = 0;
    double Probability(double seconds) const { return -std::expm1(-perDay * seconds / Day); }
};
struct Episode
{
    Id id;
    Source source;
    double start;
};
struct Mode
{
    double rate, watts, transmit, receive, frequency, bandwidth, maxBer;
    std::string name;
};
struct Window
{
    int mode;
    Interval time;
    double delay, ber;
};
struct Channel
{
    bool enabled = true;
    ArraySequence<Window> contacts;
};

using Graph = DynamicGraph<Address, Address, Channel>;
enum class Phase
{
    Contact,
    Transmit,
    Receive
};
struct Radio
{
    double delay = 0, ber = 0;
    bool usable = false;
};
Radio EvaluateRadio(const Mode&, double antennaGain, double noiseK, double distance, double lossDb);
inline double StormDelay(Vec a, Vec b, bool plasma)
{
    return plasma ? SegmentDistance(a, b, {}) / 800 : std::min(a.Length(), b.Length()) / C;
}

namespace RadioModel
{
Radio Link(const Network&, Address from, Address to, int mode, double time, Phase phase);
}
namespace PowerModel
{
double Generation(const Network&, Address id, double time);
double Charge(const Network&, Address id, double energy, double begin, double end, double load, bool* ok);
} // namespace PowerModel

class ContactForecast
{
    double validUntil = -1, cachedAt = -1;
    double horizon = Day, sample = 60;
    Channel Profile(const Network&, Address a, Address b, double now, double end) const;

  public:
    void Invalidate() { validUntil = -1; }
    double Horizon() const { return horizon; }
    void Configure(double duration, double step);
    void Update(const Network&, Graph&, double now);
    double NextProbe(const Network&, Address from, Address to, double start, double end) const;
    bool CanUse(const Network&, Address from, Address to, int mode, Interval span, Phase phase) const;
};

enum class Constraint
{
    None,
    Memory,
    Power,
    Energy
};
struct TransferAssessment
{
    Constraint failure = Constraint::None;
    double chargeAfterReception = 0;
};
namespace TransferRules
{
const char* Reason(Constraint);
std::size_t Reservation(const Station& receiver, const Job& job, std::size_t frameBytes);
TransferAssessment Assess(const Network&, const Job&, const Hop&, double now, const Hop* previous);
} // namespace TransferRules
} // namespace solar
