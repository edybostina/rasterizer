#include "benchmark.hpp"
#include "rasterizer.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <vector>

namespace {

// Frames rendered first and not measured, so that one-off costs are left out
const int warmup_frames = 5;

void print_row(const char *name, std::vector<double> ms) {
  std::sort(ms.begin(), ms.end());
  const size_t n = ms.size();
  const double median = (ms[(n - 1) / 2] + ms[n / 2]) / 2;
  std::printf("%-14s %9.2f %9.2f %9.2f\n", name, median, ms.front(), ms.back());
}

} // namespace

void run_benchmark(const Scene &scene, int width, int height, int frames,
                   ThreadPool &pool) {
  Image image(width, height);
  FrameBuffers buffers;
  for (int i = 0; i < warmup_frames; ++i)
    render_frame(scene, image, buffers, pool);

  std::vector<double> total, clear, process, render, other;
  for (int i = 0; i < frames; ++i) {
    FrameTimes times;
    const auto start = std::chrono::steady_clock::now();
    render_frame(scene, image, buffers, pool, &times);
    const std::chrono::duration<double, std::milli> frame =
        std::chrono::steady_clock::now() - start;

    total.push_back(frame.count());
    clear.push_back(times.clear);
    process.push_back(times.process);
    render.push_back(times.render);
    other.push_back(frame.count() - times.clear - times.process -
                    times.render);
  }

  size_t triangles = 0;
  for (const Model &m : scene.models)
    triangles += m.mesh->points.size() / 3;

  std::printf("%dx%d, %zu triangles, %d threads, %d frames (+%d warm-up)\n",
              width, height, triangles, pool.size(), frames, warmup_frames);
  std::printf("%-14s %9s %9s %9s\n", "ms per frame", "median", "min", "max");
  print_row("total", total);
  print_row("clear", clear);
  print_row("process_model", process);
  print_row("render_tiles", render);
  print_row("other", other);
}
