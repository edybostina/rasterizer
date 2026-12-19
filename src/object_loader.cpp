#include "object_loader.hpp"

namespace {

// Turns an OBJ face index into a position in a list of `count` entries. OBJ
// counts from 1, and negative numbers count back from the end.
int resolve_index(const std::string &text, size_t count,
                  const std::string &where) {
  size_t used = 0;
  long long index = 0;
  try {
    index = std::stoll(text, &used);
  } catch (const std::logic_error &) {
    used = 0; // not a number, or far too large
  }
  if (used == 0 || text.find_first_not_of(" \t\r", used) != std::string::npos)
    throw std::runtime_error(where + ": bad face index \"" + text + "\"");

  const long long size = static_cast<long long>(count);
  const long long position = index < 0 ? size + index : index - 1;
  if (index == 0 || position < 0 || position >= size)
    throw std::runtime_error(where + ": face index " + text + " out of range");
  return static_cast<int>(position);
}

} // namespace

std::vector<std::string> split(std::string s, std::string delimiter) {
  size_t pos_start = 0, pos_end, delim_len = delimiter.length();
  std::string token;
  std::vector<std::string> res;

  while ((pos_end = s.find(delimiter, pos_start)) != std::string::npos) {
    token = s.substr(pos_start, pos_end - pos_start);
    pos_start = pos_end + delim_len;
    res.push_back(token);
  }

  res.push_back(s.substr(pos_start));
  return res;
}

Mesh load_mesh(const std::string &obj) {
  std::vector<vector3> all_points;
  std::vector<vector2> all_uvs;
  std::vector<vector3> all_normals;

  std::vector<vector3> triangle_points;
  std::vector<vector3> triangle_normals;
  std::vector<vector2> triangle_uvs;

  std::ifstream file(obj);
  if (!file.is_open())
    throw std::runtime_error("Failed to open file: " + obj);

  std::string line;
  size_t line_number = 0;
  while (std::getline(file, line)) {
    ++line_number;
    if (line.empty() || line[0] == '#')
      continue;

    if (line.rfind("v ", 0) == 0) {
      float x, y, z;
      if (sscanf(line.c_str(), "v %f %f %f", &x, &y, &z) == 3)
        all_points.emplace_back(x, y, z);
    } else if (line.rfind("vt ", 0) == 0) {
      float u, v;
      if (sscanf(line.c_str(), "vt %f %f", &u, &v) == 2)
        all_uvs.emplace_back(u, v);
    } else if (line.rfind("vn ", 0) == 0) {
      float nx, ny, nz;
      if (sscanf(line.c_str(), "vn %f %f %f", &nx, &ny, &nz) == 3)
        all_normals.emplace_back(nx, ny, nz);
    } else if (line.rfind("f ", 0) == 0) {
      std::vector<std::string> tokens = split(line, " ");
      struct VertexIndices {
        int p = -1, t = -1, n = -1;
      };
      std::vector<VertexIndices> face;

      const std::string where = obj + ":" + std::to_string(line_number);
      for (size_t i = 1; i < tokens.size(); ++i) {
        if (tokens[i].empty() || tokens[i] == "\r")
          continue;
        std::vector<std::string> parts = split(tokens[i], "/");
        VertexIndices vi;
        vi.p = resolve_index(parts[0], all_points.size(), where);
        if (parts.size() >= 2 && !parts[1].empty()) {
          if (all_uvs.empty() && !all_normals.empty() && parts.size() == 2) {
            vi.n = resolve_index(parts[1], all_normals.size(), where);
          } else {
            vi.t = resolve_index(parts[1], all_uvs.size(), where);
          }
        }
        if (parts.size() >= 3 && !parts[2].empty())
          vi.n = resolve_index(parts[2], all_normals.size(), where);
        face.push_back(vi);
      }

      // Triangle fan
      for (size_t i = 1; i + 1 < face.size(); ++i) {
        int idx[3] = {0, (int)i, (int)i + 1};
        for (int k = 0; k < 3; ++k) {
          VertexIndices vi = face[idx[k]];
          triangle_points.push_back(all_points[vi.p]);
          triangle_uvs.push_back(vi.t >= 0 ? all_uvs[vi.t] : vector2(0, 0));
          triangle_normals.push_back(vi.n >= 0 ? all_normals[vi.n]
                                               : vector3(0, 1, 0));
        }
      }
    }
  }

  file.close();
  if (triangle_points.empty())
    throw std::runtime_error("No triangles in mesh file: " + obj);

  float radius = 0;
  for (const vector3 &p : triangle_points)
    radius = std::max(radius, p.magnitude());

  return {std::move(triangle_points), std::move(triangle_normals),
          std::move(triangle_uvs), !all_uvs.empty(), radius};
}

std::shared_ptr<const Mesh> AssetCache::mesh(const std::string &path) {
  auto found = meshes.find(path);
  if (found == meshes.end())
    found =
        meshes.emplace(path, std::make_shared<Mesh>(load_mesh(path))).first;
  return found->second;
}

std::shared_ptr<const Texture> AssetCache::texture(const std::string &path) {
  auto found = textures.find(path);
  if (found == textures.end())
    found = textures.emplace(path, std::make_shared<Texture>(path)).first;
  return found->second;
}

Model load_object(AssetCache &cache, const std::string &obj,
                  const std::string &texture_filename, vector3 base_color) {
  auto mesh = cache.mesh(obj);
  auto shader = std::make_shared<Shader>(cache.texture(texture_filename));
  // Sampling needs both a texture and coordinates, otherwise the colour is used
  shader->has_texture =
      texture_filename != "_no_texture" && mesh->has_texture_coords;
  shader->base_color = base_color;
  return Model(std::move(mesh), Transform(), std::move(shader));
}
