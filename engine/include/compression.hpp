#pragma once

#include <cstddef>
#include <cstdint>
#include <ostream>
#include <stdexcept>
#include <vector>

namespace searchx::codec {

/**
 * Variable-Byte (VarByte / unsigned LEB128) integer encoding.
 *
 * Stores 7 payload bits per byte with the MSB (0x80) as the continuation bit:
 *   - Values 0..127         -> 1 byte  (vs 4 or 8 bytes raw!)
 *   - Values 128..16,383    -> 2 bytes
 *   - Values up to 2^64-1   -> at most 10 bytes
 *
 * Combined with delta encoding of sorted doc_ids and sorted token positions,
 * posting lists shrink dramatically while staying fast to decode linearly.
 */
inline void write_varint(std::ostream& out, std::uint64_t value) {
    unsigned char buf[10];
    std::size_t n = 0;
    while (value >= 0x80u) {
        buf[n++] = static_cast<unsigned char>((value & 0x7Fu) | 0x80u);
        value >>= 7;
    }
    buf[n++] = static_cast<unsigned char>(value);
    out.write(reinterpret_cast<const char*>(buf), static_cast<std::streamsize>(n));
}

inline std::uint64_t read_varint(const char* data, std::size_t size, std::size_t& pos) {
    std::uint64_t result = 0;
    unsigned shift = 0;
    for (int i = 0; i < 10; ++i) {
        if (pos >= size) {
            throw std::runtime_error("Truncated varint in compressed SRHX index.");
        }
        const auto byte = static_cast<std::uint8_t>(data[pos++]);
        if (i == 9 && (byte & 0xFEu) != 0) {
            throw std::runtime_error("Varint overflow in compressed SRHX index.");
        }
        result |= static_cast<std::uint64_t>(byte & 0x7Fu) << shift;
        if ((byte & 0x80u) == 0) {
            return result;
        }
        shift += 7;
    }
    throw std::runtime_error("Invalid varint encoding in compressed SRHX index.");
}

/** Delta + VarByte writes a sorted sequence of uint32_t token positions. */
inline void write_delta_positions(std::ostream& out, const std::vector<std::uint32_t>& positions) {
    write_varint(out, positions.size());
    std::uint32_t prev = 0;
    for (std::uint32_t p : positions) {
        const std::uint32_t gap = (p >= prev) ? (p - prev) : 0;
        write_varint(out, gap);
        prev = p;
    }
}

inline std::vector<std::uint32_t> read_delta_positions(const char* data,
                                                       std::size_t size,
                                                       std::size_t& pos) {
    const std::uint64_t count = read_varint(data, size, pos);
    if (count > 10'000'000ULL) {
        throw std::runtime_error("Corrupt SRHX index: position count exceeds safety cap.");
    }
    std::vector<std::uint32_t> out;
    out.reserve(static_cast<std::size_t>(count));
    std::uint32_t acc = 0;
    for (std::uint64_t i = 0; i < count; ++i) {
        acc += static_cast<std::uint32_t>(read_varint(data, size, pos));
        out.push_back(acc);
    }
    return out;
}

} // namespace searchx::codec
