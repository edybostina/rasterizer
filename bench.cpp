// Headless benchmark for the rasterizer core.
//
// Times the actual per-frame work (vertex transform + clip + tile rasterize)
// with SDL, vsync and window presentation excluded, so the number reflects
// the renderer rather than the display path.
//
// Build (from the repo root):
//   mkdir -p build && g++ -std=c++17 -O2 -ffp-contract=off -Iinclude -o build/bench bench.cpp
//       src/rasterizer.cpp src/math.cpp src/util.cpp src/object_loader.cpp
//       src/image_creator.cpp -lSDL2     (all one command)
//   ./build/bench [frames]
//
// Must be run from the repo root so objects/ and textures/ resolve.

#include "rasterizer.hpp"
#include <chrono>
#include <cstdio>
#include <algorithm>
#include <vector>
#include <thread>

int main(int argc, char **argv) {
  const int frames = (argc > 1) ? std::atoi(argv[1]) : 120;

  Scene scene = create_main_scene();
  Image image(WIDTH, HEIGHT);

  size_t tris = 0;
  for (auto &m : scene.models) tris += m.points.size() / 3;

  const uint32_t sky = (255u << 24) | (135 << 16) | (206 << 8) | 235;

  // warm up caches / first-touch pages so the first frame isn't an outlier
  for (int i = 0; i < 10; ++i) {
    image.clearDepth();
    image.clearPixels(sky);
    std::vector<ModelData> pm;
    for (auto &m : scene.models) pm.push_back(process_model(m, scene.camera));
    render_tiles(pm, image);
  }

  std::vector<double> ms;
  ms.reserve(frames);

  for (int i = 0; i < frames; ++i) {
    auto t0 = std::chrono::high_resolution_clock::now();

    image.clearDepth();
    image.clearPixels(sky);
    std::vector<ModelData> pm;
    for (auto &m : scene.models) pm.push_back(process_model(m, scene.camera));
    render_tiles(pm, image);

    auto t1 = std::chrono::high_resolution_clock::now();
    ms.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());

    scene.models[0].transform.rotate(degrees_to_radians(1.0f), 0, 0);
  }

  std::sort(ms.begin(), ms.end());
  double total = 0; for (double v : ms) total += v;
  const double mean = total / ms.size();
  const double med  = ms[ms.size() / 2];
  const double p1   = ms.front();
  const double p99  = ms[(size_t)(ms.size() * 0.99)];

  std::printf("\n=== rasterizer benchmark ===\n");
  std::printf("resolution      : %d x %d\n", WIDTH, HEIGHT);
  std::printf("threads         : %d (hardware_concurrency)\n", NUM_THREADS);
  std::printf("models          : %zu\n", scene.models.size());
  std::printf("triangles/frame : %zu\n", tris);
  std::printf("frames measured : %d\n\n", frames);
  std::printf("frame time  mean %7.2f ms   -> %6.1f FPS\n", mean, 1000.0 / mean);
  std::printf("frame time  med  %7.2f ms   -> %6.1f FPS\n", med,  1000.0 / med);
  std::printf("frame time  best %7.2f ms   -> %6.1f FPS\n", p1,   1000.0 / p1);
  std::printf("frame time  p99  %7.2f ms   -> %6.1f FPS\n", p99,  1000.0 / p99);
  std::printf("\nthroughput      : %.2f M triangles/sec\n",
              (tris / (mean / 1000.0)) / 1e6);
  std::printf("fill rate       : %.2f M pixels/sec\n\n",
              ((double)WIDTH * HEIGHT / (mean / 1000.0)) / 1e6);
  return 0;
}
