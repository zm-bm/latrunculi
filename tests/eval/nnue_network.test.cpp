#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

#include "eval/network.hpp"

namespace {

// Offsets in the pinned file's legacy HalfKP layout.
constexpr std::size_t description_size = 177;
constexpr std::size_t transformer_header = 12 + description_size;
constexpr std::size_t transformer_bias = transformer_header + 4;
constexpr std::size_t network_header =
    transformer_bias + 2 * eval::accumulator_size * (1 + eval::feature_count);
constexpr std::size_t first_layer_bias = network_header + 4;

void write_u32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (int i = 0; i < 4; ++i)
        bytes[offset + i] = static_cast<std::uint8_t>(value >> (8 * i));
}

void expect_decode_error(std::span<const std::uint8_t> bytes, const char* message) {
    try {
        (void)eval::decode(bytes);
        FAIL() << "Decoder accepted invalid data";
    } catch (const std::invalid_argument& error) {
        EXPECT_STREQ(error.what(), message);
    }
}

} // namespace

TEST(HalfKpNetworkTest, RejectsIncompatibleHeadersAndIncorrectFileLengths) {
    const auto embedded = eval::embedded_network_bytes();
    std::vector<std::uint8_t> bytes(embedded.begin(), embedded.end());
    for (std::size_t offset :
         {std::size_t{0}, std::size_t{4}, transformer_header, network_header}) {
        SCOPED_TRACE(offset);
        bytes[offset] ^= 1;
        expect_decode_error(bytes, "incompatible HalfKP architecture");
        bytes[offset] ^= 1;
    }
    bytes.pop_back();
    expect_decode_error(bytes, "invalid HalfKP network length");
    bytes.push_back(0);
    bytes.push_back(0);
    expect_decode_error(bytes, "invalid HalfKP network length");
}

TEST(HalfKpNetworkTest, BoundsDescriptionReadsAndRequiresCompleteConsumption) {
    const auto embedded = eval::embedded_network_bytes();
    std::vector<std::uint8_t> bytes(embedded.begin(), embedded.end());
    write_u32(bytes, 8, std::numeric_limits<std::uint32_t>::max());
    expect_decode_error(bytes, "truncated HalfKP description");
    write_u32(bytes, 8, static_cast<std::uint32_t>(bytes.size() - 12));
    expect_decode_error(bytes, "truncated HalfKP network");

    // Shorten only the description, leaving a valid layout and one trailing byte.
    bytes.erase(bytes.begin() + 12);
    bytes.push_back(0);
    write_u32(bytes, 8, description_size - 1);
    expect_decode_error(bytes, "unexpected trailing HalfKP network data");
}

TEST(HalfKpNetworkTest, RejectsUnsafeAccumulatorAndAffineArithmetic) {
    const auto embedded = eval::embedded_network_bytes();
    std::vector<std::uint8_t> bytes(embedded.begin(), embedded.end());
    bytes[transformer_bias] = 0xff;
    bytes[transformer_bias + 1] = 0x7f;
    expect_decode_error(bytes, "unsafe HalfKP accumulator arithmetic");

    bytes.assign(embedded.begin(), embedded.end());
    write_u32(bytes, first_layer_bias, std::numeric_limits<std::int32_t>::max());
    expect_decode_error(bytes, "unsafe HalfKP affine arithmetic");
}

TEST(HalfKpNetworkTest, EmbeddedNetworkMatchesEveryDecodedWeight) {
    const auto decoded = eval::decode(eval::embedded_network_bytes());
    const auto& loaded = eval::network();
    EXPECT_EQ(loaded.weights.size(), eval::feature_count * eval::accumulator_size);
    EXPECT_EQ(decoded.bias, loaded.bias);
    EXPECT_EQ(decoded.weights, loaded.weights);
    EXPECT_EQ(decoded.first.bias, loaded.first.bias);
    EXPECT_EQ(decoded.first.weights, loaded.first.weights);
    EXPECT_EQ(decoded.second.bias, loaded.second.bias);
    EXPECT_EQ(decoded.second.weights, loaded.second.weights);
    EXPECT_EQ(decoded.output.bias, loaded.output.bias);
    EXPECT_EQ(decoded.output.weights, loaded.output.weights);
}
