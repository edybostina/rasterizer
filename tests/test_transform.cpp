#include "helpers.hpp"
#include "util.hpp"

TEST_CASE("identity transform leaves points alone") {
  const Transform t;
  CHECK_VEC3(t.to_world_point(vector3(1, -2, 3)), 1, -2, 3);
  CHECK_VEC3(t.to_local_point(vector3(1, -2, 3)), 1, -2, 3);
}

TEST_CASE("each rotation turns the axes the expected way") {
  const float quarter = pi / 2;
  // yaw turns forward (+z) towards -x
  CHECK_VEC3(Transform(quarter).to_world_point(vector3(0, 0, 1)), -1, 0, 0);
  // positive pitch tilts forward up
  CHECK_VEC3(Transform(0, quarter).to_world_point(vector3(0, 0, 1)), 0, 1, 0);
  // roll turns right (+x) towards up
  CHECK_VEC3(Transform(0, 0, quarter).to_world_point(vector3(1, 0, 0)), 0, 1, 0);
}

TEST_CASE("scale is applied before rotation and translation") {
  const Transform t(pi / 2, 0, 0, vector3(10, 0, 0), vector3(2, 3, 4));
  CHECK_VEC3(t.to_world_point(vector3(0, 0, 1)), 6, 0, 0);
}

TEST_CASE("to_world_point and to_local_point are inverses") {
  const Transform t(0.7f, -0.4f, 1.9f, vector3(3, -8, 5), vector3(2, 0.5f, 3));
  const vector3 points[] = {{0, 0, 0}, {1, 2, 3}, {-4, 0.25f, 9}, {7, -7, -7}};
  for (const vector3 &p : points) {
    CHECK_VEC3(t.to_local_point(t.to_world_point(p)), p.getX(), p.getY(),
               p.getZ());
    CHECK_VEC3(t.to_world_point(t.to_local_point(p)), p.getX(), p.getY(),
               p.getZ());
  }
}

TEST_CASE("rotate refreshes the cached axes") {
  Transform t;
  CHECK_VEC3(t.to_world_point(vector3(0, 0, 1)), 0, 0, 1);
  t.rotate(pi / 2, 0, 0);
  CHECK_VEC3(t.to_world_point(vector3(0, 0, 1)), -1, 0, 0);
}
