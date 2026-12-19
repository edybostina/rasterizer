#include "object_loader.hpp"
#include "third_party/doctest.h"
#include <cstdio>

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

namespace {

// Loads an OBJ file with the given contents, written next to the test run
Mesh mesh_from(const std::string &contents) {
  const char *const path = "test_mesh.obj";
  std::ofstream(path) << contents;
  struct Remove {
    const char *file;
    ~Remove() { std::remove(file); }
  } remove{path};
  return load_mesh(path);
}

const std::string corners = "v 0 0 0\nv 1 0 0\nv 0 1 0\n";

} // namespace

TEST_CASE("negative face indices count from the end") {
  const Mesh mesh = mesh_from(corners + "f -3 -2 -1\n");
  REQUIRE(mesh.points.size() == 3);
  CHECK(mesh.points[1].getX() == 1);
  CHECK(mesh.points[2].getY() == 1);
}

TEST_CASE("broken mesh files are reported") {
  CHECK_THROWS(mesh_from(""));
  CHECK_THROWS(mesh_from("hello\n"));
  CHECK_THROWS(mesh_from(corners + "f a b c\n"));
  CHECK_THROWS(mesh_from(corners + "f 1 2 9\n"));
  CHECK_THROWS(mesh_from(corners + "f 0 1 2\n"));
  CHECK_THROWS(mesh_from(corners + "f 1x 2 3\n"));
  CHECK_NOTHROW(mesh_from(corners + "f 1 2 3\r\n"));
}
