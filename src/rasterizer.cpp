#include "rasterizer.hpp"
#include <atomic>
#include <iostream>
#include <mutex>

const int WIDTH = 1920;
const int HEIGHT = 1080;
const float cam_speed = 30.0f;          // units per second
const float spin_speed = 60.0f;         // degrees per second
const float mouse_sensitivity = 0.001f; // radians per count of mouse motion
// Longest time step, so that a stall does not turn into a huge jump
const float max_frame_time = 0.1f; // seconds
// hardware_concurrency() returns 0 if unknown, which would render nothing
const int NUM_THREADS =
    static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));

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

void render_tile(int start_x, int start_y, int end_x, int end_y,
                 std::vector<ModelData> &models, Image &image) {
  for (auto &model : models) {
    auto &vertices = model.vertices;
    for (size_t i = 0; i < vertices.size(); i += 3) {
      const RenderVertex &v0 = vertices[i];
      const RenderVertex &v1 = vertices[i + 1];
      const RenderVertex &v2 = vertices[i + 2];

      // Bounding box of triangle
      float min_x = std::min(
          {v0.screen_pos.getX(), v1.screen_pos.getX(), v2.screen_pos.getX()});
      float max_x = std::max(
          {v0.screen_pos.getX(), v1.screen_pos.getX(), v2.screen_pos.getX()});
      float min_y = std::min(
          {v0.screen_pos.getY(), v1.screen_pos.getY(), v2.screen_pos.getY()});
      float max_y = std::max(
          {v0.screen_pos.getY(), v1.screen_pos.getY(), v2.screen_pos.getY()});

      // Intersection with tile
      int tri_start_x = std::max(start_x, (int)floorf(min_x));
      int tri_end_x = std::min(end_x, (int)ceilf(max_x));
      int tri_start_y = std::max(start_y, (int)floorf(min_y));
      int tri_end_y = std::min(end_y, (int)ceilf(max_y));

      if (tri_start_x >= tri_end_x || tri_start_y >= tri_end_y)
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

      for (int y = tri_start_y; y < tri_end_y; ++y) {
        const float py = y + 0.5f;
        int row_idx = y * image.width;
        for (int x = tri_start_x; x < tri_end_x; ++x) {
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

              image.pixels[pixel_idx] = model.shader->get_colour(uv, normal);
            }
          }
        }
      }
    }
  }
}

void render_tiles(std::vector<ModelData> &models, Image &image) {
  const int TILE_SIZE = 64;
  int tiles_x = (WIDTH + TILE_SIZE - 1) / TILE_SIZE;
  int tiles_y = (HEIGHT + TILE_SIZE - 1) / TILE_SIZE;
  int total_tiles = tiles_x * tiles_y;

  std::atomic<int> next_tile(0);
  std::vector<std::thread> threads;

  for (int t = 0; t < NUM_THREADS; ++t) {
    threads.emplace_back([&]() {
      int tile_idx;
      while ((tile_idx = next_tile.fetch_add(1)) < total_tiles) {
        int tx = tile_idx % tiles_x;
        int ty = tile_idx / tiles_x;
        int sx = tx * TILE_SIZE;
        int sy = ty * TILE_SIZE;
        int ex = std::min(sx + TILE_SIZE, WIDTH);
        int ey = std::min(sy + TILE_SIZE, HEIGHT);
        render_tile(sx, sy, ex, ey, models, image);
      }
    });
  }

  for (auto &thread : threads)
    thread.join();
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

ModelData process_model(const Model &model, const Camera &cam) {
  ModelData data;
  data.shader = model.shader;
  data.transform = model.transform;

  float clipping_distance = 0.1f;
  float screen_height = tanf(cam.fov / 2.0f) * 2.0f;
  float pixels_per_unit = HEIGHT / screen_height;

  for (size_t i = 0; i + 2 < model.points.size(); i += 3) {
    ClipVertex v[3];
    for (int j = 0; j < 3; ++j) {
      v[j].pos_view = vertex_to_view(model.points[i + j], model.transform, cam);
      v[j].normal_world =
          model.transform.transform_normal(model.normals[i + j]);
      v[j].uv = model.shader->has_texture ? model.texture_coords[i + j]
                                          : vector2(0, 0);
    }

    auto emit_triangle = [&](const ClipVertex &v0, const ClipVertex &v1,
                             const ClipVertex &v2) {
      auto project = [&](const ClipVertex &cv) {
        float ppu_z = pixels_per_unit / cv.pos_view.getZ();
        RenderVertex rv;
        rv.screen_pos = vector3(cv.pos_view.getX() * ppu_z + WIDTH / 2.0f,
                                HEIGHT / 2.0f - cv.pos_view.getY() * ppu_z,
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
  return data;
}

Scene create_main_scene() {
  std::vector<Model> models;
  Model dragon =
      load_object("objects/dragon.obj", "_no_texture", vector3(80, 255, 200));
  Model cube = load_object("objects/cube.obj", "textures/grass_block.bmp");
  Model fox = load_object("objects/fox.obj", "textures/colMap.bytes");
  Model dave = load_object("objects/dave.obj", "textures/daveTex.bytes");
  Model floor = load_object("objects/floor.obj", "textures/riciu.bmp");
  Model tree_1 = load_object("objects/tree.obj", "textures/colMap.bytes");
  Model tree_2 = load_object("objects/tree.obj", "textures/colMap.bytes");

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
  std::vector<Model> models;
  Model dragon =
      load_object("objects/dragon.obj", "_no_texture", vector3(80, 255, 200));
  dragon.transform = Transform(0, 0, 0, vector3(0, 0, 7));
  models.push_back(dragon);
  Scene scene(models, Camera(60.0f, Transform(0, 0, 0, vector3(0, 2, -2))));
  scene.spinning_model = 0; // dragon
  return scene;
}

Scene create_tile_scene() {
  const int GRID_SIZE = 10;      // GRID_SIZE x GRID_SIZE tiles
  const float TILE_SIZE = 10.0f; // floor.obj spans -5..5 on x and z

  std::vector<Model> models;
  // Load once; copies share the shader (and its texture) via shared_ptr
  Model floor = load_object("objects/floor.obj", "textures/riciu.bmp");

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

namespace {

// Calls SDL_Quit on scope exit. Declare it before any other SDL object, so
// that it is destroyed after all of them.
struct SdlSession {
  const bool ok = SDL_Init(SDL_INIT_VIDEO) == 0;
  SdlSession() = default;
  SdlSession(const SdlSession &) = delete;
  SdlSession &operator=(const SdlSession &) = delete;
  ~SdlSession() { SDL_Quit(); }
};

struct SdlDeleter {
  void operator()(SDL_Window *w) const { SDL_DestroyWindow(w); }
  void operator()(SDL_Renderer *r) const { SDL_DestroyRenderer(r); }
  void operator()(SDL_Texture *t) const { SDL_DestroyTexture(t); }
};

template <typename T> using SdlPtr = std::unique_ptr<T, SdlDeleter>;

// Prints what failed along with SDL's reason. Returns false for convenience.
bool sdl_error(const char *what) {
  std::cerr << what << " failed: " << SDL_GetError() << '\n';
  return false;
}

} // namespace

bool real_time_render() {
  Scene scene = create_tile_scene();
  Image image(WIDTH, HEIGHT);

  const SdlSession sdl;
  if (!sdl.ok)
    return sdl_error("SDL_Init");

  const SdlPtr<SDL_Window> window(
      SDL_CreateWindow("Renderer", SDL_WINDOWPOS_CENTERED,
                       SDL_WINDOWPOS_CENTERED, WIDTH, HEIGHT, 0));
  if (!window)
    return sdl_error("SDL_CreateWindow");

  const SdlPtr<SDL_Renderer> renderer(
      SDL_CreateRenderer(window.get(), -1, SDL_RENDERER_ACCELERATED));
  if (!renderer)
    return sdl_error("SDL_CreateRenderer");

  const SdlPtr<SDL_Texture> texture(
      SDL_CreateTexture(renderer.get(), SDL_PIXELFORMAT_ARGB8888,
                        SDL_TEXTUREACCESS_STREAMING, WIDTH, HEIGHT));
  if (!texture)
    return sdl_error("SDL_CreateTexture");

  // Not fatal: everything but mouse look still works without it
  if (SDL_SetRelativeMouseMode(SDL_TRUE) != 0)
    sdl_error("SDL_SetRelativeMouseMode");

  bool running = true;
  SDL_Event e;
  uint32_t sky_color = (255u << 24) | (135 << 16) | (206 << 8) | 235;

  Uint64 last_counter = SDL_GetPerformanceCounter();

  while (running) {
    const Uint64 counter = SDL_GetPerformanceCounter();
    const float elapsed = static_cast<float>(counter - last_counter) /
                          static_cast<float>(SDL_GetPerformanceFrequency());
    const float delta_time = std::min(elapsed, max_frame_time);
    last_counter = counter;

    image.clearDepth();
    image.clearPixels(sky_color);

    int deltaX = 0, deltaY = 0;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_QUIT ||
          (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE))
        running = false;
      else if (e.type == SDL_MOUSEMOTION) {
        deltaX += e.motion.xrel;
        deltaY += e.motion.yrel;
      }
    }

    scene.camera.transform.rotate(-deltaX * mouse_sensitivity,
                                  -deltaY * mouse_sensitivity, 0);
    // Clamp pitch
    if (scene.camera.transform.pitch > pi / 2)
      scene.camera.transform.pitch = pi / 2;
    if (scene.camera.transform.pitch < -pi / 2)
      scene.camera.transform.pitch = -pi / 2;

    scene.camera.transform.update_cache(); // Ensure axes are up to date

    const Uint8 *state = SDL_GetKeyboardState(nullptr);
    vector3 move_dir(0, 0, 0);
    if (state[SDL_SCANCODE_W])
      move_dir = move_dir + scene.camera.transform.cached_base[2];
    if (state[SDL_SCANCODE_S])
      move_dir = move_dir - scene.camera.transform.cached_base[2];
    if (state[SDL_SCANCODE_A])
      move_dir = move_dir - scene.camera.transform.cached_base[0];
    if (state[SDL_SCANCODE_D])
      move_dir = move_dir + scene.camera.transform.cached_base[0];
    if (state[SDL_SCANCODE_SPACE])
      move_dir = move_dir + vector3(0, 1, 0);
    if (state[SDL_SCANCODE_LCTRL])
      move_dir = move_dir - vector3(0, 1, 0);

    if (move_dir.magnitude() > 0)
      scene.camera.transform.position =
          scene.camera.transform.position +
          move_dir.normalize() * (cam_speed * delta_time);

    std::vector<ModelData> processed_models;
    for (auto &m : scene.models)
      processed_models.push_back(process_model(m, scene.camera));

    render_tiles(processed_models, image);

    if (scene.spinning_model >= 0)
      scene.models[scene.spinning_model].transform.rotate(
          degrees_to_radians(spin_speed * delta_time), 0, 0);

    if (SDL_UpdateTexture(texture.get(), nullptr, image.pixels.data(),
                          WIDTH * sizeof(uint32_t)) != 0)
      return sdl_error("SDL_UpdateTexture");
    if (SDL_RenderClear(renderer.get()) != 0)
      return sdl_error("SDL_RenderClear");
    if (SDL_RenderCopy(renderer.get(), texture.get(), nullptr, nullptr) != 0)
      return sdl_error("SDL_RenderCopy");
    SDL_RenderPresent(renderer.get());
  }

  return true;
}
