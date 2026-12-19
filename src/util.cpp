#include "util.hpp"

Texture::Texture(const std::string &filename) : filename(filename) {
  if (filename == "_no_texture") {
    width = 1;
    height = 1;
    pixels.resize(1, vector3(255, 255, 255));
    base_color = vector3(255, 255, 255); // default white color
    return;
  }
  std::string ext = filename.substr(filename.find_last_of(".") + 1);
  if (ext == "bytes")
    from_bytes(filename);
  else if (ext == "bmp")
    from_bmp(filename);
  else
    throw std::runtime_error("Unsupported texture format: " + filename);
}

namespace {

// Reads a little-endian integer of `bytes` bytes at the current position.
uint32_t read_le(std::istream &in, int bytes) {
  uint32_t value = 0;
  for (int i = 0; i < bytes; ++i)
    value |= static_cast<uint32_t>(in.get() & 0xFF) << (8 * i);
  return value;
}

} // namespace

// Loads 24 and 32 bit uncompressed BMPs. pixels[0] is the bottom-left corner.
void Texture::from_bmp(const std::string &filename) {
  std::ifstream file(filename, std::ios::binary);
  if (!file)
    throw std::runtime_error("Failed to open: " + filename);

  if (file.get() != 'B' || file.get() != 'M')
    throw std::runtime_error("Not a BMP file: " + filename);

  file.seekg(10);
  const uint32_t data_offset = read_le(file, 4);
  const uint32_t header_size = read_le(file, 4);
  // The casts reinterpret the stored bits: both dimensions are signed in BMP.
  const int32_t w = static_cast<int32_t>(read_le(file, 4));
  const int32_t h = static_cast<int32_t>(read_le(file, 4));
  file.seekg(28);
  const uint32_t bpp = read_le(file, 2);
  const uint32_t compression = read_le(file, 4);

  if (!file || header_size < 40)
    throw std::runtime_error("Invalid or unsupported BMP header: " + filename);

  // A negative height means the rows are stored top-down.
  const int32_t max_side = 16384;
  if (w <= 0 || w > max_side || h == 0 || h < -max_side || h > max_side)
    throw std::runtime_error("Unsupported BMP dimensions: " + filename);

  if (bpp != 24 && bpp != 32)
    throw std::runtime_error("Only 24 and 32 bit BMPs are supported: " +
                             filename);

  // 32 bit files are often stored as "bitfields" (3). That is only accepted
  // with the channel masks matching the plain BGRA layout read below.
  bool supported = (compression == 0);
  if (compression == 3 && bpp == 32) {
    file.seekg(54);
    const uint32_t red = read_le(file, 4);
    const uint32_t green = read_le(file, 4);
    const uint32_t blue = read_le(file, 4);
    supported = red == 0x00FF0000 && green == 0x0000FF00 && blue == 0x000000FF;
  }
  if (!supported)
    throw std::runtime_error("Unsupported BMP compression: " + filename);

  width = w;
  height = h < 0 ? -h : h;
  pixels.resize(width * height);

  const int pixel_size = bpp / 8;
  const int padding = (4 - (width * pixel_size) % 4) % 4;

  file.seekg(data_offset);
  for (int row = 0; row < height; ++row) {
    const int y = h < 0 ? height - 1 - row : row;
    for (int x = 0; x < width; ++x) {
      unsigned char bgra[4];
      file.read(reinterpret_cast<char *>(bgra), pixel_size);
      pixels[y * width + x] = vector3(bgra[2], bgra[1], bgra[0]);
    }
    file.ignore(padding);
    if (!file)
      throw std::runtime_error("Truncated BMP file: " + filename);
  }
}

void Texture::from_bytes(const std::string &filename) {
  std::ifstream file(filename, std::ios::binary);
  if (!file)
    throw std::runtime_error("Failed to open: " + filename);

  uint16_t w, h;
  file.read(reinterpret_cast<char *>(&w), 2);
  file.read(reinterpret_cast<char *>(&h), 2);
  width = w;
  height = h;
  pixels.resize(width * height);

  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      unsigned char r, g, b;
      file.read(reinterpret_cast<char *>(&r), 1);
      file.read(reinterpret_cast<char *>(&g), 1);
      file.read(reinterpret_cast<char *>(&b), 1);
      pixels[y * width + x] = vector3(r, g, b);
    }
  }
}

Shader::Shader(const std::string &texture_filename,
               const vector3 directional_light)
    : texture(texture_filename), directional_light(directional_light) {
  if (texture.width == 0 || texture.height == 0)
    throw std::runtime_error("Failed to load texture: " + texture_filename);
  has_texture = (texture_filename != "_no_texture");
}

vector3 Transform::transform(const vector3 base[3], const vector3 &p) {
  return vector3(base[0].getX() * p.getX() + base[1].getX() * p.getY() +
                     base[2].getX() * p.getZ(),
                 base[0].getY() * p.getX() + base[1].getY() * p.getY() +
                     base[2].getY() * p.getZ(),
                 base[0].getZ() * p.getX() + base[1].getZ() * p.getY() +
                     base[2].getZ() * p.getZ());
}

void Transform::update_cache() const {
  float cy = cosf(yaw), sy = sinf(yaw);
  float cp = cosf(pitch), sp = sinf(pitch);
  float cr = cosf(roll), sr = sinf(roll);

  vector3 i_yaw(cy, 0, sy);
  vector3 j_yaw(0, 1, 0);
  vector3 k_yaw(-sy, 0, cy);
  vector3 base_yaw[3] = {i_yaw, j_yaw, k_yaw};

  vector3 i_pitch(1, 0, 0);
  vector3 j_pitch(0, cp, -sp);
  vector3 k_pitch(0, sp, cp);

  vector3 i = transform(base_yaw, i_pitch);
  vector3 j = transform(base_yaw, j_pitch);
  vector3 k = transform(base_yaw, k_pitch);
  vector3 base_ip[3] = {i, j, k};

  vector3 i_roll(cr, sr, 0);
  vector3 j_roll(-sr, cr, 0);
  vector3 k_roll(0, 0, 1);

  cached_base[0] = transform(base_ip, i_roll);
  cached_base[1] = transform(base_ip, j_roll);
  cached_base[2] = transform(base_ip, k_roll);

  cached_inverse[0] = vector3(cached_base[0].getX(), cached_base[1].getX(), cached_base[2].getX());
  cached_inverse[1] = vector3(cached_base[0].getY(), cached_base[1].getY(), cached_base[2].getY());
  cached_inverse[2] = vector3(cached_base[0].getZ(), cached_base[1].getZ(), cached_base[2].getZ());

  cache_valid = true;
}
