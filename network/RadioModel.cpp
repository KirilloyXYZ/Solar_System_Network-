#include "Network.hpp"
namespace solar
{
Radio RadioModel::Link(const Network& net, Address from, Address to, int modeId, double t, Phase phase)
{
    const auto& sender = net.Get(from);
    const auto& receiver = net.Get(to);
    const auto& mode = net.GetMode(modeId);
    if (!sender.settings.Supports(modeId) || !receiver.settings.Supports(modeId)) return {};
    // An outage at the transmitter does not affect a signal already in flight.
    if (phase != Phase::Receive && !net.Online(from, t)) return {};
    if (phase != Phase::Transmit && !net.Online(to, t)) return {};
    if (!net.Environment().Exists(receiver.site.body, t)) return {};
    Vec p = net.Environment().Position(sender.site, t), q = net.Environment().Position(receiver.site, t);
    double distance = (p - q).Length();
    if (distance < .001 || !net.Environment().Clear(p, q, t, sender.site.body, receiver.site.body)) return {};
    double loss = 0;
    for (auto& event : net.Events())
    {
        auto& source = event.source;
        if (source.kind != Hazard::Storm && source.kind != Hazard::Noise) continue;
        if (!net.Affects(source, from, t, modeId) && !net.Affects(source, to, t, modeId)) continue;
        double age = t - event.start;
        auto active = [&](double delay) { return age >= delay && age < delay + source.duration; };
        if (source.kind == Hazard::Noise && active(0)) loss += source.strength * 60;
        if (source.kind == Hazard::Storm)
        {
            if (active(StormDelay(p, q, false))) loss += 35 * source.strength;
            if (active(StormDelay(p, q, true))) loss += 20 * source.strength;
        }
    }
    return EvaluateRadio(mode, sender.settings.gain + receiver.settings.gain, receiver.settings.noiseK,
                         distance, loss);
}

Radio EvaluateRadio(const Mode& mode, double antennaGain, double noiseK, double distance, double lossDb)
{
    constexpr double systemLossDb = 2;
    double ratio = C / (4 * Pi * distance * mode.frequency);
    double signal = mode.watts * std::pow(10., (antennaGain - systemLossDb - lossDb) / 10) * ratio * ratio;
    double density = 1.380649e-23 * noiseK;
    double limit = mode.bandwidth * std::log2(1 + signal / (density * mode.bandwidth));
    double ber = .5 * std::erfc(std::sqrt(signal / (density * mode.rate)));
    return {distance / C, ber, mode.rate <= limit && ber <= mode.maxBer};
}

} // namespace solar
