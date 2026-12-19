#pragma once

#include "image_creator.hpp"
#include "math.hpp"
#include "object_loader.hpp"
#include "thread_pool.hpp"
#include "util.hpp"
#include <algorithm>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

extern const uint32_t SKY_COLOUR;

// Pre-transformed vertex for the rasterizer
struct RenderVertex {
    vector3 screen_pos; // x, y, z (depth)
    vector3 normal;
    vector2 uv;
    float inv_z;
};

struct ModelData {
    std::vector<RenderVertex> vertices;
    std::shared_ptr<Shader> shader;
    Transform transform;
};

vector3 world_to_screen(const vector3 &point, const Transform &transform, const Camera &cam,
                        int width, int height);

void render_tiles(std::vector<ModelData> &models, Image &image,
                  ThreadPool &pool);

vector3 vertex_to_view(const vector3 &p, const Transform &transform, const Camera &cam);
vector3 view_to_world(const vector3 &p_view, const Camera &cam);

struct ClipVertex {
  vector3 pos_view;
  vector3 normal_world;
  vector2 uv;
};

ClipVertex lerp_clip_vertex(const ClipVertex &v1, const ClipVertex &v2, float t);

// width and height are the size of the image the result will be drawn into
ModelData process_model(const Model &model, const Camera &cam, int width,
                        int height);

Scene create_main_scene();
Scene create_rotation_scene();
Scene create_tile_scene();

// Time spent in each stage of render_frame, in milliseconds
struct FrameTimes {
  double clear = 0;
  double process = 0; // process_model, over all models
  double render = 0;  // render_tiles
};

// Clears the image and draws the scene into it. If times is given, it is
// filled in with the time each stage took.
void render_frame(const Scene &scene, Image &image, ThreadPool &pool,
                  FrameTimes *times = nullptr);
