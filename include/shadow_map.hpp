#pragma once
#include "thread_pool.hpp"
#include "util.hpp"
#include <cmath>
#include <vector>

// Depth of the scene as seen from the sun, using a parallel projection. A point
// is in shadow if something nearer to the sun covers it in this map.
class ShadowMap {
public:
  explicit ShadowMap(int size = 1024) : size(size) {}

  // Redraws the map for the scene, with the sun in the given direction
  void build(const Scene &scene, const vector3 &towards_sun, ThreadPool &pool);

  // How much sunlight reaches a surface point: 0 (none) to 1 (all). Points
  // outside the map are lit. The normal only sets the bias, so it just needs to
  // be roughly unit length.
  float visibility(const vector3 &world, const vector3 &normal) const {
    if (depth.empty())
      return 1.0f;
    // Stepping off the surface stops it from shadowing itself
    const vector3 point = world + normal * (1.5f * texel);
    const float fx = (point.dot(right) - min_x) / texel;
    const float fy = (point.dot(up) - min_y) / texel;
    if (!(fx >= 1 && fy >= 1 && fx < size - 2 && fy < size - 2))
      return 1.0f;
    const float nearest = -point.dot(sun) - texel;

    // Test the four nearest texel centres and blend the results by distance,
    // which gives smooth edges for the price of four reads
    const float gx = fx - 0.5f, gy = fy - 0.5f;
    const int x = static_cast<int>(gx);
    const int y = static_cast<int>(gy);
    const float tx = gx - x, ty = gy - y;
    const float *row = &depth[static_cast<size_t>(y) * size + x];
    const float a = row[0] >= nearest, b = row[1] >= nearest;
    const float c = row[size] >= nearest, d = row[size + 1] >= nearest;
    if (a + b + c + d == 4.0f)
      return 1.0f; // the common case, fully lit
    const float top = a + (b - a) * tx;
    const float bottom = c + (d - c) * tx;
    return top + (bottom - top) * ty;
  }

private:
  // A triangle in map coordinates: x and y in texels, z is distance from the sun
  struct Triangle {
    vector3 a, b, c;
  };

  void draw_band(const std::vector<int> &indices, int y0, int y1);

  int size;
  vector3 sun, right, up;
  float min_x = 0, min_y = 0, texel = 1; // texel: its width in world units
  std::vector<float> depth;
  // kept between frames, so that they are not reallocated
  std::vector<Triangle> triangles;
  std::vector<std::vector<int>> bands;
};
