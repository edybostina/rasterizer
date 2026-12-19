#pragma once
#include "util.hpp"

// Opens a window of the given size and renders the scene until it is closed.
// Returns false, after printing the reason, if SDL fails.
bool real_time_render(Scene scene, int width, int height);
