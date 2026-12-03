#include "eval/network.hpp"

#define INCBIN_SILENCE_BITCODE_WARNING
#include "incbin.h"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <limits>
#include <stdexcept>

INCBIN(EmbeddedNetwork, LATRUNCULI_NNUE_FILE);

namespace eval {
namespace {
constexpr std::size_t file_size = 21'022'697;
constexpr std::uint32_t format_version = 0x7af32f16;
constexpr std::uint32_t architecture_hash = 0x3e5aa6ee;
constexpr std::uint32_t transformer_hash = 0x5d69d7b8;
constexpr std::uint32_t network_hash = 0x63337156;

class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> bytes)
        : bytes(bytes) {}

    std::uint32_t read(int size) {
        if (offset + size > bytes.size())
            throw std::invalid_argument("truncated HalfKP network");
        std::uint32_t value = 0;
        for (int i = 0; i < size; ++i)
            value |= std::uint32_t(bytes[offset++]) << (8 * i);
        return value;
    }

    void expect(std::uint32_t value) {
        if (read(4) != value)
            throw std::invalid_argument("incompatible HalfKP architecture");
    }

    void skip(std::size_t size) {
        if (offset + size > bytes.size())
            throw std::invalid_argument("truncated HalfKP description");
        offset += size;
    }

    bool exhausted() const noexcept { return offset == bytes.size(); }

private:
    std::span<const std::uint8_t> bytes;
    std::size_t offset = 0;
};

template <int In, int Out>
void read_layer(Reader& reader, Layer<In, Out>& layer) {
    for (auto& bias : layer.bias)
        bias = std::bit_cast<std::int32_t>(reader.read(4));
    for (auto& weight : layer.weights)
        weight = std::bit_cast<std::int8_t>(std::uint8_t(reader.read(1)));

    for (int i = 0; i < Out; ++i) {
        std::int64_t bound = std::abs(std::int64_t(layer.bias[i]));
        for (int j = 0; j < In; ++j)
            bound += activation_max * std::abs(int(layer.weights[i * In + j]));
        if (bound > std::numeric_limits<std::int32_t>::max())
            throw std::invalid_argument("unsafe HalfKP affine arithmetic");
    }
}
} // namespace

Network decode(std::span<const std::uint8_t> bytes) {
    if (bytes.size() != file_size)
        throw std::invalid_argument("invalid HalfKP network length");

    Reader reader(bytes);
    reader.expect(format_version);
    reader.expect(architecture_hash);
    reader.skip(reader.read(4));

    reader.expect(transformer_hash);
    Network result;
    for (auto& bias : result.bias)
        bias = std::bit_cast<std::int16_t>(std::uint16_t(reader.read(2)));
    result.weights.resize(feature_count * accumulator_size);
    for (auto& weight : result.weights)
        weight = std::bit_cast<std::int16_t>(std::uint16_t(reader.read(2)));

    int max_bias = 0;
    int max_weight = 0;
    for (auto bias : result.bias)
        max_bias = std::max(max_bias, std::abs(int(bias)));
    for (auto weight : result.weights)
        max_weight = std::max(max_weight, std::abs(int(weight)));
    if (max_bias + 30 * max_weight > std::numeric_limits<std::int16_t>::max())
        throw std::invalid_argument("unsafe HalfKP accumulator arithmetic");

    reader.expect(network_hash);
    read_layer(reader, result.first);
    read_layer(reader, result.second);
    read_layer(reader, result.output);

    if (!reader.exhausted())
        throw std::invalid_argument("unexpected trailing HalfKP network data");
    return result;
}

std::span<const std::uint8_t> embedded_network_bytes() noexcept {
    return {gEmbeddedNetworkData, gEmbeddedNetworkSize};
}

namespace {
const Network loaded_network = decode(embedded_network_bytes());
} // namespace

const Network& network() {
    return loaded_network;
}

} // namespace eval
