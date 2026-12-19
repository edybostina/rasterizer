#pragma once
#include "thread_pool.hpp"
#include "util.hpp"

// Renders the scene the given number of times without a window, and prints
// frame time statistics
void run_benchmark(const Scene &scene, int width, int height, int frames,
                   ThreadPool &pool);
