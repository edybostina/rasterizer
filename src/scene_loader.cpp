#include "scene_loader.hpp"
#include "object_loader.hpp"
#include <cmath>
#include <filesystem>
#include <set>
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
                const std::string &where,
                const std::filesystem::path &asset_dir) {
  check_object(entry, where,
               {"mesh", "texture", "color", "position", "rotation", "scale",
                "spin", "grid", "specular", "shininess"});
  if (!entry.contains("mesh"))
    fail(where, "missing \"mesh\"");

  // An absolute path replaces asset_dir when joined onto it
  auto asset = [&](const char *key) {
    return (asset_dir / text_value(entry, key, where))
        .lexically_normal()
        .string();
  };
  const std::string mesh = asset("mesh");
  const std::string texture =
      entry.contains("texture") ? asset("texture") : "_no_texture";

  const vector3 color = triple(entry, "color", where, vector3(255, 255, 255));
  for (float channel : {color.getX(), color.getY(), color.getZ()})
    if (channel < 0 || channel > 255)
      fail(where + ".color", "channels must be from 0 to 255");
  Model model = load_object(cache, mesh, texture, color);

  // Optional material settings, otherwise the Shader defaults apply
  auto setting = [&](const char *key, float low, float high, float &target) {
    if (!entry.contains(key))
      return;
    target = number(entry[key], where + "." + key);
    if (target < low || target > high)
      fail(where + "." + key, "must be from " + std::to_string(int(low)) +
                                  " to " + std::to_string(int(high)));
  };
  setting("specular", 0, 1, model.shader->specular);
  if (entry.contains("shininess")) {
    const Json &value = entry["shininess"];
    if (!value.is_number_integer() || value < 1 || value > 1000)
      fail(where + ".shininess", "expected a whole number from 1 to 1000");
    model.shader->shininess = value.get<int>();
  }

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

Scene parse_scene(const std::string &text, const std::string &name,
                  const std::string &asset_dir) {
  // The parser would silently keep the last of two equal keys, so check here
  std::vector<std::set<std::string>> seen; // one set per open object
  auto check_keys = [&](int, Json::parse_event_t event, Json &parsed) {
    if (event == Json::parse_event_t::object_start)
      seen.emplace_back();
    else if (event == Json::parse_event_t::object_end)
      seen.pop_back();
    else if (event == Json::parse_event_t::key &&
             !seen.back().insert(parsed.get<std::string>()).second)
      fail(name, "duplicate key \"" + parsed.get<std::string>() + "\"");
    return true;
  };

  Json document;
  try {
    document = Json::parse(text, check_keys);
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
               name + ": models[" + std::to_string(i) + "]", asset_dir);
  return scene;
}

Scene load_scene(const std::string &path) {
  std::ifstream file(path);
  if (!file || std::filesystem::is_directory(path))
    throw std::runtime_error("Failed to open scene file: " + path);
  std::ostringstream text;
  text << file.rdbuf();
  return parse_scene(text.str(), path,
                     std::filesystem::path(path).parent_path().string());
}
