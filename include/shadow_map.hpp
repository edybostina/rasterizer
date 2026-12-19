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
    const Vec3x4 w = {splat(world.getX()), splat(world.getY()),
                      splat(world.getZ())};
    const Vec3x4 n = {splat(normal.getX()), splat(normal.getY()),
                      splat(normal.getZ())};
    return visibility4(w, n, int4{-1, 0, 0, 0})[0];
  }

  // As visibility, for four points. Lanes not set in active are reported lit.
  float4 visibility4(const Vec3x4 &world, const Vec3x4 &normal,
                     int4 active) const {
    float4 result = splat(1);
    if (depth.empty())
      return result;
    // Stepping off the surface stops it from shadowing itself
    const float step = 1.5f * texel;
    const Vec3x4 point = {world.x + normal.x * step, world.y + normal.y * step,
                          world.z + normal.z * step};
    auto along = [&](const vector3 &axis) {
      return point.x * axis.getX() + point.y * axis.getY() +
             point.z * axis.getZ();
    };
    const float4 fx = (along(right) - min_x) / texel;
    const float4 fy = (along(up) - min_y) / texel;
    const float limit = static_cast<float>(size - 2);
    const int4 inside =
        active & (fx >= 1.0f) & (fy >= 1.0f) & (fx < limit) & (fy < limit);
    const float4 nearest = -along(sun) - texel;

    // Test the four nearest texel centres and blend the results by distance,
    // which gives smooth edges for the price of four reads
    const float4 gx = select(inside, fx, splat(1)) - 0.5f;
    const float4 gy = select(inside, fy, splat(1)) - 0.5f;
    const int4 x = to_int4(gx);
    const int4 y = to_int4(gy);
    const float4 tx = gx - to_float4(x), ty = gy - to_float4(y);
    for (int i = 0; i < 4; ++i) {
      if (!inside[i])
        continue;
      const float *row = &depth[static_cast<size_t>(y[i]) * size + x[i]];
      const float a = row[0] >= nearest[i], b = row[1] >= nearest[i];
      const float c = row[size] >= nearest[i], d = row[size + 1] >= nearest[i];
      const float top = a + (b - a) * tx[i];
      const float bottom = c + (d - c) * tx[i];
      result[i] = top + (bottom - top) * ty[i];
    }
    return result;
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
