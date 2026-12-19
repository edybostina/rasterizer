#include "shadow_map.hpp"
#include <algorithm>
#include <limits>

namespace {

const int band_height = 64; // rows of the map drawn by one job

// Twice the signed area of the triangle a, b, (x, y)
float edge(const vector3 &a, const vector3 &b, float x, float y) {
  return (b.getX() - a.getX()) * (y - a.getY()) -
         (b.getY() - a.getY()) * (x - a.getX());
}

} // namespace

void ShadowMap::build(const Scene &scene, const vector3 &towards_sun,
                      ThreadPool &pool) {
  sun = towards_sun.normalize();
  const vector3 helper =
      std::fabs(sun.getY()) < 0.99f ? vector3(0, 1, 0) : vector3(1, 0, 0);
  right = helper.cross(sun).normalize();
  up = sun.cross(right);

  // Fit the map around a bounding sphere per model. Spheres do not change when
  // a model turns, so the shadows do not shimmer as one spins.
  float low_x = std::numeric_limits<float>::max(), low_y = low_x;
  float high_x = -low_x, high_y = -low_x;
  for (const Model &model : scene.models) {
    const vector3 &s = model.transform.scale;
    const float radius =
        model.mesh->radius * std::max({std::fabs(s.getX()), std::fabs(s.getY()),
                                       std::fabs(s.getZ())});
    const float x = model.transform.position.dot(right);
    const float y = model.transform.position.dot(up);
    low_x = std::min(low_x, x - radius);
    high_x = std::max(high_x, x + radius);
    low_y = std::min(low_y, y - radius);
    high_y = std::max(high_y, y + radius);
  }
  if (scene.models.empty()) {
    depth.clear();
    return;
  }
  // a few spare texels around the edge for the filter
  texel = std::max({high_x - low_x, high_y - low_y, 1e-3f}) / (size - 8);
  min_x = low_x - 4 * texel;
  min_y = low_y - 4 * texel;
  depth.resize(static_cast<size_t>(size) * size);

  triangles.clear();
  bands.resize((size + band_height - 1) / band_height);
  for (auto &band : bands)
    band.clear();

  auto to_map = [&](const vector3 &world) {
    return vector3((world.dot(right) - min_x) / texel,
                   (world.dot(up) - min_y) / texel, -world.dot(sun));
  };
  for (const Model &model : scene.models) {
    const std::vector<vector3> &points = model.mesh->points;
    for (size_t i = 0; i + 2 < points.size(); i += 3) {
      const Triangle t = {to_map(model.transform.to_world_point(points[i])),
                          to_map(model.transform.to_world_point(points[i + 1])),
                          to_map(model.transform.to_world_point(points[i + 2]))};
      const auto y = std::minmax({t.a.getY(), t.b.getY(), t.c.getY()});
      const int first = static_cast<int>(clamp(y.first, 0, size - 1));
      const int last = static_cast<int>(clamp(y.second, 0, size - 1));
      for (int b = first / band_height; b <= last / band_height; ++b)
        bands[b].push_back(static_cast<int>(triangles.size()));
      triangles.push_back(t);
    }
  }

  pool.parallel_for(static_cast<int>(bands.size()), [&](int b) {
    draw_band(bands[b], b * band_height,
              std::min((b + 1) * band_height, size));
  });
}

void ShadowMap::draw_band(const std::vector<int> &indices, int y0, int y1) {
  std::fill(depth.begin() + static_cast<size_t>(y0) * size,
            depth.begin() + static_cast<size_t>(y1) * size,
            std::numeric_limits<float>::max());

  for (int index : indices) {
    const Triangle &t = triangles[index];
    const float area = edge(t.a, t.b, t.c.getX(), t.c.getY());
    if (area == 0)
      continue;
    // Both sides cast shadows: dividing by the signed area makes all three
    // weights positive inside, whichever way the triangle faces
    const float inverse_area = 1.0f / area;

    const auto y = std::minmax({t.a.getY(), t.b.getY(), t.c.getY()});
    const auto x = std::minmax({t.a.getX(), t.b.getX(), t.c.getX()});
    // rows and columns whose centres lie within the bounding box
    const int top = static_cast<int>(clamp(std::ceil(y.first - 0.5f), y0, y1));
    const int bottom =
        static_cast<int>(clamp(std::floor(y.second - 0.5f) + 1, y0, y1));
    const float low_x = clamp(x.first - 0.5f, 0, size - 1);
    const float high_x = clamp(x.second - 0.5f, 0, size - 1);

    // Each weight and the depth change by a fixed step from texel to texel
    const float step_a = (t.b.getY() - t.c.getY()) * inverse_area;
    const float step_b = (t.c.getY() - t.a.getY()) * inverse_area;
    const float step_c = -step_a - step_b;
    const float step_z =
        step_a * t.a.getZ() + step_b * t.b.getZ() + step_c * t.c.getZ();

    for (int py = top; py < bottom; ++py) {
      // weights at column 0 of this row
      const float wa = edge(t.b, t.c, 0.5f, py + 0.5f) * inverse_area;
      const float wb = edge(t.c, t.a, 0.5f, py + 0.5f) * inverse_area;
      const float wc = 1.0f - wa - wb;

      // Narrow the row to the columns where no weight is negative, so that no
      // time goes on texels outside the triangle
      float from = low_x, to = high_x;
      auto narrow = [&](float w, float step) {
        if (step > 0)
          from = std::max(from, -w / step);
        else if (step < 0)
          to = std::min(to, -w / step);
        else if (w < 0)
          to = -1;
      };
      narrow(wa, step_a);
      narrow(wb, step_b);
      narrow(wc, step_c);
      if (!(from <= to))
        continue;

      const int first = static_cast<int>(std::ceil(from));
      const int last = static_cast<int>(std::floor(to));
      float z = wa * t.a.getZ() + wb * t.b.getZ() + wc * t.c.getZ() +
                first * step_z;
      float *row = &depth[static_cast<size_t>(py) * size];
      for (int px = first; px <= last; ++px, z += step_z)
        row[px] = std::min(row[px], z);
    }
  }
}
