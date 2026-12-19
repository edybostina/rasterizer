#pragma once
#include "util.hpp"
#include <string>

// Scene files are JSON. See the README for the format. Relative asset paths in
// them start from the folder of the scene file. Both functions throw
// std::runtime_error.
Scene load_scene(const std::string &path);

// As load_scene, for text already in memory. The name is used in error messages,
// and relative asset paths start from asset_dir (empty: the working directory).
Scene parse_scene(const std::string &text, const std::string &name,
                  const std::string &asset_dir = "");
