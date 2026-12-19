#pragma once
// Four values processed together, using the vector extensions of GCC and Clang.
// They compile to SSE on x86 and NEON on ARM. Each lane follows the same IEEE
// rules as a single float, so results match scalar code exactly.
#include <cmath>
#include <cstdint>
#if defined(__SSE2__)
#include <emmintrin.h>
#elif defined(__aarch64__)
#include <arm_neon.h>
#endif

using float4 = float __attribute__((vector_size(16)));
using int4 = int32_t __attribute__((vector_size(16)));

// A comparison such as a < b gives an int4 mask: -1 where true, 0 where false

inline float4 splat(float v) { return float4{v, v, v, v}; }

inline float4 select(int4 mask, float4 yes, float4 no) {
  return reinterpret_cast<float4>((mask & reinterpret_cast<int4>(yes)) |
                                  (~mask & reinterpret_cast<int4>(no)));
}

// min4 and max4 pick the same operand as std::min and std::max
inline float4 min4(float4 a, float4 b) { return select(b < a, b, a); }
inline float4 max4(float4 a, float4 b) { return select(a < b, b, a); }

inline bool any(int4 mask) {
  return (mask[0] | mask[1] | mask[2] | mask[3]) != 0;
}

inline float4 sqrt4(float4 v) {
#if defined(__SSE2__)
  return reinterpret_cast<float4>(_mm_sqrt_ps(reinterpret_cast<__m128>(v)));
#elif defined(__aarch64__)
  return reinterpret_cast<float4>(
      vsqrtq_f32(reinterpret_cast<float32x4_t>(v)));
#else
  return float4{std::sqrt(v[0]), std::sqrt(v[1]), std::sqrt(v[2]),
                std::sqrt(v[3])};
#endif
}

// Truncates towards zero, like static_cast<int>
inline int4 to_int4(float4 v) { return __builtin_convertvector(v, int4); }
inline float4 to_float4(int4 v) { return __builtin_convertvector(v, float4); }

// Four 3D vectors, one per lane
struct Vec3x4 {
  float4 x, y, z;

  float4 dot(const Vec3x4 &o) const { return x * o.x + y * o.y + z * o.z; }

  // Lanes of length zero stay zero
  Vec3x4 normalize() const {
    const float4 length = sqrt4(x * x + y * y + z * z);
    const float4 inverse = select(length == 0.0f, splat(0), 1.0f / length);
    return {x * inverse, y * inverse, z * inverse};
  }
};
