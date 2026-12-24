#include "Protocol.hpp"
#include <CommonCrypto/CommonDigest.h>
#include <cstring>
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

// SSN1 uses network byte order, signed 32-bit addresses and IEEE-754 binary64 times.
static_assert(std::numeric_limits<double>::is_iec559 && sizeof(double) == 8);
static void Put(std::string& out, std::uint64_t value, int width)
{
    for (int i = width - 1; i >= 0; --i)
        out.push_back(char(value >> (8 * i)));
}

std::string Encode(const Job& j)
{
    if (j.visited.GetLength() > UINT32_MAX) throw std::length_error("Route too long");
    std::string out = "SSN1";
    out.reserve(j.Size());
    auto& r = j.request;
    Put(out, unsigned(j.kind), 1);
    Put(out, unsigned(r.science), 1);
    for (int v : {j.destination, r.client, r.worker, r.target, r.priority})
        Put(out, std::uint32_t(v), 4);
    for (std::uint64_t v : {j.version, std::uint64_t(j.index), r.id, r.file})
        Put(out, v, 8);
    for (double t : {r.created, r.deadline, r.expires})
    {
        std::uint64_t bits;
        std::memcpy(&bits, &t, 8);
        Put(out, bits, 8);
    }
    Put(out, j.visited.GetLength(), 4);
    Put(out, j.bytes.size(), 8);
    for (auto a : j.visited)
        Put(out, a, 4);
    out += j.bytes;
    Put(out, Crc32c(out), FrameChecksumSize);
    return out;
}

std::optional<Job> Decode(std::string_view frame)
{
    if (frame.size() < FrameHeaderSize + FrameChecksumSize || frame.substr(0, 4) != "SSN1") return {};
    std::uint32_t checksum = 0;
    for (unsigned char byte : frame.substr(frame.size() - FrameChecksumSize))
        checksum = (checksum << 8) | byte;
    frame.remove_suffix(FrameChecksumSize);
    if (Crc32c(frame) != checksum) return {};
    frame.remove_prefix(4);
    auto take = [&](int width)
    {
        std::uint64_t value = 0;
        for (int i = 0; i < width; ++i)
            value = (value << 8) | static_cast<unsigned char>(frame[i]);
        frame.remove_prefix(width);
        return value;
    };
    Job j;
    auto& r = j.request;
    auto kind = take(1), science = take(1);
    if (kind < unsigned(Kind::Command) || kind > unsigned(Kind::Missing) || science > unsigned(Kind::Fetch))
        return {};
    j.kind = Kind(kind);
    r.science = Kind(science);
    for (int* field : {&j.destination, &r.client, &r.worker, &r.target, &r.priority})
        *field = static_cast<std::int32_t>(take(4));
    j.version = take(8);
    j.index = take(8);
    r.id = take(8);
    r.file = take(8);
    for (double* t : {&r.created, &r.deadline, &r.expires})
    {
        auto bits = take(8);
        std::memcpy(t, &bits, 8);
    }
    auto count = take(4), length = take(8);
    if (count > frame.size() / 4 || length != frame.size() - 4 * count || !std::isfinite(r.created) ||
        !std::isfinite(r.expires) || std::isnan(r.deadline))
        return {};
    for (std::size_t i = 0; i < count; ++i)
        j.visited.Append(int(take(4)));
    j.bytes.assign(frame);
    return j;
}
} // namespace solar
