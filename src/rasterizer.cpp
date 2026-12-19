#include "rasterizer.hpp"
#include <chrono>
#include <iostream>

const uint32_t SKY_COLOUR = 0xFF87CEEB; // ARGB

vector3 world_to_screen(const vector3 &point, const Transform &transform,
                        const Camera &cam, int width, int height) {
  vector3 vertex_world = transform.to_world_point(point);
  vector3 vertex_view = cam.transform.to_local_point(vertex_world);

  float screen_height = tanf(cam.fov / 2.0f) * 2.0f;
  float pixels_per_unit = height / screen_height / vertex_view.getZ();

  return vector3(vertex_view.getX() * pixels_per_unit + width / 2.0f,
                 height / 2.0f - vertex_view.getY() * pixels_per_unit,
                 vertex_view.getZ());
}

inline float edge_function(const vector2 &a, const vector2 &b,
                           const vector2 &c) {
  return (c.getX() - a.getX()) * (b.getY() - a.getY()) -
         (c.getY() - a.getY()) * (b.getX() - a.getX());
}

namespace {

// One attribute at four pixels, from its values at the three corners and each
// corner's weight (barycentric coordinate times 1/z)
float4 blend(float a, float b, float c, float4 wa, float4 wb, float4 wc,
             float4 z) {
  return (a * wa + b * wb + c * wc) * z;
}

Vec3x4 blend(const vector3 &a, const vector3 &b, const vector3 &c, float4 wa,
             float4 wb, float4 wc, float4 z) {
  return {blend(a.getX(), b.getX(), c.getX(), wa, wb, wc, z),
          blend(a.getY(), b.getY(), c.getY(), wa, wb, wc, z),
          blend(a.getZ(), b.getZ(), c.getZ(), wa, wb, wc, z)};
}

// One directed triangle edge, evaluated per pixel for the top-left fill rule.
//
// Screen y points down and front faces are clockwise on screen, with inside
// being negative. For that winding:
//   top edge:  horizontal and running towards +x (the triangle is below it)
//   left edge: running up, towards -y (the triangle is to its right)
// A pixel centre exactly on an edge belongs to the triangle only if that edge
// is top or left.
//
// The value is always computed from the same end of the edge, whichever way the
// triangle runs along it. Two triangles sharing an edge therefore get exactly
// opposite values despite float rounding: no gaps and no pixel drawn twice.
struct Edge {
  float x, y, dx, dy, sign;
  bool top_left;

  Edge(const vector2 &from, const vector2 &to) {
    const float run_x = to.getX() - from.getX();
    const float run_y = to.getY() - from.getY();
    top_left = run_y < 0 || (run_y == 0 && run_x > 0);

    const bool swapped = to.getX() < from.getX() ||
                         (to.getX() == from.getX() && to.getY() < from.getY());
    const vector2 &a = swapped ? to : from;
    const vector2 &b = swapped ? from : to;
    x = a.getX();
    y = a.getY();
    dx = b.getX() - a.getX();
    dy = b.getY() - a.getY();
    sign = swapped ? -1.0f : 1.0f;
  }

  // Same sign convention as edge_function(from, to, point)
  float4 at(float4 px, float py) const {
    return sign * ((px - x) * dy - (py - y) * dx);
  }

  int4 covers(float4 w) const {
    const int4 on_edge = w == 0.0f;
    return (w < 0.0f) | (top_left ? on_edge : int4{0, 0, 0, 0});
  }
};

} // namespace

namespace {

// Pixels [x0, x1) x [y0, y1); empty if x0 >= x1 or y0 >= y1
struct PixelRect {
  int x0, y0, x1, y1;
  bool empty() const { return x0 >= x1 || y0 >= y1; }
};

// The part of the triangle's bounding box that lies inside `limit`
PixelRect bounds_within(const RenderVertex *v, const PixelRect &limit) {
  const auto x = std::minmax({v[0].screen_pos.getX(), v[1].screen_pos.getX(),
                              v[2].screen_pos.getX()});
  const auto y = std::minmax({v[0].screen_pos.getY(), v[1].screen_pos.getY(),
                              v[2].screen_pos.getY()});
  // Clamped while still a float: converting a huge value to int is undefined.
  // The casts then drop nothing, the values being whole and within the limit.
  auto clamped = [](float value, int low, int high) {
    return static_cast<int>(clamp(value, static_cast<float>(low),
                                  static_cast<float>(high)));
  };
  return {clamped(floorf(x.first), limit.x0, limit.x1),
          clamped(floorf(y.first), limit.y0, limit.y1),
          clamped(ceilf(x.second), limit.x0, limit.x1),
          clamped(ceilf(y.second), limit.y0, limit.y1)};
}

void render_tile(const PixelRect &tile,
                 const std::vector<TriangleRef> &triangles, Image &image,
                 const Shadows &shadows) {
  for (const TriangleRef &triangle : triangles) {
    const RenderVertex &v0 = triangle.vertices[0];
    const RenderVertex &v1 = triangle.vertices[1];
    const RenderVertex &v2 = triangle.vertices[2];

    const PixelRect area_to_test = bounds_within(triangle.vertices, tile);
    if (area_to_test.empty())
      continue;

    vector2 p0(v0.screen_pos.getX(), v0.screen_pos.getY());
    vector2 p1(v1.screen_pos.getX(), v1.screen_pos.getY());
    vector2 p2(v2.screen_pos.getX(), v2.screen_pos.getY());

    float area = edge_function(p0, p1, p2);
    if (area >= 0)
      continue; // Cull backfaces (counter-clockwise on screen) and slivers
    float inv_area = 1.0f / area;

    const Edge e0(p1, p2);
    const Edge e1(p2, p0);
    const Edge e2(p0, p1);

    for (int y = area_to_test.y0; y < area_to_test.y1; ++y) {
      const float py = y + 0.5f;
      int row_idx = y * image.width;
      // Four pixels at a time. Lanes past the end of the row are masked off,
      // and memory is only touched for lanes that are inside the triangle.
      for (int x = area_to_test.x0; x < area_to_test.x1; x += 4) {
        const int4 xs = int4{0, 1, 2, 3} + x;
        const float4 px = to_float4(xs) + 0.5f;
        const float4 w0 = e0.at(px, py);
        const float4 w1 = e1.at(px, py);
        const float4 w2 = e2.at(px, py);
        int4 mask = (xs < area_to_test.x1) & e0.covers(w0) & e1.covers(w1) &
                    e2.covers(w2);
        if (!any(mask))
          continue;

        const float4 b0 = w0 * inv_area;
        const float4 b1 = w1 * inv_area;
        const float4 b2 = w2 * inv_area;
        const float4 z_inv = v0.inv_z * b0 + v1.inv_z * b1 + v2.inv_z * b2;
        const float4 z = 1.0f / select(mask, z_inv, splat(1));

        const int pixel_idx = row_idx + x;
        for (int i = 0; i < 4; ++i) {
          if (!mask[i])
            continue;
          if (z[i] < image.depth[pixel_idx + i])
            image.depth[pixel_idx + i] = z[i];
          else
            mask[i] = 0;
        }
        if (!any(mask))
          continue;

        const float4 wa = v0.inv_z * b0;
        const float4 wb = v1.inv_z * b1;
        const float4 wc = v2.inv_z * b2;
        const float4 u = blend(v0.uv.getX(), v1.uv.getX(), v2.uv.getX(), wa,
                               wb, wc, z);
        const float4 v = blend(v0.uv.getY(), v1.uv.getY(), v2.uv.getY(), wa,
                               wb, wc, z);
        const Vec3x4 normal =
            blend(v0.normal, v1.normal, v2.normal, wa, wb, wc, z);
        const Vec3x4 to_camera =
            blend(v0.to_camera, v1.to_camera, v2.to_camera, wa, wb, wc, z);

        // Surfaces facing away from the sun get none of it anyway
        float4 sunlit = splat(1);
        if (shadows.map) {
          const vector3 &sun = triangle.shader->directional_light;
          const Vec3x4 to_sun = {splat(sun.getX()), splat(sun.getY()),
                                 splat(sun.getZ())};
          const int4 facing = mask & (normal.dot(to_sun) > 0.0f);
          if (any(facing)) {
            const vector3 &eye = shadows.camera_position;
            const Vec3x4 world = {eye.getX() - to_camera.x,
                                  eye.getY() - to_camera.y,
                                  eye.getZ() - to_camera.z};
            sunlit = shadows.map->visibility4(world, normal, facing);
          }
        }

        const int4 colour = triangle.shader->get_colour4(u, v, normal,
                                                         to_camera, sunlit, mask);
        for (int i = 0; i < 4; ++i)
          if (mask[i])
            image.pixels[pixel_idx + i] = static_cast<uint32_t>(colour[i]);
      }
    }
  }
}

} // namespace

void render_tiles(FrameBuffers &buffers, Image &image, ThreadPool &pool,
                  std::optional<uint32_t> clear_colour,
                  const Shadows &shadows) {
  const int TILE_SIZE = 64;
  int tiles_x = (image.width + TILE_SIZE - 1) / TILE_SIZE;
  int tiles_y = (image.height + TILE_SIZE - 1) / TILE_SIZE;
  const PixelRect screen = {0, 0, image.width, image.height};

  // Hand each tile only the triangles whose bounding box overlaps it, in
  // submission order, so that depth ties resolve the same way every time
  auto &bins = buffers.bins;
  bins.resize(tiles_x * tiles_y);
  for (auto &bin : bins)
    bin.clear(); // keeps the capacity
  for (const ModelData &model : buffers.models) {
    for (size_t i = 0; i + 2 < model.vertices.size(); i += 3) {
      const TriangleRef triangle = {&model.vertices[i], model.shader.get()};
      const PixelRect box = bounds_within(triangle.vertices, screen);
      if (box.empty())
        continue;
      for (int ty = box.y0 / TILE_SIZE; ty <= (box.y1 - 1) / TILE_SIZE; ++ty)
        for (int tx = box.x0 / TILE_SIZE; tx <= (box.x1 - 1) / TILE_SIZE; ++tx)
          bins[ty * tiles_x + tx].push_back(triangle);
    }
  }

  pool.parallel_for(tiles_x * tiles_y, [&](int tile_idx) {
    int sx = tile_idx % tiles_x * TILE_SIZE;
    int sy = tile_idx / tiles_x * TILE_SIZE;
    const PixelRect tile = {sx, sy, std::min(sx + TILE_SIZE, image.width),
                            std::min(sy + TILE_SIZE, image.height)};
    if (clear_colour)
      image.clear(tile.x0, tile.y0, tile.x1, tile.y1, *clear_colour);
    render_tile(tile, bins[tile_idx], image, shadows);
  });
}

vector3 vertex_to_view(const vector3 &p, const Transform &transform,
                       const Camera &cam) {
  return cam.transform.to_local_point(transform.to_world_point(p));
}

vector3 view_to_world(const vector3 &p_view, const Camera &cam) {
  return cam.transform.to_world_point(p_view);
}

ClipVertex lerp_clip_vertex(const ClipVertex &v1, const ClipVertex &v2,
                            float t) {
  return {v1.pos_view.lerp(v2.pos_view, t),
          v1.normal_world.lerp(v2.normal_world, t).normalize(),
          v1.uv.lerp(v2.uv, t),
          v1.to_camera.lerp(v2.to_camera, t)};
}

void process_model(const Model &model, const Camera &cam, int width, int height,
                   ModelData &data) {
  const Mesh &mesh = *model.mesh;
  data.vertices.clear(); // keeps the capacity
  data.shader = model.shader;
  data.transform = model.transform;

  float clipping_distance = 0.1f;
  float screen_height = tanf(cam.fov / 2.0f) * 2.0f;
  float pixels_per_unit = height / screen_height;

  for (size_t i = 0; i + 2 < mesh.points.size(); i += 3) {
    ClipVertex v[3];
    for (int j = 0; j < 3; ++j) {
      const vector3 world = model.transform.to_world_point(mesh.points[i + j]);
      v[j].pos_view = cam.transform.to_local_point(world);
      v[j].to_camera = cam.transform.position - world;
      v[j].normal_world =
          model.transform.transform_normal(mesh.normals[i + j]);
      v[j].uv = model.shader->has_texture ? mesh.texture_coords[i + j]
                                          : vector2(0, 0);
    }

    auto emit_triangle = [&](const ClipVertex &v0, const ClipVertex &v1,
                             const ClipVertex &v2) {
      auto project = [&](const ClipVertex &cv) {
        float ppu_z = pixels_per_unit / cv.pos_view.getZ();
        RenderVertex rv;
        rv.screen_pos = vector3(cv.pos_view.getX() * ppu_z + width / 2.0f,
                                height / 2.0f - cv.pos_view.getY() * ppu_z,
                                cv.pos_view.getZ());
        rv.normal = cv.normal_world;
        rv.uv = cv.uv;
        rv.to_camera = cv.to_camera;
        rv.inv_z = 1.0f / cv.pos_view.getZ();
        return rv;
      };
      data.vertices.push_back(project(v0));
      data.vertices.push_back(project(v1));
      data.vertices.push_back(project(v2));
    };

    // Where the edge from an inside vertex to an outside one meets the near
    // plane. Neighbouring triangles get bit-identical results for a shared edge.
    auto clip = [&](const ClipVertex &in, const ClipVertex &out) {
      float t = (clipping_distance - in.pos_view.getZ()) /
                (out.pos_view.getZ() - in.pos_view.getZ());
      return lerp_clip_vertex(in, out, t);
    };

    bool inside[3];
    int inside_count = 0;
    for (int j = 0; j < 3; ++j) {
      inside[j] = v[j].pos_view.getZ() >= clipping_distance;
      if (inside[j])
        inside_count++;
    }

    if (inside_count == 3) {
      emit_triangle(v[0], v[1], v[2]);
    } else if (inside_count == 1) {
      int i0 = inside[0] ? 0 : (inside[1] ? 1 : 2);
      int i1 = (i0 + 1) % 3;
      int i2 = (i0 + 2) % 3;
      emit_triangle(v[i0], clip(v[i0], v[i1]), clip(v[i0], v[i2]));
    } else if (inside_count == 2) {
      int i0 = !inside[0] ? 0 : (!inside[1] ? 1 : 2);
      int i1 = (i0 + 1) % 3;
      int i2 = (i0 + 2) % 3;
      // Interpolate from the inside vertex towards the outside one
      ClipVertex v01 = clip(v[i1], v[i0]);
      ClipVertex v02 = clip(v[i2], v[i0]);
      emit_triangle(v[i1], v[i2], v02);
      emit_triangle(v[i1], v02, v01);
    }
  }
}

void render_frame(const Scene &scene, Image &image, FrameBuffers &buffers,
                  ThreadPool &pool, FrameTimes *times) {
  using Clock = std::chrono::steady_clock;
  auto ms = [](Clock::time_point from, Clock::time_point to) {
    return std::chrono::duration<double, std::milli>(to - from).count();
  };

  const auto start = Clock::now();
  buffers.shadows.build(scene, default_sun, pool);
  const auto shadowed = Clock::now();
  buffers.models.resize(scene.models.size());
  for (size_t i = 0; i < scene.models.size(); ++i)
    process_model(scene.models[i], scene.camera, image.width, image.height,
                  buffers.models[i]);
  const auto processed = Clock::now();

  render_tiles(buffers, image, pool, SKY_COLOUR,
               {&buffers.shadows, scene.camera.transform.position});

  if (times)
    *times = {ms(start, shadowed), ms(shadowed, processed),
              ms(processed, Clock::now())};
}
