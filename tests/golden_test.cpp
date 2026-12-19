// Renders the main scene and compares it with a stored reference image.
//
//   golden_test <golden.bmp> <output dir>   compare
//   golden_test --update <golden.bmp>       replace the reference image
//
// Run from the repo root, so that objects/ and textures/ resolve.
#include "rasterizer.hpp"
#include "scene_loader.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

const int width = 640;
const int height = 360;
// A pixel differs if any channel is off by more than this (out of 255)
const int channel_tolerance = 8;
// The test fails if more than this share of the pixels differ
const double max_differing_percent = 0.1;

Image render() {
  Scene scene = load_scene("scenes/main.json");
  // Set here, so that moving the app's starting view does not affect the test
  scene.camera = Camera(60.0f, Transform(0, 0, 0, vector3(0, 2, -2)));
  Image image(width, height);
  ThreadPool pool;
  FrameBuffers buffers;
  render_frame(scene, image, buffers, pool);
  return image;
}

// Loads a BMP into the top-down ARGB layout that Image uses
Image load(const std::string &path) {
  const Texture bmp(path); // its rows run bottom-up
  Image image(bmp.width, bmp.height);
  for (int y = 0; y < bmp.height; ++y) {
    for (int x = 0; x < bmp.width; ++x) {
      const vector3 &c = bmp.pixels[(bmp.height - 1 - y) * bmp.width + x];
      // Channels are whole numbers from 0 to 255, so nothing is lost
      image.pixels[y * bmp.width + x] =
          0xFF000000u | (static_cast<uint32_t>(c.getX()) << 16) |
          (static_cast<uint32_t>(c.getY()) << 8) |
          static_cast<uint32_t>(c.getZ());
    }
  }
  return image;
}

bool differs(uint32_t a, uint32_t b) {
  for (int shift = 0; shift <= 16; shift += 8) {
    const int ca = (a >> shift) & 0xFF;
    const int cb = (b >> shift) & 0xFF;
    if (std::abs(ca - cb) > channel_tolerance)
      return true;
  }
  return false;
}

int compare(const std::string &golden_path, const std::string &output_dir) {
  const Image actual = render();
  const std::string actual_base = output_dir + "/main_actual.bmp";
  const std::string diff_path = output_dir + "/main_diff.bmp";
  // Do not leave images from an earlier failure lying around
  std::remove(actual_base.c_str());
  std::remove(diff_path.c_str());

  Image golden;
  try {
    golden = load(golden_path);
  } catch (const std::exception &e) {
    write_image_to_file(actual, actual_base);
    std::printf("FAIL: cannot load the golden image: %s\nactual: %s\n",
                e.what(), actual_base.c_str());
    return EXIT_FAILURE;
  }

  if (golden.width != width || golden.height != height) {
    write_image_to_file(actual, actual_base);
    std::printf("FAIL: golden image is %dx%d, expected %dx%d\nactual: %s\n",
                golden.width, golden.height, width, height,
                actual_base.c_str());
    return EXIT_FAILURE;
  }

  // The diff image is the golden one dimmed, with differing pixels in magenta
  Image diff(width, height);
  int differing = 0;
  for (size_t i = 0; i < actual.pixels.size(); ++i) {
    if (differs(actual.pixels[i], golden.pixels[i])) {
      ++differing;
      diff.pixels[i] = 0xFFFF00FF;
    } else {
      diff.pixels[i] = 0xFF000000u | ((golden.pixels[i] >> 2) & 0x3F3F3F);
    }
  }

  const double percent = 100.0 * differing / (width * height);
  std::printf("%d pixels differ (%.3f%%, limit %.1f%%)\n", differing, percent,
              max_differing_percent);
  if (percent <= max_differing_percent)
    return EXIT_SUCCESS;

  write_image_to_file(actual, actual_base);
  write_image_to_file(diff, diff_path);
  std::printf("FAIL\nactual: %s\ndiff:   %s\n", actual_base.c_str(),
              diff_path.c_str());
  return EXIT_FAILURE;
}

} // namespace

int main(int argc, char **argv) {
  try {
    if (argc == 3 && std::string(argv[1]) == "--update") {
      write_image_to_file(render(), argv[2]);
      std::printf("Wrote %s\n", argv[2]);
      return EXIT_SUCCESS;
    }
    if (argc == 3)
      return compare(argv[1], argv[2]);
    std::fprintf(stderr, "Usage: %s <golden.bmp> <output dir>\n"
                         "       %s --update <golden.bmp>\n",
                 argv[0], argv[0]);
  } catch (const std::exception &e) {
    std::fprintf(stderr, "Error: %s\n", e.what());
  }
  return EXIT_FAILURE;
}
