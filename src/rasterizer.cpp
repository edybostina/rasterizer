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
  float at(float px, float py) const {
    return sign * ((px - x) * dy - (py - y) * dx);
  }

  bool covers(float w) const { return w < 0 || (w == 0 && top_left); }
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
                 const std::vector<TriangleRef> &triangles, Image &image) {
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
      for (int x = area_to_test.x0; x < area_to_test.x1; ++x) {
        const float px = x + 0.5f;
        const float w0 = e0.at(px, py);
        const float w1 = e1.at(px, py);
        const float w2 = e2.at(px, py);
        if (e0.covers(w0) && e1.covers(w1) && e2.covers(w2)) {
          float b0 = w0 * inv_area;
          float b1 = w1 * inv_area;
          float b2 = w2 * inv_area;

          float z_inv = v0.inv_z * b0 + v1.inv_z * b1 + v2.inv_z * b2;
          float z = 1.0f / z_inv;

          int pixel_idx = row_idx + x;
          if (z < image.depth[pixel_idx]) {
            image.depth[pixel_idx] = z;

            vector2 uv = (v0.uv * (v0.inv_z * b0) + v1.uv * (v1.inv_z * b1) +
                          v2.uv * (v2.inv_z * b2)) *
                         z;
            vector3 normal =
                (v0.normal * (v0.inv_z * b0) + v1.normal * (v1.inv_z * b1) +
                 v2.normal * (v2.inv_z * b2)) *
                z;

            image.pixels[pixel_idx] = triangle.shader->get_colour(uv, normal);
          }
        }
      }
    }
  }
}

} // namespace

void render_tiles(FrameBuffers &buffers, Image &image, ThreadPool &pool,
                  std::optional<uint32_t> clear_colour) {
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
    render_tile(tile, bins[tile_idx], image);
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
          v1.uv.lerp(v2.uv, t)};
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
      v[j].pos_view = vertex_to_view(mesh.points[i + j], model.transform, cam);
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

Scene create_main_scene() {
  AssetCache cache;
  std::vector<Model> models;
  Model dragon =
      load_object(cache, "objects/dragon.obj", "_no_texture", vector3(80, 255, 200));
  Model cube = load_object(cache, "objects/cube.obj", "textures/grass_block.bmp");
  Model fox = load_object(cache, "objects/fox.obj", "textures/colMap.bytes");
  Model dave = load_object(cache, "objects/dave.obj", "textures/daveTex.bytes");
  Model floor = load_object(cache, "objects/floor.obj", "textures/riciu.bmp");
  Model tree_1 = load_object(cache, "objects/tree.obj", "textures/colMap.bytes");
  Model tree_2 = load_object(cache, "objects/tree.obj", "textures/colMap.bytes");

  dragon.transform = Transform(0, 0, 0, vector3(0, 0, 7), vector3(1, 1, 1));
  cube.transform = Transform(degrees_to_radians(75), degrees_to_radians(20), 0,
                             vector3(7, 0.5, 3));
  fox.transform =
      Transform(0, 0, 0, vector3(0.5, 0, 3), vector3(0.2, 0.2, 0.2));
  dave.transform = Transform(0, 0, 0, vector3(0, 0, 3));
  floor.transform = Transform(0, 0, 0, vector3(0, 0, 5));
  tree_1.transform = Transform(0, 0, 0, vector3(-4, 0, 3));
  tree_2.transform = Transform(0, 0, 0, vector3(4, 0, 7));

  models.push_back(dragon);
  models.push_back(cube);
  models.push_back(fox);
  models.push_back(dave);
  models.push_back(floor);
  models.push_back(tree_1);
  models.push_back(tree_2);

  Scene scene(models, Camera(60.0f, Transform(0, 0, 0, vector3(0, 2, -2))));
  scene.spinning_model = 0; // dragon
  return scene;
}

Scene create_rotation_scene() {
  AssetCache cache;
  std::vector<Model> models;
  Model dragon =
      load_object(cache, "objects/dragon.obj", "_no_texture", vector3(80, 255, 200));
  dragon.transform = Transform(0, 0, 0, vector3(0, 0, 7));
  models.push_back(dragon);
  Scene scene(models, Camera(60.0f, Transform(0, 0, 0, vector3(0, 2, -2))));
  scene.spinning_model = 0; // dragon
  return scene;
}

Scene create_tile_scene() {
  const int GRID_SIZE = 10;      // GRID_SIZE x GRID_SIZE tiles
  const float TILE_SIZE = 10.0f; // floor.obj spans -5..5 on x and z

  AssetCache cache;
  std::vector<Model> models;
  // Load once; copies share the shader (and its texture) via shared_ptr
  Model floor = load_object(cache, "objects/floor.obj", "textures/riciu.bmp");

  float offset = (GRID_SIZE - 1) * TILE_SIZE / 2.0f;
  for (int i = 0; i < GRID_SIZE; ++i) {
    for (int j = 0; j < GRID_SIZE; ++j) {
      Model tile = floor;
      tile.transform = Transform(
          0, 0, 0, vector3(i * TILE_SIZE - offset, 0, j * TILE_SIZE - offset));
      models.push_back(tile);
    }
  }

  return Scene(models, Camera(60.0f, Transform(0, 0, 0, vector3(0, 2, -2))));
}

void render_frame(const Scene &scene, Image &image, FrameBuffers &buffers,
                  ThreadPool &pool, FrameTimes *times) {
  using Clock = std::chrono::steady_clock;
  auto ms = [](Clock::time_point from, Clock::time_point to) {
    return std::chrono::duration<double, std::milli>(to - from).count();
  };

  const auto start = Clock::now();
  buffers.models.resize(scene.models.size());
  for (size_t i = 0; i < scene.models.size(); ++i)
    process_model(scene.models[i], scene.camera, image.width, image.height,
                  buffers.models[i]);
  const auto processed = Clock::now();

  render_tiles(buffers, image, pool, SKY_COLOUR);

  if (times)
    *times = {ms(start, processed), ms(processed, Clock::now())};
}
