#pragma once
#include "math.hpp"
#include "third_party/doctest.h"

// Absolute tolerance, so that values near zero compare sensibly
inline bool near(float a, float b, float tolerance = 1e-4f) {
  return std::fabs(a - b) <= tolerance;
}

#define CHECK_NEAR(a, b) CHECK(near((a), (b)))

#define CHECK_VEC2(v, ex, ey)                                                  \
  do {                                                                         \
    const vector2 actual_ = (v);                                               \
    CHECK_NEAR(actual_.getX(), (ex));                                          \
    CHECK_NEAR(actual_.getY(), (ey));                                          \
  } while (false)

#define CHECK_VEC3(v, ex, ey, ez)                                              \
  do {                                                                         \
    const vector3 actual_ = (v);                                               \
    CHECK_NEAR(actual_.getX(), (ex));                                          \
    CHECK_NEAR(actual_.getY(), (ey));                                          \
    CHECK_NEAR(actual_.getZ(), (ez));                                          \
  } while (false)
