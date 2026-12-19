#pragma once

#include <string>
#include <vector>
#include <memory>
#include <list>
#include <map>
#include <fstream>
#include <stdexcept>
#include "math.hpp"
#include "util.hpp"

std::vector<std::string> split(std::string s, std::string delimiter);
// Loads each mesh and texture file once and hands out shared copies
class AssetCache {
public:
  std::shared_ptr<const Mesh> mesh(const std::string &path);
  std::shared_ptr<const Texture> texture(const std::string &path);

private:
  std::map<std::string, std::shared_ptr<const Mesh>> meshes;
  std::map<std::string, std::shared_ptr<const Texture>> textures;
};

Mesh load_mesh(const std::string &path);

// A new model with its own transform and shader, on top of cached assets
Model load_object(AssetCache &cache, const std::string &obj,
                  const std::string &texture_filename = "_no_texture",
                  vector3 base_color = vector3(255, 255, 255));
