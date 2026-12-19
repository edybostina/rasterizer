#include "scene_loader.hpp"
#include "third_party/doctest.h"

// Uses the repo's own files: ctest runs the unit tests from the repo root

namespace {

Scene parse(const std::string &models) {
  return parse_scene("{\"models\": [" + models + "]}", "test");
}

const char *const cube = "{\"mesh\": \"objects/cube.obj\"}";

} // namespace

TEST_CASE("the shipped scene files load") {
  const Scene main_scene = load_scene("scenes/main.json");
  CHECK(main_scene.models.size() == 7);
  CHECK(main_scene.spinning_model == 0);
  CHECK(load_scene("scenes/rotation.json").models.size() == 1);
  const Scene tiles = load_scene("scenes/tile.json");
  CHECK(tiles.models.size() == 100);
  CHECK(tiles.spinning_model == -1);
  // 25 floor tiles, 12 trees, the plane and the monkey
  CHECK(load_scene("scenes/flyover.json").models.size() == 39);
}

TEST_CASE("omitted fields have defaults") {
  const Scene scene = parse(cube);
  const Model &model = scene.models.at(0);
  CHECK(model.transform.position.magnitude() == 0);
  CHECK(model.transform.scale.getY() == 1);
  CHECK(model.shader->base_color.getX() == 255);
  CHECK_FALSE(model.shader->has_texture);
}

TEST_CASE("a grid is centred on the model's position") {
  const Scene scene = parse(
      "{\"mesh\": \"objects/cube.obj\", \"position\": [1, 2, 3],"
      " \"grid\": {\"columns\": 3, \"rows\": 2, \"spacing\": 4}}");
  REQUIRE(scene.models.size() == 6);
  const vector3 first = scene.models.front().transform.position;
  const vector3 last = scene.models.back().transform.position;
  CHECK(first.getX() == -3);
  CHECK(first.getY() == 2);
  CHECK(first.getZ() == 1);
  CHECK(last.getX() == 5);
  CHECK(last.getZ() == 5);
  CHECK(scene.models.front().mesh == scene.models.back().mesh);
}

TEST_CASE("mistakes in a scene file are reported") {
  CHECK_THROWS(load_scene("scenes/missing.json"));
  CHECK_THROWS(parse_scene("{ not json", "test"));
  CHECK_THROWS(parse_scene("[]", "test"));
  CHECK_THROWS(parse_scene("{\"models\": []}", "test"));
  const char *const bad_models[] = {
      "{}",
      "{\"mesh\": 3}",
      "{\"mesh\": \"objects/missing.obj\"}",
      "{\"mesh\": \"objects/cube.obj\", \"positon\": [0, 0, 0]}",
      "{\"mesh\": \"objects/cube.obj\", \"position\": [0, 0]}",
      "{\"mesh\": \"objects/cube.obj\", \"position\": [0, \"1\", 0]}",
      "{\"mesh\": \"objects/cube.obj\", \"scale\": [1, 0, 1]}",
      "{\"mesh\": \"objects/cube.obj\", \"spin\": 1}",
      R"({"mesh": "objects/cube.obj", "grid": {"columns": 0, "rows": 1, "spacing": 1}})",
  };
  for (const char *model : bad_models) {
    CAPTURE(model);
    CHECK_THROWS_AS(parse(model), std::runtime_error);
  }
  const std::string spinner =
      "{\"mesh\": \"objects/cube.obj\", \"spin\": true}";
  CHECK_THROWS(parse(spinner + "," + spinner));
  CHECK_THROWS(parse_scene("{\"camera\": {\"fov\": 180}, \"models\": [" +
                               std::string(cube) + "]}",
                           "test"));
}

TEST_CASE("asset paths start from the scene file's folder") {
  const std::string text = "{\"models\": [{\"mesh\": \"cube.obj\"}]}";
  CHECK(parse_scene(text, "test", "objects").models.size() == 1);
  CHECK_THROWS(parse_scene(text, "test"));
}

TEST_CASE("duplicate keys, bad colours and directories are rejected") {
  CHECK_THROWS(parse("{\"mesh\": \"objects/cube.obj\", \"spin\": true,"
                     " \"spin\": false}"));
  CHECK_THROWS(
      parse("{\"mesh\": \"objects/cube.obj\", \"color\": [0, 256, 0]}"));
  CHECK_THROWS(load_scene("scenes"));
}

TEST_CASE("material settings are read and checked") {
  const Scene scene = parse("{\"mesh\": \"objects/cube.obj\","
                            " \"specular\": 0.5, \"shininess\": 8}");
  CHECK(scene.models.at(0).shader->specular == 0.5f);
  CHECK(scene.models.at(0).shader->shininess == 8);
  CHECK_THROWS(
      parse("{\"mesh\": \"objects/cube.obj\", \"specular\": 2}"));
  CHECK_THROWS(
      parse("{\"mesh\": \"objects/cube.obj\", \"shininess\": 0}"));
}
