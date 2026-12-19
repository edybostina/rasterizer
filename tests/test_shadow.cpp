#include "helpers.hpp"
#include "shadow_map.hpp"

namespace {

// A flat square in the x/z plane, from -half to half at height y
Model square(float half, float y) {
  auto mesh = std::make_shared<Mesh>();
  const vector3 a(-half, 0, -half), b(half, 0, -half), c(half, 0, half),
      d(-half, 0, half);
  mesh->points = {a, b, c, a, c, d};
  mesh->normals.assign(6, vector3(0, 1, 0));
  mesh->texture_coords.assign(6, vector2());
  mesh->radius = half * 1.4143f;
  return Model(mesh, Transform(0, 0, 0, vector3(0, y, 0)),
               std::make_shared<Shader>());
}

const vector3 up(0, 1, 0);

} // namespace

TEST_CASE("a square casts a shadow on the ground below it") {
  const Scene scene({square(5, 0), square(1, 2)});
  ThreadPool pool(2);
  ShadowMap map(512);
  map.build(scene, up, pool);

  CHECK(map.visibility(vector3(0, 0, 0), up) == 0);
  CHECK(map.visibility(vector3(3, 0, 0), up) == 1); // beside it
  CHECK(map.visibility(vector3(0, 2, 0), up) == 1); // its own top
  CHECK(map.visibility(vector3(0, 3, 0), up) == 1); // above it
  CHECK(map.visibility(vector3(100, 0, 0), up) == 1); // off the map
}

TEST_CASE("shadows fall away from a low sun without self-shadowing") {
  const Scene scene({square(20, 0), square(1, 2)});
  ThreadPool pool(2);
  ShadowMap map(1024);
  map.build(scene, vector3(1, 1, 0), pool); // 45 degrees, from +x

  CHECK(map.visibility(vector3(-2, 0, 0), up) == 0);
  CHECK(map.visibility(vector3(0.5f, 0, 0), up) == 1);
  int shadowed_elsewhere = 0;
  for (int x = 2; x <= 10; ++x)
    for (int z = -10; z <= 10; ++z)
      shadowed_elsewhere +=
          map.visibility(vector3(static_cast<float>(x), 0,
                                 static_cast<float>(z)), up) < 1;
  CHECK(shadowed_elsewhere == 0);
}

TEST_CASE("an empty scene casts no shadows") {
  ThreadPool pool(1);
  ShadowMap map(64);
  map.build(Scene(), up, pool);
  CHECK(map.visibility(vector3(), up) == 1);
}
