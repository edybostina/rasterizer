#include "app.hpp"
#include "rasterizer.hpp"
#include <SDL2/SDL.h>
#include <algorithm>
#include <iostream>
#include <memory>

namespace {

const float cam_speed = 30.0f;          // units per second
const float spin_speed = 60.0f;         // degrees per second
const float mouse_sensitivity = 0.001f; // radians per count of mouse motion
// Longest time step, so that a stall does not turn into a huge jump
const float max_frame_time = 0.1f; // seconds

} // namespace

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

bool real_time_render(Scene scene, int width, int height, ThreadPool &pool) {
  Image image(width, height);
  FrameBuffers buffers;

  const SdlSession sdl;
  if (!sdl.ok)
    return sdl_error("SDL_Init");

  const SdlPtr<SDL_Window> window(
      SDL_CreateWindow("Renderer", SDL_WINDOWPOS_CENTERED,
                       SDL_WINDOWPOS_CENTERED, width, height, 0));
  if (!window)
    return sdl_error("SDL_CreateWindow");

  const SdlPtr<SDL_Renderer> renderer(
      SDL_CreateRenderer(window.get(), -1, SDL_RENDERER_ACCELERATED));
  if (!renderer)
    return sdl_error("SDL_CreateRenderer");

  const SdlPtr<SDL_Texture> texture(
      SDL_CreateTexture(renderer.get(), SDL_PIXELFORMAT_ARGB8888,
                        SDL_TEXTUREACCESS_STREAMING, width, height));
  if (!texture)
    return sdl_error("SDL_CreateTexture");

  // Not fatal: everything but mouse look still works without it
  if (SDL_SetRelativeMouseMode(SDL_TRUE) != 0)
    sdl_error("SDL_SetRelativeMouseMode");

  bool running = true;
  SDL_Event e;

  Uint64 last_counter = SDL_GetPerformanceCounter();

  while (running) {
    const Uint64 counter = SDL_GetPerformanceCounter();
    const float elapsed = static_cast<float>(counter - last_counter) /
                          static_cast<float>(SDL_GetPerformanceFrequency());
    const float delta_time = std::min(elapsed, max_frame_time);
    last_counter = counter;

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

    render_frame(scene, image, buffers, pool);

    if (scene.spinning_model >= 0)
      scene.models[scene.spinning_model].transform.rotate(
          degrees_to_radians(spin_speed * delta_time), 0, 0);

    if (SDL_UpdateTexture(texture.get(), nullptr, image.pixels.data(),
                          width * sizeof(uint32_t)) != 0)
      return sdl_error("SDL_UpdateTexture");
    if (SDL_RenderClear(renderer.get()) != 0)
      return sdl_error("SDL_RenderClear");
    if (SDL_RenderCopy(renderer.get(), texture.get(), nullptr, nullptr) != 0)
      return sdl_error("SDL_RenderCopy");
    SDL_RenderPresent(renderer.get());
  }

  return true;
}
