#include "helpers.hpp"
#include "rasterizer.hpp"
#include <cstring>

namespace {

// With a 90 degree field of view and a 200x200 image, a point in view space
// lands at (100 + 100 x / z, 100 - 100 y / z). The near plane is at z = 0.1.
const int size = 200;
const float near_z = 0.1f;

Camera test_camera() { return Camera(90.0f); }

// Runs one or more triangles through process_model, with the camera at the
// origin so that model, world and view space coincide. Each vertex gets its
// x and z as texture coordinates, to show that attributes are interpolated.
std::vector<RenderVertex> project(const std::vector<vector3> &points) {
  auto shader = std::make_shared<Shader>();
  shader->has_texture = true; // otherwise process_model zeroes the uvs
  std::vector<vector2> uvs;
  for (const vector3 &p : points)
    uvs.emplace_back(p.getX(), p.getZ());
  const std::vector<vector3> normals(points.size(), vector3(0, 0, -1));
  const auto mesh = std::make_shared<Mesh>(Mesh{points, normals, uvs, true});
  const Model model(mesh, Transform(), shader);
  ModelData data;
  process_model(model, test_camera(), size, size, data);
  return data.vertices;
}

bool has_vertex(const std::vector<RenderVertex> &vertices, const vector3 &view) {
  const float x = 100 + 100 * view.getX() / view.getZ();
  const float y = 100 - 100 * view.getY() / view.getZ();
  for (const RenderVertex &v : vertices)
    if (near(v.screen_pos.getX(), x, 1e-2f) &&
        near(v.screen_pos.getY(), y, 1e-2f) &&
        near(v.screen_pos.getZ(), view.getZ()) &&
        near(v.uv.getX(), view.getX()) && near(v.uv.getY(), view.getZ()) &&
        near(v.inv_z, 1 / view.getZ()))
      return true;
  return false;
}

// Twice the signed screen area of triangle number t
float area(const std::vector<RenderVertex> &v, size_t t) {
  const vector3 a = v[3 * t].screen_pos, b = v[3 * t + 1].screen_pos,
                c = v[3 * t + 2].screen_pos;
  return (c.getX() - a.getX()) * (b.getY() - a.getY()) -
         (c.getY() - a.getY()) * (b.getX() - a.getX());
}

} // namespace

TEST_CASE("world_to_screen for known points") {
  const Camera camera = test_camera();
  const Transform identity;
  auto screen = [&](const vector3 &p) {
    return world_to_screen(p, identity, camera, 200, 100);
  };
  CHECK_VEC3(screen(vector3(0, 0, 5)), 100, 50, 5); // centre
  CHECK_VEC3(screen(vector3(1, 1, 2)), 125, 25, 2); // up and to the right
  CHECK_VEC3(screen(vector3(-4, -2, 2)), 0, 100, 2); // bottom left corner
  CHECK_VEC3(screen(vector3(1, 1, 4)), 112.5f, 37.5f, 4); // further, smaller
}

TEST_CASE("world_to_screen follows the model and camera transforms") {
  Camera camera = test_camera();
  camera.transform = Transform(pi / 2, 0, 0, vector3(1, 2, 3)); // facing -x
  const Transform model(0, 0, 0, vector3(-4, 2, 3));
  CHECK_VEC3(world_to_screen(vector3(0, 0, 0), model, camera, 200, 100), 100,
             50, 5);
}

TEST_CASE("triangle in front of the near plane is unchanged") {
  const vector3 a(0, 0, 1), b(0, 1, 1), c(1, 0, 2);
  const auto out = project({a, b, c});
  REQUIRE(out.size() == 3);
  CHECK(has_vertex(out, a));
  CHECK(has_vertex(out, b));
  CHECK(has_vertex(out, c));
}

TEST_CASE("triangle behind the near plane is dropped") {
  CHECK(project({{0, 0, 0.05f}, {0, 1, -1}, {1, 0, 0}}).empty());
}

TEST_CASE("vertex exactly on the near plane counts as inside") {
  CHECK(project({{0, 0, near_z}, {0, 1, near_z}, {1, 0, near_z}}).size() == 3);
}

TEST_CASE("one vertex inside gives one smaller triangle") {
  const vector3 in(0, 0, 1), out1(0, 1, -1), out2(1, 0, -1);
  const auto out = project({in, out1, out2});
  REQUIRE(out.size() == 3);
  // the near plane is 45% of the way from z = 1 to z = -1
  CHECK(has_vertex(out, in));
  CHECK(has_vertex(out, vector3(0, 0.45f, near_z)));
  CHECK(has_vertex(out, vector3(0.45f, 0, near_z)));
}

TEST_CASE("two vertices inside give two triangles") {
  const vector3 in1(0, 0, 1), in2(1, 0, 1), out_v(0, 1, -1);
  const auto out = project({in1, in2, out_v});
  REQUIRE(out.size() == 6);
  CHECK(has_vertex(out, in1));
  CHECK(has_vertex(out, in2));
  CHECK(has_vertex(out, vector3(0, 0.45f, near_z)));
  CHECK(has_vertex(out, vector3(0.55f, 0.45f, near_z)));
}

TEST_CASE("clipping keeps the winding, whichever vertex is outside") {
  const vector3 in(0, 0, 1), side(1, 0, 1), behind(0, 1, -1);
  // unclipped reference with the same orientation as the clipped triangles
  const float expected = area(project({in, side, {0, 1, 1}}), 0);
  const std::vector<std::vector<vector3>> rotations = {
      {in, side, behind}, {side, behind, in}, {behind, in, side}};

  for (const auto &two_inside : rotations) {
    const auto out = project(two_inside);
    REQUIRE(out.size() == 6);
    CHECK(area(out, 0) * expected > 0);
    CHECK(area(out, 1) * expected > 0);
  }
  for (const std::vector<vector3> &one_inside :
       {std::vector<vector3>{in, {1, 0, -1}, behind},
        std::vector<vector3>{{1, 0, -1}, behind, in},
        std::vector<vector3>{behind, in, {1, 0, -1}}}) {
    const auto out = project(one_inside);
    REQUIRE(out.size() == 3);
    CHECK(area(out, 0) * expected > 0);
  }
}

TEST_CASE("neighbours get bit-identical vertices on a clipped shared edge") {
  // The fill rule relies on this to leave no cracks. The shared edge runs from
  // a to b: the first triangle keeps one vertex, the second keeps two.
  const vector3 a(0.3f, 0.7f, 1.3f), b(-0.9f, 0.2f, -0.6f);
  const auto first = project({a, b, {-1.0f, 0.4f, -0.8f}});
  const auto second = project({b, a, {1.1f, -0.3f, 0.9f}});

  int matches = 0;
  for (const RenderVertex &p : first)
    for (const RenderVertex &q : second)
      if (p.screen_pos.getZ() == doctest::Approx(near_z) &&
          std::memcmp(&p.screen_pos, &q.screen_pos, sizeof(vector3)) == 0)
        ++matches;
  CHECK(matches >= 1);
}

namespace {

// Draws one triangle, given in screen coordinates, over several tiles and
// returns the number of pixels it covered
int covered(vector2 a, vector2 b, vector2 c) {
  ModelData model;
  model.shader = std::make_shared<Shader>();
  for (const vector2 &p : {a, b, c})
    model.vertices.push_back({vector3(p.getX(), p.getY(), 1), vector3(0, 1, 0),
                              vector2(0, 0), 1.0f, vector3()});
  FrameBuffers buffers;
  buffers.models = {model};
  Image image(200, 150); // not a whole number of tiles
  ThreadPool pool(2);
  render_tiles(buffers, image, pool);
  int count = 0;
  for (uint32_t pixel : image.pixels)
    count += pixel != 0;
  return count;
}

} // namespace

TEST_CASE("tile binning finds every tile a triangle touches") {
  // far larger than the screen, including coordinates that do not fit an int
  CHECK(covered({-500, -500}, {1000, -500}, {-500, 1000}) == 200 * 150);
  CHECK(covered({-1e12f, -1e12f}, {3e12f, -1e12f}, {-1e12f, 3e12f}) ==
        200 * 150);
  // the rectangle halves on either side of a tile boundary
  CHECK(covered({60, 60}, {68, 60}, {68, 68}) +
            covered({60, 60}, {68, 68}, {60, 68}) ==
        64);
  // entirely off each side of the screen
  CHECK(covered({-50, 10}, {-10, 10}, {-10, 50}) == 0);
  CHECK(covered({210, 10}, {250, 10}, {250, 50}) == 0);
  CHECK(covered({10, -50}, {50, -50}, {50, -10}) == 0);
  CHECK(covered({10, 160}, {50, 160}, {50, 200}) == 0);
}

TEST_CASE("render_frame clears everything left from the previous frame") {
  ThreadPool pool(3);
  FrameBuffers buffers;
  Image image(200, 150);
  std::fill(image.pixels.begin(), image.pixels.end(), 0x12345678u);
  std::fill(image.depth.begin(), image.depth.end(), 0.0f);

  render_frame(Scene(), image, buffers, pool); // nothing but the sky

  for (size_t i = 0; i < image.pixels.size(); ++i) {
    REQUIRE(image.pixels[i] == SKY_COLOUR);
    REQUIRE(image.depth[i] == std::numeric_limits<float>::max());
  }
}
