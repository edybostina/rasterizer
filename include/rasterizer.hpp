#pragma once

#include "image_creator.hpp"
#include "math.hpp"
#include "object_loader.hpp"
#include "shadow_map.hpp"
#include "thread_pool.hpp"
#include "util.hpp"
#include <algorithm>
#include <fstream>
#include <memory>
#include <optional>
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
    vector3 to_camera; // from the surface to the camera, in world space
};

struct ModelData {
    std::vector<RenderVertex> vertices;
    std::shared_ptr<Shader> shader;
    Transform transform;
};

// A triangle that may touch a tile
struct TriangleRef {
    const RenderVertex *vertices; // the first of its three
    const Shader *shader;
};

// Scratch memory for a frame. Keep one and pass it to every frame, so that the
// buffers are only allocated while they are still growing.
struct FrameBuffers {
    std::vector<ModelData> models;
    std::vector<std::vector<TriangleRef>> bins; // one per tile
    ShadowMap shadows;
};

vector3 world_to_screen(const vector3 &point, const Transform &transform, const Camera &cam,
                        int width, int height);

// What render_tiles needs to test pixels against a shadow map
struct Shadows {
    const ShadowMap *map = nullptr; // no shadows without one
    vector3 camera_position;        // in world space
};

// Draws buffers.models into the image. If a clear colour is given, each tile is
// first reset to it, on the thread that goes on to draw the tile.
void render_tiles(FrameBuffers &buffers, Image &image, ThreadPool &pool,
                  std::optional<uint32_t> clear_colour = std::nullopt,
                  const Shadows &shadows = {});

vector3 vertex_to_view(const vector3 &p, const Transform &transform, const Camera &cam);
vector3 view_to_world(const vector3 &p_view, const Camera &cam);

struct ClipVertex {
  vector3 pos_view;
  vector3 normal_world;
  vector2 uv;
  vector3 to_camera;
};

ClipVertex lerp_clip_vertex(const ClipVertex &v1, const ClipVertex &v2, float t);

// width and height are the size of the image the result will be drawn into
// The vertices in out are replaced.
void process_model(const Model &model, const Camera &cam, int width, int height,
                   ModelData &out);


// Time spent in each stage of render_frame, in milliseconds
struct FrameTimes {
  double shadow = 0;  // drawing the shadow map
  double process = 0; // process_model, over all models
  double render = 0;  // render_tiles, which also clears the image
};

// Clears the image and draws the scene into it. If times is given, it is
// filled in with the time each stage took.
void render_frame(const Scene &scene, Image &image, FrameBuffers &buffers,
                  ThreadPool &pool, FrameTimes *times = nullptr);
