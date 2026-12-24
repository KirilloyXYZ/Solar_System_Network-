#include "Simulator.hpp"

namespace solar
{
std::string Simulator::Label(Address id) const
{
    return net.graph.ContainsVertex(id) ? net.Get(id).name : "№" + std::to_string(id);
}

void Simulator::LogStart(const Station& station, const Attempt& attempt, bool retry)
{
    const auto& job = attempt.job;
    const auto id = job.request.id;
    const auto to = attempt.hop.to;
    std::string task = std::string(KindName(job.kind)) + " №" + std::to_string(id);
    if (job.Local())
    {
        Log(station.name + " · " + task, EventType::Info, station.id, 0, id);
        return;
    }
    if (job.repeated && job.kind == Kind::Command)
    {
        std::string path = std::to_string(station.id);
        for (const auto& hop : protocol.Lookup(id).retry.hops)
        {
            path += " > " + std::to_string(hop.to);
        }
        bool changed = job.failedNext && job.failedNext != to;
        Log((changed ? "Найден обход · " : "Пересчёт · ") + path, EventType::Route, station.id, to, id);
    }
    Log((retry ? "Повтор · " : "") + task + " · " + station.name + " > " + Label(to),
        EventType::Transmission, station.id, to, id);
}

void Simulator::LogFinish(const Station& station, const Attempt& attempt, bool delivered)
{
    const auto& job = attempt.job;
    auto task = " №" + std::to_string(job.request.id);
    auto record = [&](std::string text, EventType type = EventType::Info)
    { Log(std::move(text), type, station.id, attempt.hop.to, job.request.id); };
    if (attempt.broken)
        record("Прервано" + task + " · " + station.name + (job.Local() ? "" : " > " + Label(attempt.hop.to)) +
                   " · " + attempt.reason,
               EventType::Warning);
    else if (delivered)
        record((job.Local() ? "Результат готов" : "Файл доставлен, SHA-256 проверен") + task,
               EventType::Success);
    else if (job.Local())
        record("Результат подготовлен" + task);
    else if (job.kind == Kind::Ack && attempt.hop.to == job.destination)
        record("Получено подтверждение" + task, EventType::Success);
    else
        record("CRC-32C проверена" + task + " · " + Label(attempt.hop.to));
}

void Simulator::Observe()
{
    const auto& graph = net.Current();
    if (observedVersion == graph.GetVersion()) return;
    observedVersion = graph.GetVersion();
    // A topology edit may move a slot. Never compare two different arcs or stations.
    auto changed = [](auto& cache, std::size_t index, Id id, bool active)
    {
        if (index == cache.GetLength())
        {
            cache.Append(Availability{id, active});
            return false;
        }
        auto& old = cache.Get(index);
        bool diff = old.id == id && old.active != active;
        old = {id, active};
        return diff;
    };
    std::size_t slot = 0, changes = 0;
    for (std::size_t i = 0; i < graph.GetVertexCount(); ++i)
    {
        auto id = graph.GetVertexKey(i);
        bool online = graph.IsVertexActive(id);
        if (changed(terminals, i, id, online))
            Log(Label(id) + (online ? " · снова в сети" : " · вне сети"),
                online ? EventType::Success : EventType::Warning, id);
        for (std::size_t j = 0; j < graph.GetOutgoingCount(i); ++j)
        {
            auto arc = graph.GetOutgoing(i, j);
            bool up = graph.Available(arc);
            if (!changed(links, slot++, arc.id, up) || ++changes > 6) continue;
            Log((up ? "Канал открыт · " : "Канал закрыт · ") + Label(id) + " > " +
                    Label(graph.GetVertexKey(arc.to)),
                up ? EventType::Success : EventType::Warning, id, graph.GetVertexKey(arc.to));
        }
    }
    if (changes > 6) Log("Ещё изменений связи · " + std::to_string(changes - 6));
}
} // namespace solar
