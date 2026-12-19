#include "rasterizer.hpp"
#include <cstdlib>
#include <exception>
#include <iostream>

int main() {
  try {
    return real_time_render() ? EXIT_SUCCESS : EXIT_FAILURE;
  } catch (const std::exception &e) {
    // Scene loading reports missing or invalid assets by throwing
    std::cerr << "Error: " << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
