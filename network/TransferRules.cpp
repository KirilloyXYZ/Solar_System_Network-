#include "Network.hpp"
#include <charconv>
namespace solar
{
const char* TransferRules::Reason(Constraint reason)
{
    switch (reason)
    {
        case Constraint::Memory:
            return "Недостаточно памяти приёмника";
        case Constraint::Power:
            return "Превышена допустимая мощность";
        case Constraint::Energy:
            return "Недостаточно заряда";
        case Constraint::None:
            return "";
    }
    throw std::logic_error("Неизвестное ограничение");
}

std::size_t TransferRules::Reservation(const Station& receiver, const Job& job, std::size_t frameBytes)
{
    if (receiver.id != job.destination) return frameBytes + sizeof(std::uint32_t);
    if (job.kind == Kind::Manifest)
    {
        for (const auto& file : receiver.inbox)
            if (file.request.id == job.request.id && file.version == job.version) return frameBytes;
        // After verification the manifest buffer is reused for the file and next frame header.
        std::size_t fileBytes = 0;
        const char* begin = job.bytes.data();
        const auto parsed = std::from_chars(begin, begin + job.bytes.size(), fileBytes);
        if (parsed.ec == std::errc() && fileBytes <= UINT32_MAX)
            return std::max(frameBytes, fileBytes + frameBytes - job.bytes.size());
    }
    // The manifest already reserved the payload range. Only the frame overhead is extra.
    if (job.kind == Kind::Block)
        for (const auto& file : receiver.inbox)
            if (file.request.id == job.request.id && file.version == job.version && !file.done &&
                job.index < file.received.GetLength() && job.bytes.size() <= file.bytes.size())
                return frameBytes - job.bytes.size();
    return frameBytes;
}

TransferAssessment TransferRules::Assess(const Network& net, const Job& job, const Hop& hop, double now,
                                         const Hop* previous)
{
    const auto& sender = net.Get(hop.from);
    const auto& receiver = net.Get(hop.to);
    const auto& mode = net.GetMode(hop.mode);
    if (receiver.Free() < Reservation(receiver, job, hop.frameBytes)) return {Constraint::Memory};
    if (sender.settings.base + mode.transmit > sender.settings.peak ||
        receiver.settings.base + mode.receive > receiver.settings.peak)
        return {Constraint::Power};

    // For a relay, carry forward the charge of this particular arrival.
    double tx = net.Charge(sender.id, previous ? previous->chargeAfterReception : sender.state.charge,
                           previous ? previous->rx.end : now, hop.tx.begin);
    double rx = net.Charge(receiver.id, receiver.state.charge, now, hop.rx.begin);
    bool txOk, rxOk;
    net.Charge(sender.id, tx, hop.tx.begin, hop.tx.end, mode.transmit, &txOk);
    double left = net.Charge(receiver.id, rx, hop.rx.begin, hop.rx.end, mode.receive, &rxOk);
    if (tx <= 0 || rx <= 0 || !txOk || !rxOk) return {Constraint::Energy};
    return {Constraint::None, left};
}

bool Network::CanStart(const Hop& hop, const Job& job, double now, std::string& error) const
{
    const auto size = job.Size();
    auto fail = [&](const char* why)
    {
        error = why;
        return false;
    };
    if (!graph.ContainsArc(hop.from, hop.to) || graph.GetArcId(hop.from, hop.to) != hop.arc ||
        !graph.GetArcData(hop.from, hop.to).enabled)
        return fail("Канал удалён или заменён");
    if (hop.mode < 0 || hop.mode >= ModeCount()) return fail("Радиорежим недоступен");
    auto& mode = GetMode(hop.mode);
    auto radio = Link(hop.from, hop.to, hop.mode, now, Phase::Transmit);
    double duration = 8. * size / mode.rate;
    double rxStart = now + radio.delay;
    if (hop.frameBytes != size || !radio.usable || hop.tx.begin != now || hop.tx.end != now + duration ||
        hop.rx.begin != rxStart || hop.rx.end != rxStart + duration ||
        hop.ready != hop.rx.end + FrameProcessingTime)
        return fail("Параметры передачи изменились");
    if (hop.tx.begin < hop.window.begin || hop.ready > world.Limit() || hop.tx.end > hop.window.end ||
        !forecast.CanUse(*this, hop.from, hop.to, hop.mode, hop.tx, Phase::Transmit) ||
        !CanReceive(hop.from, hop.to, hop.mode, hop.rx))
        return fail("Окно закрыто");
    auto assessment = TransferRules::Assess(*this, job, hop, now, nullptr);
    if (assessment.failure != Constraint::None) return fail(TransferRules::Reason(assessment.failure));
    return true;
}
} // namespace solar
