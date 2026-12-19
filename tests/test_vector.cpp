#include "helpers.hpp"

TEST_CASE("vector3 arithmetic") {
  const vector3 a(1, 2, 3), b(4, -5, 6);
  CHECK_VEC3(a + b, 5, -3, 9);
  CHECK_VEC3(a - b, -3, 7, -3);
  CHECK_VEC3(a * 2.0f, 2, 4, 6);
  CHECK_NEAR(a.dot(b), 12);
}

TEST_CASE("vector3 cross product") {
  const vector3 x(1, 0, 0), y(0, 1, 0);
  CHECK_VEC3(x.cross(y), 0, 0, 1);
  CHECK_VEC3(y.cross(x), 0, 0, -1);
  CHECK_VEC3(vector3(1, 2, 3).cross(vector3(4, 5, 6)), -3, 6, -3);
}

TEST_CASE("vector3 length, normalize and lerp") {
  CHECK_NEAR(vector3(2, 3, 6).magnitude(), 7);
  CHECK_VEC3(vector3(0, 3, 4).normalize(), 0, 0.6f, 0.8f);
  CHECK_VEC3(vector3(0, 0, 0).normalize(), 0, 0, 0);

  const vector3 a(0, 10, -2), b(4, 20, 2);
  CHECK_VEC3(a.lerp(b, 0.0f), 0, 10, -2);
  CHECK_VEC3(a.lerp(b, 0.25f), 1, 12.5f, -1);
  CHECK_VEC3(a.lerp(b, 1.0f), 4, 20, 2);
}

TEST_CASE("vector2 operations") {
  const vector2 a(3, 4), b(-1, 2);
  CHECK_VEC2(a + b, 2, 6);
  CHECK_VEC2(a - b, 4, 2);
  CHECK_VEC2(a * 0.5f, 1.5f, 2);
  CHECK_NEAR(a.dot(b), 5);
  CHECK_NEAR(a.magnitude(), 5);
  CHECK_VEC2(a.normalize(), 0.6f, 0.8f);
  CHECK_VEC2(vector2(0, 0).normalize(), 0, 0);
  CHECK_VEC2(a.lerp(b, 0.5f), 1, 3);
  CHECK_VEC2(a.orthogonal(), 4, -3);
}

TEST_CASE("vector2 point in triangle") {
  const vector2 a(0, 0), b(0, 4), c(4, 0);
  vector3 weights;

  CHECK(vector2(1, 1).insideTriangle(a, b, c, weights));
  CHECK_VEC3(weights, 0.5f, 0.25f, 0.25f);
  CHECK_FALSE(vector2(5, 5).insideTriangle(a, b, c, weights));
}
