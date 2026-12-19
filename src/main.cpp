#include "app.hpp"
#include "benchmark.hpp"
#include "rasterizer.hpp"
#include "scene_loader.hpp"
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

namespace {

const int max_side = 16384;
const int max_frames = 1000000;

int usage(const char *program) {
  std::cerr << "Usage: " << program
            << " [--scene <file.json>] [--width N] [--height N]\n"
               "       [--headless --out <file.bmp> | --bench N]\n";
  return EXIT_FAILURE;
}

// Accepts a whole number from 1 to limit and nothing else
bool parse_number(const std::string &text, int limit, int &number) {
  if (text.empty() || text.size() > 7 ||
      text.find_first_not_of("0123456789") != std::string::npos)
    return false;
  number = std::stoi(text);
  return number >= 1 && number <= limit;
}

} // namespace

int main(int argc, char **argv) {
  bool headless = false;
  std::string out;
  std::string scene_path;
  int width = 1920;
  int height = 1080;
  int bench_frames = 0; // 0 means no benchmark

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--headless") {
      headless = true;
      continue;
    }
    // Every other flag takes a value
    if (i + 1 >= argc)
      return usage(argv[0]);
    const std::string value = argv[++i];
    if (arg == "--out")
      out = value;
    else if (arg == "--scene")
      scene_path = value;
    else if (arg == "--width" && parse_number(value, max_side, width))
      continue;
    else if (arg == "--height" && parse_number(value, max_side, height))
      continue;
    else if (arg == "--bench" && parse_number(value, max_frames, bench_frames))
      continue;
    else
      return usage(argv[0]);
  }
  // --bench never opens a window and writes no image. Otherwise --headless
  // and --out only make sense together.
  if (bench_frames ? !out.empty() : headless == out.empty())
    return usage(argv[0]);

  // Without --scene, the window shows the tiles, otherwise the main scene
  if (scene_path.empty())
    scene_path = headless || bench_frames ? "scenes/main.json"
                                          : "scenes/tile.json";

  try {
    ThreadPool pool; // the render threads, shared by every frame
    const Scene scene = load_scene(scene_path);
    if (bench_frames) {
      run_benchmark(scene, width, height, bench_frames, pool);
      return EXIT_SUCCESS;
    }
    if (!headless)
      return real_time_render(scene, width, height, pool)
                 ? EXIT_SUCCESS
                 : EXIT_FAILURE;

    Image image(width, height);
    FrameBuffers buffers;
    render_frame(scene, image, buffers, pool);
    write_image_to_file(image, out);
    return EXIT_SUCCESS;
  } catch (const std::exception &e) {
    // Scene loading and image writing report failures by throwing
    std::cerr << "Error: " << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
