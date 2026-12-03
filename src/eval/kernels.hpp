#pragma once
#include <cstdint>

namespace eval::kernels {
void add_scalar(std::int16_t* destination, const std::int16_t* row);
// Null row pointers denote absent features.
void update_scalar(const std::int16_t* previous,
                   std::int16_t* destination,
                   const std::int16_t* removed_first,
                   const std::int16_t* removed_second,
                   const std::int16_t* added);
void transform_scalar(const std::int16_t* input, std::uint8_t* output);
void dense_scalar(const std::uint8_t* input,
                  const std::int8_t* weights,
                  const std::int32_t* bias,
                  std::int32_t* output,
                  int input_count,
                  int output_count);
void activate_scalar(const std::int32_t* input, std::uint8_t* output);

#if defined(__AVX2__)
void add_avx2(std::int16_t* destination, const std::int16_t* row);
void update_avx2(const std::int16_t* previous,
                 std::int16_t* destination,
                 const std::int16_t* removed_first,
                 const std::int16_t* removed_second,
                 const std::int16_t* added);
void transform_avx2(const std::int16_t* input, std::uint8_t* output);
void dense_avx2(const std::uint8_t* input,
                const std::int8_t* weights,
                const std::int32_t* bias,
                std::int32_t* output,
                int input_count,
                int output_count);
void activate_avx2(const std::int32_t* input, std::uint8_t* output);
#endif

} // namespace eval::kernels
