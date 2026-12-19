#pragma once

#include <string>
#include <vector>
#include <memory>
#include <list>
#include <fstream>
#include <stdexcept>
#include <iostream>
#include <cstdint>
#include "math.hpp"
#include "simd.hpp"

// ==================== Image Class ====================
class Image
{
public:
    int width, height;
    std::vector<uint32_t> pixels;
    std::vector<float> depth;

    Image(int width = 0, int height = 0) : width(width), height(height)
    {
        pixels.resize(width * height, 0);
        depth.resize(width * height, std::numeric_limits<float>::max());
    }

    // Resets colour and depth in the pixels [x0, x1) x [y0, y1)
    inline void clear(int x0, int y0, int x1, int y1, uint32_t color)
    {
        for (int y = y0; y < y1; ++y)
        {
            const int row = y * width;
            std::fill(pixels.begin() + row + x0, pixels.begin() + row + x1, color);
            std::fill(depth.begin() + row + x0, depth.begin() + row + x1,
                      std::numeric_limits<float>::max());
        }
    }
};

// ==================== Texture Class ====================
class Texture
{
public:
    std::string filename;
    std::vector<vector3> pixels; // Internal texture storage as float vectors for easier blending
    int width, height;
    
    Texture(const std::string &filename);

    void from_bmp(const std::string &filename);
    void from_bytes(const std::string &filename);

    inline vector3 get_color(float u, float v) const
    {
        u = clamp(u, 0.0f, 1.0f);
        v = clamp(v, 0.0f, 1.0f);
        int x = static_cast<int>(u * (width - 1));
        int y = static_cast<int>(v * (height - 1));
        return pixels[y * width + x];
    }
};

// Unit vector towards the sun: above, to the right and on the camera's side of
// the default view. Shading and shadows both use it.
inline const vector3 default_sun = vector3(0.4f, 0.8f, -0.45f).normalize();

// ==================== Shader Class ====================
class Shader
{
public:
    std::shared_ptr<const Texture> texture; // may be shared between shaders
    vector3 base_color = vector3(255, 255, 255); // used without a texture
    vector3 directional_light = default_sun;
    float specular = 0.0f;   // strength of the highlight, 0 (matte) to 1
    int shininess = 32;      // higher gives a smaller, sharper highlight
    bool has_texture = false;

    // Without an argument, a plain white shader
    explicit Shader(std::shared_ptr<const Texture> texture = std::make_shared<Texture>("_no_texture"));

    // Colour of one surface point as packed ARGB8888. to_camera points from the
    // surface to the camera. Neither vector needs unit length. sunlit is the
    // share of direct sunlight that is not blocked, 0 to 1.
    inline uint32_t get_colour(const vector2 &uv, const vector3 &normal, const vector3 &to_camera,
                               float sunlit = 1.0f) const
    {
        const Vec3x4 n = {splat(normal.getX()), splat(normal.getY()), splat(normal.getZ())};
        const Vec3x4 v = {splat(to_camera.getX()), splat(to_camera.getY()), splat(to_camera.getZ())};
        const int4 first_lane = {-1, 0, 0, 0};
        return static_cast<uint32_t>(
            get_colour4(splat(uv.getX()), splat(uv.getY()), n, v, splat(sunlit), first_lane)[0]);
    }

    // As get_colour, for four points. Only lanes set in active are meaningful.
    // Hemisphere ambient, Lambert diffuse and Blinn-Phong specular.
    inline int4 get_colour4(float4 u, float4 v, Vec3x4 normal, const Vec3x4 &to_camera,
                            float4 sunlit, int4 active) const
    {
        normal = normal.normalize();

        Vec3x4 albedo = {splat(base_color.getX()), splat(base_color.getY()), splat(base_color.getZ())};
        if (has_texture)
        {
            // Each lane reads its own texel. Inactive lanes may hold anything, so
            // they must not be used as an index.
            u = select(active, u, splat(0));
            v = select(active, v, splat(0));
            u = max4(splat(0), min4(u, splat(1)));
            v = max4(splat(0), min4(v, splat(1)));
            const int4 x = to_int4(u * static_cast<float>(texture->width - 1));
            const int4 y = to_int4(v * static_cast<float>(texture->height - 1));
            for (int i = 0; i < 4; ++i)
            {
                if (!active[i])
                    continue;
                const vector3 &texel = texture->pixels[y[i] * texture->width + x[i]];
                albedo.x[i] = texel.getX();
                albedo.y[i] = texel.getY();
                albedo.z[i] = texel.getZ();
            }
        }

        // Light adds up linearly but colours are stored gamma encoded, so
        // decode, light, then encode. Squaring approximates the sRGB curve.
        const float4 r = albedo.x * albedo.x / (255.0f * 255.0f);
        const float4 g = albedo.y * albedo.y / (255.0f * 255.0f);
        const float4 b = albedo.z * albedo.z / (255.0f * 255.0f);

        // Ambient: bluish light from the sky above, warm bounce from below
        const vector3 ground(0.16f, 0.13f, 0.10f);
        const vector3 sky(0.30f, 0.37f, 0.48f);
        const float4 up = normal.y * 0.5f + 0.5f;

        const vector3 sun(1.0f, 0.93f, 0.82f);
        const Vec3x4 to_sun = {splat(directional_light.getX()), splat(directional_light.getY()),
                               splat(directional_light.getZ())};
        const float4 diffuse = max4(splat(0), normal.dot(to_sun)) * sunlit;

        const float4 light_r = ground.getX() + (sky.getX() - ground.getX()) * up + sun.getX() * diffuse;
        const float4 light_g = ground.getY() + (sky.getY() - ground.getY()) * up + sun.getY() * diffuse;
        const float4 light_b = ground.getZ() + (sky.getZ() - ground.getZ()) * up + sun.getZ() * diffuse;

        // No highlight on surfaces that face away from the sun
        float4 highlight = splat(0);
        const int4 shiny = (diffuse > 0.0f) & active;
        if (specular > 0.0f && any(shiny))
        {
            const Vec3x4 view = to_camera.normalize();
            const Vec3x4 halfway =
                Vec3x4{to_sun.x + view.x, to_sun.y + view.y, to_sun.z + view.z}.normalize();
            float4 base = max4(splat(0), normal.dot(halfway));
            float4 powered = splat(1);
            for (int exponent = shininess; exponent > 0; exponent /= 2)
            {
                if (exponent % 2)
                    powered *= base;
                base *= base;
            }
            highlight = select(shiny, sunlit * specular * powered, splat(0));
        }

        auto encode = [](float4 linear) {
            return to_int4(sqrt4(max4(splat(0), min4(linear, splat(1)))) * 255.0f + 0.5f);
        };
        const int4 red = encode(r * light_r + sun.getX() * highlight);
        const int4 green = encode(g * light_g + sun.getY() * highlight);
        const int4 blue = encode(b * light_b + sun.getZ() * highlight);

        // Return packed ARGB8888
        const int4 alpha = to_int4(splat(0)) + static_cast<int32_t>(0xFF000000u);
        return alpha | (red << 16) | (green << 8) | blue;
    }
};

// ==================== Transform Class ====================
class Transform
{
public:
    float yaw, pitch, roll;
    vector3 position;
    vector3 scale;

    mutable bool cache_valid = false;
    mutable vector3 cached_base[3];
    mutable vector3 cached_inverse[3];

    Transform(float yaw = 0, float pitch = 0, float roll = 0, vector3 position = vector3(0, 0, 0), vector3 scale = vector3(1, 1, 1))
        : yaw(yaw), pitch(pitch), roll(roll), position(position), scale(scale) {}

    static vector3 transform(const vector3 base[3], const vector3 &p);
    void update_cache() const;

    inline vector3 to_world_point(const vector3 &p) const
    {
        if (!cache_valid) update_cache();
        vector3 scaled_base[3] = {
            cached_base[0] * scale.getX(),
            cached_base[1] * scale.getY(),
            cached_base[2] * scale.getZ()
        };
        return transform(scaled_base, p) + position;
    }

    inline vector3 to_local_point(const vector3 &p) const
    {
        if (!cache_valid) update_cache();
        vector3 local_point = p - position;
        local_point = transform(cached_inverse, local_point);
        return vector3(local_point.getX() / scale.getX(),
                       local_point.getY() / scale.getY(),
                       local_point.getZ() / scale.getZ());
    }

    void set_rotation(float new_yaw, float new_pitch, float new_roll)
    {
        yaw = new_yaw;
        pitch = new_pitch;
        roll = new_roll;
        cache_valid = false;
    }

    void rotate(float delta_yaw, float delta_pitch, float delta_roll)
    {
        yaw += delta_yaw;
        pitch += delta_pitch;
        roll += delta_roll;
        cache_valid = false;
    }

    inline vector3 transform_normal(const vector3 &n) const
    {
        if (!cache_valid) update_cache();
        // Normals scale by the inverse, to stay perpendicular to the surface
        const vector3 scaled(n.getX() / scale.getX(), n.getY() / scale.getY(),
                             n.getZ() / scale.getZ());
        return transform(cached_base, scaled).normalize();
    }
};

// ==================== Mesh Class ====================
// Triangle soup: three entries per triangle in each vector
struct Mesh
{
    std::vector<vector3> points;
    std::vector<vector3> normals;
    std::vector<vector2> texture_coords;
    bool has_texture_coords = false; // the file had some
    float radius = 0; // distance of the furthest point from the origin
};

// =| Model Class =|
class Model
{
public:
    std::shared_ptr<const Mesh> mesh; // may be shared between models
    Transform transform;
    std::shared_ptr<Shader> shader;

    Model(std::shared_ptr<const Mesh> mesh,
          const Transform &transform,
          std::shared_ptr<Shader> shader)
        : mesh(std::move(mesh)), transform(transform), shader(std::move(shader)) {}
};

// ==================== Camera Class ====================
class Camera
{
public:
    float fov;
    Transform transform;

    Camera(float fov = 60.0f, const Transform &transform = Transform())
        : fov(degrees_to_radians(fov)), transform(transform) {}
};

// ==================== Scene Class ====================
class Scene
{
public:
    std::vector<Model> models;
    Camera camera;
    int spinning_model = -1; // index of the model to rotate each frame, -1 for none

    Scene(const std::vector<Model> &models = {},
          const Camera &camera = Camera())
        : models(models), camera(camera) {}

    void addModel(const Model &model)
    {
        models.push_back(model);
    }

    void setCamera(const Camera &cam)
    {
        camera = cam;
    }
};