#pragma once
#include "../physics/World.hpp"
#include <cstdint>
#include <optional>
namespace solar
{
using Id = std::uint64_t;
using Address = int;
struct Interval
{
    double begin = 0, end = 0;
};
inline constexpr double FrameProcessingTime = .1;
struct Hop
{
    Address from = 0, to = 0;
    Id arc = 0;
    int mode = 0;
    Interval tx, rx, window;
    double ready = 0, ber = 0;
    std::size_t frameBytes = 0;
    double chargeAfterReception = 0;
};
struct Plan
{
    ArraySequence<Hop> hops;
    double seconds = 0, probability = 0, score = 0;
    std::string rejection;
};

enum class PlanningStatus
{
    Found,
    NoRoute,
    ResourceLimit,
    DeadlineExceeded,
    SearchLimitReached
};
struct Choice
{
    ArraySequence<Plan> alternatives;
    int selected = -1;
    PlanningStatus status = PlanningStatus::NoRoute;
    bool truncated = false;
    std::string reason;
};
enum class Kind : std::uint8_t
{
    Camera = 0,
    Telemetry = 1,
    Fetch = 2,
    Command = 3,
    Manifest = 4,
    Block = 5,
    Ack = 6,
    Missing = 7
};
inline const char* KindName(Kind k)
{
    static const char* names[] = {"Снимок",   "Телеметрия", "Чтение",        "Команда",
                                  "Описание", "Блок",       "Подтверждение", "Запрос блоков"};
    return names[int(k)];
}
struct Request
{
    Id id = 0, file = 0;
    Kind science = Kind::Telemetry;
    Address client = 0, worker = 0;
    int target = 3, priority = 0;
    double created = 0, deadline = INFINITY, expires = 0;
};
inline constexpr std::size_t FrameHeaderSize = 4 + 2 + 5 * 4 + 4 * 8 + 3 * 8 + 4 + 8;
inline constexpr std::size_t FrameChecksumSize = sizeof(std::uint32_t);
struct Job
{
    Kind kind = Kind::Command;
    Request request;
    Address destination = 0;
    Id version = 0;
    std::size_t index = 0;
    std::string bytes;
    ArraySequence<Address> visited;
    double since = 0, wake = 0;
    bool repeated = false;
    Address failedNext = 0; // Local retry context, never serialized.
    std::size_t Size() const
    {
        return FrameHeaderSize + 4 * visited.GetLength() + bytes.size() + FrameChecksumSize;
    }
    bool Local() const { return kind == Kind::Camera || kind == Kind::Telemetry || kind == Kind::Fetch; }
};
struct File
{
    Id id = 0;
    std::string name, bytes, hash;
    Id task = 0;
};
struct Outbox
{
    Request request;
    Id version = 0;
    double retry = INFINITY;
    bool manifestSent = false;
    bool repairing = false;
    bool confirmed = false;
    ArraySequence<std::size_t> pending;
    std::size_t cursor = 0;
};
struct Assembly
{
    Request request;
    Id version = 0;
    std::string name, hash, bytes;
    ArraySequence<bool> received;
    std::size_t count = 0, accepted = 0;
    bool done = false;
};
struct StationSettings
{
    bool enabled = true, relay = true, science = true;
    ArraySequence<bool> bands;
    bool Supports(int id) const { return id >= 0 && std::size_t(id) < bands.GetLength() && bands.Get(id); }
    double gain = 72, noiseK = 40, peak = 160, independent = 12, area = 1, efficiency = .24;
    double base = 5, capacity = 1e6;
    std::size_t memory = 64 * 1024 * 1024;
    double every = 0, threshold = 0;
    bool observe = false;
    Address reportTo = 0;
    int watch = 3;
};
struct StationState
{
    double charge = 1e6, next = INFINITY;
    bool low = false, visible = false;
};
struct Station
{
    StationSettings settings;
    StationState state;
    Address id = 0;
    std::string name;
    Site site;
    ArraySequence<Job> queue;
    ArraySequence<File> files;
    ArraySequence<Outbox> sent;
    ArraySequence<Assembly> inbox;
    struct CommandRecord
    {
        Id id;
        double expires;
    };
    ArraySequence<CommandRecord> commands;
    Choice last;
    std::string decision;

  private:
    // A local action may reserve zero bytes but still occupies the executor.
    std::optional<std::size_t> reservation;

  public:
    bool Busy() const { return reservation.has_value(); }
    void Reserve(std::size_t bytes)
    {
        if (Busy() || bytes > Free()) throw std::logic_error("Невозможно зарезервировать память");
        reservation = bytes;
    }
    void Release() { reservation.reset(); }
    std::size_t Used() const;
    std::size_t Free() const { return settings.memory - std::min(settings.memory, Used()); }
    const File* Find(Id version) const;
};
} // namespace solar
