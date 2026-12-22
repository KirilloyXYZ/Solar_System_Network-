#include "Protocol.hpp"
#include "Science.hpp"
#include <CommonCrypto/CommonDigest.h>
#include <iomanip>
#include <sstream>
namespace solar
{
std::uint32_t Crc32c(std::string_view bytes)
{
    std::uint32_t crc = ~0u;
    for (unsigned char c : bytes)
    {
        crc ^= c;
        for (int i = 0; i < 8; ++i)
            crc = (crc >> 1) ^ ((crc & 1) ? 0x82f63b78u : 0);
    }
    return ~crc;
}

std::string Sha256(std::string_view bytes)
{
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    if (bytes.size() > UINT32_MAX) throw std::length_error("Слишком большой файл");
    CC_SHA256(bytes.data(), CC_LONG(bytes.size()), digest);
    std::ostringstream out;
    for (auto x : digest)
        out << std::hex << std::setfill('0') << std::setw(2) << int(x);
    return out.str();
}

Result& Protocol::Lookup(Id id)
{
    for (auto& request : results)
        if (request.request.id == id) return request;
    throw std::out_of_range("Нет задания");
}

const Result& Protocol::Lookup(Id id) const
{
    for (auto& request : results)
        if (request.request.id == id) return request;
    throw std::out_of_range("Нет задания");
}

Job Protocol::Message(Kind kind, const Request& request, Address to, double now, Id version) const
{
    Job job;
    job.kind = kind;
    job.request = request;
    job.destination = to;
    job.since = now;
    job.wake = now;
    job.version = version;
    if (kind == Kind::Ack || kind == Kind::Missing) job.request.deadline = INFINITY;
    return job;
}

Id Protocol::Submit(Network& network, Request request, double now, bool local)
{
    auto& client = network.MutableStation(request.client);
    auto& worker = network.MutableStation(request.worker);
    if (!worker.settings.science && request.science != Kind::Fetch) throw std::invalid_argument("Нет прибора");
    if ((request.science != Kind::Telemetry && request.science != Kind::Camera &&
         request.science != Kind::Fetch) ||
        !std::isfinite(request.expires) || std::isnan(request.deadline) || request.target < 0 ||
        request.target >= network.Environment().Count() || request.expires <= now)
        throw std::invalid_argument("Проверьте параметры задания");
    request.id = nextTask;
    request.created = now;
    bool remote = !local && client.id != worker.id;
    auto job = Message(remote ? Kind::Command : request.science, request, request.worker, now);
    if (remote && client.Free() < job.Size()) throw std::runtime_error("Нет памяти для команды");
    (local ? worker : client).queue.Append(job);
    try
    {
        results.Append({request});
    }
    catch (...)
    {
        auto& q = (local ? worker : client).queue;
        q.RemoveAt(q.GetLength() - 1);
        throw;
    }
    ++nextTask;
    return request.id;
}

Id Protocol::Import(Station& station, std::string name, std::string bytes, Id task)
{
    if (station.Free() < bytes.size()) throw std::runtime_error("Недостаточно памяти для файла");
    File file{nextFile, std::move(name), std::move(bytes), {}, task};
    file.hash = Sha256(file.bytes);
    station.files.Append(std::move(file));
    return nextFile++;
}

static std::size_t Blocks(std::size_t size)
{
    return size / BlockSize + (size % BlockSize != 0);
}

void Protocol::Manifest(Station& station, Outbox& box, double now)
{
    if (box.confirmed) return;
    for (const auto& queued : station.queue)
        if (queued.kind == Kind::Manifest && queued.request.id == box.request.id &&
            queued.version == box.version)
            return;
    auto file = station.Find(box.version);
    if (!file) return;
    Job job = Message(Kind::Manifest, box.request, box.request.client, now, file->id);
    job.bytes = std::to_string(file->bytes.size()) + " " + std::to_string(Blocks(file->bytes.size())) + " " +
                std::to_string(BlockSize) + " " + file->hash + " " + file->name;
    if (station.Free() < job.Size())
    {
        box.retry = now + 60;
        station.decision = "Недостаточно памяти для описания файла";
        return;
    }
    station.queue.Append(job);
    box.retry = INFINITY; // Start the timer only when transmission begins.
}

void Protocol::OnStarted(Station& sender, const Job& job, double now)
{
    if (job.repeated) ++metrics.retries;
    if (job.kind != Kind::Manifest || sender.id != job.request.worker) return;
    for (auto& box : sender.sent)
        if (box.request.id == job.request.id && box.version == job.version)
        {
            if (box.manifestSent) ++metrics.retries;
            box.manifestSent = true;
            box.retry = now + timeout;
            return;
        }
}

void Protocol::Fill(Station& station, Outbox& box, double now)
{
    auto file = station.Find(box.version);
    if (!file || box.confirmed || !box.manifestSent) return;
    constexpr std::size_t blockBatch = 8;
    while (box.cursor < box.pending.GetLength())
    {
        auto index = box.pending.Get(box.cursor);
        Job job = Message(Kind::Block, box.request, box.request.client, now, file->id);
        job.index = index;
        job.repeated = box.repairing;
        bool queued = false;
        for (const auto& existing : station.queue)
            if (existing.kind == Kind::Block && existing.request.id == job.request.id &&
                existing.version == job.version && existing.index == index)
            {
                queued = true;
                break;
            }
        if (queued)
        {
            ++box.cursor;
            continue;
        }
        job.bytes = file->bytes.substr(index * BlockSize, BlockSize);
        if (station.Free() < job.Size())
        {
            station.decision = "Недостаточно памяти для блока";
            break;
        }
        station.queue.Append(job);
        ++box.cursor;
        if (box.cursor % blockBatch == 0) break;
    }
}

void Protocol::Execute(Network& network, Station& station, const Request& request, double now)
{
    auto& result = Lookup(request.id);
    if (std::isfinite(result.executed)) return;
    auto fileCount = station.files.GetLength();
    auto queued = station.queue.GetLength();
    try
    {
        Id version = request.file;
        auto name = std::to_string(request.id);
        if (request.science == Kind::Camera)
            version = Import(station, "image-" + name + ".ppm",
                             Camera(network.Environment(), station.site, request.target, now), request.id);
        if (request.science == Kind::Telemetry)
            version =
                Import(station, "telemetry-" + name + ".csv", Telemetry(network, station, now), request.id);
        auto file = station.Find(version);
        if (!file) throw std::invalid_argument("Файл отсутствует у исполнителя");
        if (station.id == request.client)
        {
            result.delivered = now;
            result.bytes = file->bytes.size();
        }
        else
        {
            Outbox box;
            box.request = request;
            box.version = version;
            for (std::size_t i = 0; i < Blocks(file->bytes.size()); ++i)
                box.pending.Append(i);
            Manifest(station, box, now);
            station.sent.Append(std::move(box));
        }
        result.executed = now;
    }
    catch (...)
    {
        while (station.queue.GetLength() > queued)
            station.queue.RemoveAt(station.queue.GetLength() - 1);
        if (station.files.GetLength() > fileCount) station.files.RemoveAt(fileCount);
        throw;
    }
}

void Protocol::Complete(Station& station, Assembly& assembly, double now)
{
    if (assembly.done || assembly.count == assembly.received.GetLength())
    {
        if (!assembly.done && Sha256(assembly.bytes) != assembly.hash)
        {
            assembly.count = 0;
            for (auto& bit : assembly.received)
                bit = false;
        }
        else
        {
            if (!assembly.done)
            {
                auto& result = Lookup(assembly.request.id);
                if (!station.Find(assembly.version))
                    station.files.Append(
                        {assembly.version, assembly.name, assembly.bytes, assembly.hash, assembly.request.id});
                result.delivered = now;
                result.bytes = assembly.bytes.size();
                std::string().swap(assembly.bytes);
                assembly.done = true;
            }
            auto ack = Message(Kind::Ack, assembly.request, assembly.request.worker, now, assembly.version);
            if (station.Free() >= ack.Size()) station.queue.Append(ack);
            return;
        }
    }
    auto missing = Message(Kind::Missing, assembly.request, assembly.request.worker, now, assembly.version);
    for (std::size_t i = 0; i < assembly.received.GetLength(); ++i)
        if (!assembly.received.Get(i)) missing.bytes += std::to_string(i) + " ";
    if (station.Free() >= missing.Size()) station.queue.Append(missing);
}

void Protocol::Receive(Station& station, Job job, double now)
{
    const auto& request = job.request;
    // At expiry we can still accept a final block or confirmation.
    if (now > request.expires || (now == request.expires && job.kind != Kind::Block && job.kind != Kind::Ack))
        return;
    if (station.id != job.destination)
    {
        job.since = job.wake = now;
        if (station.settings.relay && station.Free() >= job.Size()) station.queue.Append(job);
        return;
    }
    switch (job.kind)
    {
        case Kind::Command:
            ReceiveCommand(station, request, now);
            break;
        case Kind::Ack:
        case Kind::Missing:
            ReceiveFeedback(station, job, now);
            break;
        case Kind::Manifest:
        case Kind::Block:
            ReceiveData(station, job, now);
            break;
        default:
            throw std::invalid_argument("Ожидался сетевой кадр");
    }
}

void Protocol::ReceiveCommand(Station& station, const Request& request, double now)
{
    for (auto id : station.commands)
        if (id.id == request.id)
        {
            for (auto& box : station.sent)
                if (box.request.id == id.id) Manifest(station, box, now);
            return;
        }
    station.commands.Append({request.id, request.expires});
    try
    {
        station.queue.Append(Message(request.science, request, station.id, now));
    }
    catch (...)
    {
        station.commands.RemoveAt(station.commands.GetLength() - 1);
        throw;
    }
}

void Protocol::ReceiveFeedback(Station& station, const Job& job, double now)
{
    const auto& request = job.request;
    for (auto& box : station.sent)
        if (box.request.id == request.id && box.version == job.version && !box.confirmed)
        {
            if (job.kind == Kind::Ack)
            {
                box.confirmed = true;
                for (auto i = station.queue.GetLength(); i > 0; --i)
                {
                    const auto& queued = station.queue.Get(i - 1);
                    if (queued.request.id == request.id && queued.version == job.version &&
                        (queued.kind == Kind::Manifest || queued.kind == Kind::Block))
                        station.queue.RemoveAt(i - 1);
                }
                return;
            }
            std::istringstream ids(job.bytes);
            std::size_t i;
            const auto* file = station.Find(job.version);
            if (!file) return;
            ArraySequence<std::size_t> missing;
            auto count = Blocks(file->bytes.size());
            while (ids >> i)
                if (i < count) missing.Append(i);
            if (!ids.eof() || !missing.GetLength()) return;
            std::sort(missing.begin(), missing.end());
            auto length = std::size_t(std::unique(missing.begin(), missing.end()) - missing.begin());
            while (missing.GetLength() > length)
                missing.RemoveAt(missing.GetLength() - 1);
            box.repairing = true;
            box.pending = std::move(missing);
            box.cursor = 0;
            Fill(station, box, now);
            if (std::isfinite(box.retry)) box.retry = now + timeout;
        }
}

void Protocol::ReceiveData(Station& station, const Job& job, double now)
{
    const auto& request = job.request;
    for (auto& assembly : station.inbox)
        if (assembly.version == job.version && assembly.request.id == request.id)
        {
            if (job.kind == Kind::Manifest)
            {
                Complete(station, assembly, now);
                return;
            }
            if (job.kind != Kind::Block || assembly.done || job.index >= assembly.received.GetLength() ||
                assembly.received.Get(job.index))
                return;
            auto begin = job.index * BlockSize;
            if (job.bytes.size() != std::min(BlockSize, assembly.bytes.size() - begin)) return;
            assembly.bytes.replace(begin, job.bytes.size(), job.bytes);
            assembly.received.Get(job.index) = true;
            if (++assembly.count == assembly.received.GetLength()) Complete(station, assembly, now);
            return;
        }
    if (job.kind != Kind::Manifest) return;
    std::istringstream in(job.bytes);
    std::size_t size, count, block;
    Assembly assembly;
    if (!(in >> size >> count >> block >> assembly.hash) || count != Blocks(size) || block != BlockSize) return;
    const auto header = FrameHeaderSize + FrameChecksumSize +
                        sizeof(std::uint32_t) * (job.visited.GetLength() ? job.visited.GetLength() - 1 : 0);
    if (size > station.Free() || header > station.Free() - size)
    {
        station.decision = "Недостаточно памяти для сборки файла и заголовка";
        return;
    }
    if (in.get() != ' ') return;
    assembly.name.assign(job.bytes, std::size_t(in.tellg()), std::string::npos);
    assembly.request = request;
    assembly.version = job.version;
    assembly.bytes.resize(size);
    for (std::size_t i = 0; i < count; ++i)
        assembly.received.Append(false);
    station.inbox.Append(std::move(assembly));
    if (!count) Complete(station, station.inbox.Get(station.inbox.GetLength() - 1), now);
}

void Protocol::Maintain(Network& network, double now)
{
    for (auto& result : results)
        if (result.request.expires <= now && !std::isfinite(result.delivered)) result.expired = true;
    for (auto& station : network.stations)
    {
        for (std::size_t i = station.queue.GetLength(); i > 0; --i)
            if (station.queue.Get(i - 1).request.expires <= now) station.queue.RemoveAt(i - 1);
        for (std::size_t i = station.inbox.GetLength(); i > 0; --i)
            if (station.inbox.Get(i - 1).request.expires <= now) station.inbox.RemoveAt(i - 1);
        for (auto i = station.commands.GetLength(); i > 0; --i)
            if (station.commands.Get(i - 1).expires <= now) station.commands.RemoveAt(i - 1);
        for (auto i = station.sent.GetLength(); i > 0; --i)
        {
            auto& box = station.sent.Get(i - 1);
            if (box.confirmed || box.request.expires <= now)
            {
                station.sent.RemoveAt(i - 1);
                continue;
            }
            Fill(station, box, now);
            if (box.retry <= now) Manifest(station, box, now);
        }
    }
}

double Protocol::Next(const Network& network, double now) const
{
    double next = INFINITY;
    for (auto& request : results)
        if (request.request.expires > now) next = std::min(next, request.request.expires);
    for (auto& station : network.stations)
    {
        for (auto& job : station.queue)
            if (job.wake > now) next = std::min(next, job.wake);
        for (auto& b : station.sent)
            if (!b.confirmed && b.retry > now && b.retry < b.request.expires) next = std::min(next, b.retry);
    }
    return next;
}
} // namespace solar
