#include "Network.hpp"
namespace solar
{
Radio RadioModel::Link(const Network& net, Address from, Address to, int modeId, double t, Phase phase,
                       RadioReport* report)
{
    const auto& sender = net.Get(from);
    const auto& receiver = net.Get(to);
    const auto& mode = net.GetMode(modeId);
    bool tx = sender.settings.Supports(modeId), rx = receiver.settings.Supports(modeId);
    if (!report && (!tx || !rx)) return {};
    // A signal already in flight survives a transmitter outage.
    auto a = phase == Phase::Receive ? Terminal::Ready : net.Status(from, t);
    if (!report && a != Terminal::Ready) return {};
    auto b = phase == Phase::Transmit ? Terminal::Ready : net.Status(to, t);
    if (report)
    {
        *report = {};
        report->txSupported = tx;
        report->rxSupported = rx;
        report->sender = a;
        report->receiver = b;
    }
    if (!tx || !rx || a != Terminal::Ready || b != Terminal::Ready) return {};
    const auto& world = net.Environment();
    auto ray = world.Signal(sender.site, receiver.site, t, phase == Phase::Receive);
    double arrival = phase == Phase::Receive ? t : t + ray.Delay();
    if (!world.Exists(sender.site.body, ray.emitted) || !world.Exists(receiver.site.body, arrival)) return {};
    auto p = ray.source, q = ray.destination;
    double distance = (p - q).Length();
    if (distance < .001)
    {
        if (report) report->coincident = true;
        return {};
    }
    int obstacle =
        world.Obstruction(p, q, ray.emitted, sender.site.body, receiver.site.body, arrival - ray.emitted);
    if (report) report->obstruction = obstacle;
    if (obstacle >= 0) return {};
    double loss = Loss(net, from, to, modeId, t, ray, report);
    return EvaluateRadio(mode, sender.settings.gain + receiver.settings.gain, receiver.settings.noiseK,
                         distance, loss, report);
}

double RadioModel::Loss(const Network& net, Address from, Address to, int mode, double time,
                        const Ray& ray, RadioReport* report)
{
    double noise = 0, storm = 0;
    for (const auto& event : net.EventsFrom(time, &ray))
    {
        if (event.start > time) { break; }
        const auto& source = event.source;
        if (source.kind != Hazard::Storm && source.kind != Hazard::Noise) { continue; }
        if (!net.Affects(source, from, time, mode) && !net.Affects(source, to, time, mode)) { continue; }
        double age = time - event.start;
        if (source.kind == Hazard::Noise)
        {
            if (age < source.duration) { noise += NoiseDb * source.strength; }
            continue;
        }
        for (bool plasma : {false, true})
        {
            double delay = StormDelay(ray.source, ray.destination, plasma);
            if (age >= delay && age < delay + source.duration)
            {
                storm += (plasma ? PlasmaDb : LightDb) * source.strength;
            }
        }
    }
    if (report)
    {
        report->noiseLoss = noise;
        report->stormLoss = storm;
    }
    return noise + storm;
}

Radio EvaluateRadio(const Mode& mode, double antennaGain, double noiseK, double distance, double lossDb,
                    RadioReport* report)
{
    constexpr double systemLossDb = 2;
    double ratio = C / (4 * Pi * distance * mode.frequency);
    double signal = mode.watts * std::pow(10., (antennaGain - systemLossDb - lossDb) / 10) * ratio * ratio;
    double density = 1.380649e-23 * noiseK;
    double limit = mode.bandwidth * std::log2(1 + signal / (density * mode.bandwidth));
    double ber = .5 * std::erfc(std::sqrt(signal / (density * mode.rate)));
    if (report)
    {
        report->evaluated = true;
        report->signal = signal;
        report->capacity = limit;
        // Invert the same Shannon bound without introducing a sensitivity cutoff.
        report->minimumPower = density * mode.bandwidth * std::expm1(std::log(2.) * mode.rate / mode.bandwidth);
        report->rateExceeded = mode.rate > limit;
        report->berExceeded = ber > mode.maxBer;
    }
    return {distance / C, ber, mode.rate <= limit && ber <= mode.maxBer};
}

} // namespace solar
