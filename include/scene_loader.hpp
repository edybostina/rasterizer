#pragma once
#include "util.hpp"
#include <string>

// Scene files are JSON. See the README for the format. Asset paths in them are
// relative to the working directory. Both functions throw std::runtime_error.
Scene load_scene(const std::string &path);

// As load_scene, for text already in memory. The name is used in error messages.
Scene parse_scene(const std::string &text, const std::string &name);
