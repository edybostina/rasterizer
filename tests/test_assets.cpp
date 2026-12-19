#include "object_loader.hpp"
#include "third_party/doctest.h"

// Uses the repo's own files: ctest runs the unit tests from the repo root
TEST_CASE("each mesh and texture is loaded once and shared") {
  AssetCache cache;
  const Model a = load_object(cache, "objects/tree.obj", "textures/colMap.bytes");
  const Model b = load_object(cache, "objects/tree.obj", "textures/colMap.bytes");
  CHECK(a.mesh == b.mesh);
  CHECK(a.shader->texture == b.shader->texture);
  CHECK(a.shader != b.shader); // per-model settings stay separate
}

TEST_CASE("models sharing a texture can have their own colour") {
  AssetCache cache;
  const Model red = load_object(cache, "objects/cube.obj", "_no_texture",
                                vector3(255, 0, 0));
  const Model blue = load_object(cache, "objects/cube.obj", "_no_texture",
                                 vector3(0, 0, 255));
  CHECK(red.shader->texture == blue.shader->texture);
  CHECK(red.shader->base_color.getX() == 255);
  CHECK(blue.shader->base_color.getX() == 0);
}

TEST_CASE("a missing asset throws and is not cached") {
  AssetCache cache;
  CHECK_THROWS(cache.mesh("objects/missing.obj"));
  CHECK_THROWS(cache.mesh("objects/missing.obj"));
  CHECK_THROWS(cache.texture("textures/missing.bmp"));
}
