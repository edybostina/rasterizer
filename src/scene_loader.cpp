#include "scene_loader.hpp"
#include "object_loader.hpp"
#include <cmath>
#include <initializer_list>
#include <nlohmann/json.hpp>
#include <sstream>

namespace {

using Json = nlohmann::json;

const int max_grid_side = 1000;

[[noreturn]] void fail(const std::string &where, const std::string &problem) {
  throw std::runtime_error(where + ": " + problem);
}

// Rejects anything but an object with known keys, so that typos are reported
void check_object(const Json &value, const std::string &where,
                  std::initializer_list<const char *> keys) {
  if (!value.is_object())
    fail(where, "expected an object");
  for (const auto &item : value.items()) {
    bool known = false;
    for (const char *key : keys)
      known = known || item.key() == key;
    if (!known)
      fail(where, "unknown key \"" + item.key() + "\"");
  }
}

float number(const Json &value, const std::string &where) {
  if (!value.is_number())
    fail(where, "expected a number");
  const float result = value.get<float>();
  if (!std::isfinite(result))
    fail(where, "number out of range");
  return result;
}

vector3 triple(const Json &object, const char *key, const std::string &where,
               const vector3 &fallback) {
  if (!object.contains(key))
    return fallback;
  const Json &value = object[key];
  const std::string here = where + "." + key;
  if (!value.is_array() || value.size() != 3)
    fail(here, "expected an array of 3 numbers");
  return vector3(number(value[0], here), number(value[1], here),
                 number(value[2], here));
}

std::string text_value(const Json &object, const char *key,
                       const std::string &where) {
  if (!object[key].is_string())
    fail(where + "." + key, "expected a string");
  return object[key].get<std::string>();
}

int grid_side(const Json &grid, const char *key, const std::string &where) {
  if (!grid.contains(key) || !grid[key].is_number_integer() ||
      grid[key] < 1 || grid[key] > max_grid_side)
    fail(where + "." + key, "expected a whole number from 1 to 1000");
  return grid[key].get<int>();
}

// rotation is [yaw, pitch, roll] in degrees
Transform transform_of(const Json &object, const std::string &where,
                       const vector3 &scale) {
  const vector3 position = triple(object, "position", where, vector3());
  const vector3 rotation = triple(object, "rotation", where, vector3());
  return Transform(degrees_to_radians(rotation.getX()),
                   degrees_to_radians(rotation.getY()),
                   degrees_to_radians(rotation.getZ()), position, scale);
}

Camera camera_of(const Json &document, const std::string &where) {
  if (!document.contains("camera"))
    return Camera();
  const Json &camera = document["camera"];
  check_object(camera, where, {"fov", "position", "rotation"});
  const float fov = camera.contains("fov")
                        ? number(camera["fov"], where + ".fov")
                        : 60.0f;
  if (fov <= 0 || fov >= 180)
    fail(where + ".fov", "must be between 0 and 180 degrees");
  return Camera(fov, transform_of(camera, where, vector3(1, 1, 1)));
}

// Adds one "models" entry to the scene: a single model, or a grid of copies
void add_models(Scene &scene, AssetCache &cache, const Json &entry,
                const std::string &where) {
  check_object(entry, where,
               {"mesh", "texture", "color", "position", "rotation", "scale",
                "spin", "grid"});
  if (!entry.contains("mesh"))
    fail(where, "missing \"mesh\"");

  const std::string mesh = text_value(entry, "mesh", where);
  const std::string texture = entry.contains("texture")
                                  ? text_value(entry, "texture", where)
                                  : "_no_texture";
  Model model =
      load_object(cache, mesh, texture,
                  triple(entry, "color", where, vector3(255, 255, 255)));

  const vector3 scale = triple(entry, "scale", where, vector3(1, 1, 1));
  if (scale.getX() == 0 || scale.getY() == 0 || scale.getZ() == 0)
    fail(where + ".scale", "must not contain 0");
  model.transform = transform_of(entry, where, scale);

  if (entry.contains("spin")) {
    if (!entry["spin"].is_boolean())
      fail(where + ".spin", "expected true or false");
    if (entry["spin"].get<bool>()) {
      if (scene.spinning_model >= 0 || entry.contains("grid"))
        fail(where + ".spin", "only one single model can spin");
      scene.spinning_model = static_cast<int>(scene.models.size());
    }
  }

  if (!entry.contains("grid")) {
    scene.addModel(model);
    return;
  }

  // Copies on the x/z plane, centred on the model's position
  const Json &grid = entry["grid"];
  const std::string here = where + ".grid";
  check_object(grid, here, {"columns", "rows", "spacing"});
  const int columns = grid_side(grid, "columns", here);
  const int rows = grid_side(grid, "rows", here);
  if (!grid.contains("spacing"))
    fail(here, "missing \"spacing\"");
  const float spacing = number(grid["spacing"], here + ".spacing");

  const vector3 centre = model.transform.position;
  for (int i = 0; i < columns; ++i) {
    for (int j = 0; j < rows; ++j) {
      Model copy = model; // shares the mesh and shader
      copy.transform.position =
          centre + vector3(i * spacing - (columns - 1) * spacing / 2.0f, 0,
                           j * spacing - (rows - 1) * spacing / 2.0f);
      scene.addModel(copy);
    }
  }
}

} // namespace

Scene parse_scene(const std::string &text, const std::string &name) {
  Json document;
  try {
    document = Json::parse(text);
  } catch (const Json::parse_error &e) {
    fail(name, e.what());
  }
  check_object(document, name, {"camera", "models"});
  if (!document.contains("models") || !document["models"].is_array() ||
      document["models"].empty())
    fail(name, "\"models\" must be a non-empty array");

  Scene scene({}, camera_of(document, name + ": camera"));
  AssetCache cache;
  for (size_t i = 0; i < document["models"].size(); ++i)
    add_models(scene, cache, document["models"][i],
               name + ": models[" + std::to_string(i) + "]");
  return scene;
}

Scene load_scene(const std::string &path) {
  std::ifstream file(path);
  if (!file)
    throw std::runtime_error("Failed to open scene file: " + path);
  std::ostringstream text;
  text << file.rdbuf();
  return parse_scene(text.str(), path);
}
