#include "app.hpp"
#include "rasterizer.hpp"
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

namespace {

const int max_side = 16384;

int usage(const char *program) {
  std::cerr << "Usage: " << program
            << " [--scene main|rotation|tile] [--width N] [--height N]\n"
               "       [--headless --out <file.bmp>]\n";
  return EXIT_FAILURE;
}

// Accepts a whole number from 1 to max_side and nothing else
bool parse_size(const std::string &text, int &size) {
  if (text.empty() || text.size() > 5 ||
      text.find_first_not_of("0123456789") != std::string::npos)
    return false;
  size = std::stoi(text);
  return size >= 1 && size <= max_side;
}

} // namespace

int main(int argc, char **argv) {
  bool headless = false;
  std::string out;
  std::string scene_name;
  int width = 1920;
  int height = 1080;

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
      scene_name = value;
    else if (arg == "--width" && parse_size(value, width))
      continue;
    else if (arg == "--height" && parse_size(value, height))
      continue;
    else
      return usage(argv[0]);
  }
  // --headless and --out only make sense together
  if (headless == out.empty())
    return usage(argv[0]);

  // Without --scene, the window shows the tiles and headless the main scene
  if (scene_name.empty())
    scene_name = headless ? "main" : "tile";

  Scene (*create_scene)() = nullptr;
  if (scene_name == "main")
    create_scene = create_main_scene;
  else if (scene_name == "rotation")
    create_scene = create_rotation_scene;
  else if (scene_name == "tile")
    create_scene = create_tile_scene;
  else
    return usage(argv[0]);

  try {
    if (!headless)
      return real_time_render(create_scene(), width, height) ? EXIT_SUCCESS
                                                             : EXIT_FAILURE;

    Image image(width, height);
    render_frame(create_scene(), image);
    write_image_to_file(image, out);
    return EXIT_SUCCESS;
  } catch (const std::exception &e) {
    // Scene loading and image writing report failures by throwing
    std::cerr << "Error: " << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
