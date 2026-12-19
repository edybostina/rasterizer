#include "helpers.hpp"
#include "util.hpp"

namespace {

int red(uint32_t argb) { return (argb >> 16) & 0xFF; }

// A grey surface, lit by a sun straight above
Shader grey() {
  Shader shader;
  shader.base_color = vector3(128, 128, 128);
  shader.directional_light = vector3(0, 1, 0);
  shader.specular = 0.3f;
  return shader;
}

const vector3 up(0, 1, 0), down(0, -1, 0), side(1, 0, 0);

} // namespace

TEST_CASE("power matches std::pow for whole exponents") {
  for (int exponent : {0, 1, 2, 7, 32, 64, 1000})
    for (float base : {0.0f, 0.3f, 0.97f, 1.0f})
      CHECK(near(power(base, exponent), std::pow(base, exponent), 1e-4f));
}

TEST_CASE("surfaces facing the sun are brighter") {
  Shader shader = grey();
  shader.specular = 0;
  const int lit = red(shader.get_colour({}, up, up));
  const int grazing = red(shader.get_colour({}, side, up));
  const int unlit = red(shader.get_colour({}, down, up));
  CHECK(lit > grazing);
  CHECK(grazing > unlit);
  CHECK(unlit > 0); // ambient light
}

TEST_CASE("the highlight depends on where the camera is") {
  const Shader shader = grey();
  const int mirrored = red(shader.get_colour({}, up, up));
  const int off_angle = red(shader.get_colour({}, up, side));
  CHECK(mirrored > off_angle);
  // and there is none on a surface facing away from the sun
  Shader matte = grey();
  matte.specular = 0;
  CHECK(shader.get_colour({}, down, down) == matte.get_colour({}, down, down));
}

TEST_CASE("bright colours saturate instead of wrapping around") {
  Shader shader = grey();
  shader.base_color = vector3(255, 255, 255);
  shader.specular = 1;
  CHECK(shader.get_colour({}, up, up) == 0xFFFFFFFFu);
}

TEST_CASE("normals stay perpendicular under uneven scale") {
  const Transform stretched(0, 0, 0, vector3(), vector3(4, 1, 1));
  const vector3 tangent = stretched.to_world_point(vector3(1, -1, 0));
  const vector3 normal =
      stretched.transform_normal(vector3(1, 1, 0).normalize());
  CHECK_NEAR(tangent.dot(normal), 0);
}

TEST_CASE("each lane of get_colour4 matches get_colour") {
  Shader shader = grey();
  shader.specular = 0.7f;
  const vector3 normals[4] = {up, side, vector3(0, 0, 0),
                              vector3(0.3f, 0.8f, -0.5f)};
  const vector3 views[4] = {up, vector3(1, 1, 1), side, vector3(0, 2, -3)};
  Vec3x4 n = {}, v = {};
  float4 sunlit = {1.0f, 0.5f, 0.0f, 0.25f};
  for (int i = 0; i < 4; ++i) {
    n.x[i] = normals[i].getX();
    n.y[i] = normals[i].getY();
    n.z[i] = normals[i].getZ();
    v.x[i] = views[i].getX();
    v.y[i] = views[i].getY();
    v.z[i] = views[i].getZ();
  }
  const int4 colours = shader.get_colour4(splat(0), splat(0), n, v, sunlit,
                                          int4{-1, -1, -1, -1});
  for (int i = 0; i < 4; ++i)
    CHECK(static_cast<uint32_t>(colours[i]) ==
          shader.get_colour({}, normals[i], views[i], sunlit[i]));
}
