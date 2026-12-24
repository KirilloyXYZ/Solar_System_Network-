#pragma once
#include "Station.hpp"
#include <chrono>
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
    double berThreshold = 0; // Required signal / noise density for this mode.
};
struct Window
{
    int mode;
    Interval time;
};
struct Channel
{
    bool enabled = true;
    ArraySequence<Window> contacts;
    // The sampled prefix ends at through, the complete forecast ends at until.
    double begin = 0, through = 0, until = -1;
    Id generation = 0;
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
enum class Terminal
{
    Ready,
    Disabled,
    Missing,
    Failed,
    Power
};
enum class ArcState
{
    Missing,
    Disabled,
    Enabled
};
struct RadioReport
{
    Radio radio;
    Terminal sender = Terminal::Ready, receiver = Terminal::Ready;
    bool txSupported = false, rxSupported = false, coincident = false, evaluated = false;
    int obstruction = -1;
    double noiseLoss = 0, stormLoss = 0, signal = 0, capacity = 0, minimumPower = 0;
    double marginDb = NAN;
    bool rateExceeded = false, berExceeded = false;
};
struct DirectionReport
{
    Address from = 0, to = 0;
    ArcState arc = ArcState::Missing;
    bool active = false;
    double distance = 0, delay = 0;
    ArraySequence<RadioReport> modes;
    int best = -1;
};
Radio EvaluateRadio(const Mode&, double antennaGain, double noiseK, double distance, double lossDb,
                    RadioReport* report = nullptr);
inline double StormDelay(Vec a, Vec b, bool plasma)
{
    return plasma ? SegmentDistance(a, b, {}) / 800 : std::min(a.Length(), b.Length()) / C;
}

namespace RadioModel
{
constexpr double NoiseDb = 60, LightDb = 35, PlasmaDb = 20;
double Loss(const Network&, Address from, Address to, int mode, double time, const Ray& ray,
            RadioReport* report = nullptr);
Radio Link(const Network&, Address from, Address to, int mode, double time, Phase phase,
           RadioReport* report = nullptr);
}
namespace PowerModel
{
double Generation(const Network&, Address id, double time);
double Charge(const Network&, Address id, double energy, double begin, double end, double load, bool* ok);
} // namespace PowerModel

class ContactForecast
{
    Id generation = 1, previewId = 0;
    Channel preview;
    double horizon = Day, sample = 60;
    Channel Extend(const Network&, Address, Address, const Channel&, double now, bool full,
                   std::chrono::steady_clock::time_point deadline) const;
    bool Valid(const Channel&, double now) const;

  public:
    using Clock = std::chrono::steady_clock;
    void ClearPreview() { previewId = 0; }
    void Invalidate() { ++generation; }
    static constexpr double IdleStep = 1800;
    bool Prepare(const Network&, Graph&, double now, bool full, Clock::time_point deadline) const;
    const Channel& Inspect(const Network&, const Graph&, Address, Address, double now,
                           Clock::time_point deadline);
    double Horizon() const { return horizon; }
    void Configure(double duration, double step);
    void Update(const Network&, Graph&, double now) const;
    double NextProbe(const Network&, Address from, Address to, double start, double end,
                     Phase phase = Phase::Transmit) const;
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
