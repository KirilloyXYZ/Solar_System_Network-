#include "Executor.hpp"
#include "../network/Science.hpp"

namespace solar
{
bool Executor::Prepare(const Network& net, const Station& station, const Job& job, double now, Attempt& attempt,
                       std::string& reason)
{
    if (active) throw std::logic_error("Исполнитель занят");
    if (!job.Local() && !net.CanStart(attempt.hop, job, now, reason)) return false;
    attempt.reservedFor = job.Local() ? station.id : attempt.hop.to;
    attempt.reserved = job.Local() ? Requirements(job.kind).storage
                                   : TransferRules::Reservation(net.Get(attempt.reservedFor), job, job.Size());
    if (net.Get(attempt.reservedFor).Free() < attempt.reserved)
    {
        reason = "Недостаточно памяти";
        return false;
    }
    if (job.Local())
    {
        auto instrument = Requirements(job.kind);
        attempt.finish = now + instrument.seconds;
        bool ok = false;
        net.Charge(station.id, station.state.charge, now, attempt.finish, instrument.watts, &ok);
        if (!ok || station.state.charge <= 0 || (!station.settings.science && job.kind != Kind::Fetch))
            reason = "Прибор недоступен";
        else if (job.kind == Kind::Fetch && !station.Find(job.request.file))
            reason = "Нет версии файла";
        return reason.empty();
    }
    attempt.finish = attempt.hop.ready;
    attempt.frame = Encode(job);
    return true;
}

void Executor::Start(Station& sender, Station& receiver, Attempt attempt)
{
    receiver.Reserve(attempt.reserved);
    if (!attempt.job.Local()) sender.Reserve(attempt.job.Size());
    active.emplace(std::move(attempt));
}

Attempt Executor::Finish(Station& sender, Station& receiver)
{
    Attempt attempt = std::move(active.value());
    active.reset();
    receiver.Release();
    if (!attempt.job.Local())
    {
        sender.Release();
        if (attempt.received != attempt.frame.size())
        {
            attempt.broken = true;
            if (attempt.reason.empty()) attempt.reason = "Неполный кадр";
        }
    }
    return attempt;
}

static double Overlap(Interval a, double start, double end)
{
    return std::max(0., std::min(a.end, end) - std::max(a.begin, start));
}

void Executor::AdvancePower(const Network& net, Station& station, Metrics& stats, double now, double endTime)
{
    Interval work{};
    double power = 0;
    if (active)
    {
        auto& attempt = *active;
        auto& hop = attempt.hop;
        if (attempt.job.Local() && !attempt.broken && attempt.actor == station.id)
        {
            work = {attempt.start, attempt.finish};
            power = Requirements(attempt.job.kind).watts;
        }
        if (station.id == hop.from && !attempt.txStopped)
        {
            work = hop.tx;
            power = net.GetMode(hop.mode).transmit;
        }
        if (station.id == hop.to && !attempt.rxStopped)
        {
            work = hop.rx;
            power = net.GetMode(hop.mode).receive;
        }
    }
    double start = std::clamp(work.begin, now, endTime), end = std::clamp(work.end, now, endTime);
    station.state.charge = net.Charge(station.id, station.state.charge, now, start);
    if (start < end)
    {
        auto status = net.Status(station.id, (start + end) / 2);
        bool online = status == Terminal::Ready, ok;
        double draw = online ? power : 0;
        station.state.charge = net.Charge(station.id, station.state.charge, start, end, draw, &ok);
        stats.joules += draw * (end - start);
        if (!ok || !online)
        {
            active->broken = true;
            if (station.id == active->hop.from) active->txStopped = true;
            if (station.id == active->hop.to) active->rxStopped = true;
            if (active->reason.empty())
            {
                const char* reason = status == Terminal::Failed  ? "отказ терминала"
                                     : status == Terminal::Power ? "сбой питания"
                                     : !online                   ? "станция вне сети"
                                                                 : "не хватает питания";
                const char* role = active->job.Local()              ? ""
                                   : station.id == active->hop.from ? "передатчик · "
                                                                    : "приёмник · ";
                active->reason = std::string(role) + reason;
            }
        }
    }
    station.state.charge = net.Charge(station.id, station.state.charge, end, endTime);
}

void Executor::AdvanceSignal(const Network& net, Metrics& stats, double now, double endTime, Phase phase)
{
    if (!active || active->job.Local()) return;
    auto& attempt = *active;
    auto& hop = attempt.hop;
    const bool tx = phase == Phase::Transmit;
    Interval span = tx ? hop.tx : hop.rx;
    double dt = Overlap(span, now, endTime);
    if (dt <= 0) return;
    auto& done = tx ? attempt.emitted : attempt.received;
    double mid = std::max(now, span.begin) + dt * .5;
    auto link = net.Link(hop.from, hop.to, hop.mode, mid, phase);
    bool& stopped = tx ? attempt.txStopped : attempt.rxStopped;
    if (!link.usable || stopped)
    {
        if (attempt.reason.empty()) attempt.reason = tx ? "Обрыв излучения" : "Обрыв приёма";
        stopped = true;
        attempt.broken = true;
        return;
    }
    std::size_t limit =
        endTime >= span.end
            ? attempt.frame.size()
            : std::size_t(attempt.frame.size() * (endTime - span.begin) / (span.end - span.begin));
    if (!tx) limit = std::min(limit, attempt.emitted);
    if (limit <= done) return;
    if (!tx && link.ber > 0)
    {
        // Compare the sampled gap with the remaining bits before narrowing.
        // Very small BERs can produce a gap larger than any integer type.
        std::exponential_distribution<double> gap(-std::log1p(-link.ber));
        auto bits = (limit - done) * 8;
        for (std::size_t bit = 0; bit < bits;)
        {
            double skip = gap(errors);
            if (skip >= double(bits - bit)) break;
            bit += std::size_t(skip);
            attempt.frame[done + bit / 8] ^= char(1u << (bit % 8));
            ++bit;
        }
    }
    (tx ? stats.emitted : stats.received) += limit - done;
    done = limit;
}
} // namespace solar
