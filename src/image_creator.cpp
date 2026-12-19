#include "image_creator.hpp"

namespace {

// BMP header fields are little-endian and mostly not 4-byte aligned, so they
// are written one byte at a time.
void put_u16(unsigned char *dst, uint16_t value)
{
    dst[0] = value & 0xFF;
    dst[1] = (value >> 8) & 0xFF;
}

void put_u32(unsigned char *dst, uint32_t value)
{
    put_u16(dst, value & 0xFFFF);
    put_u16(dst + 2, value >> 16);
}

} // namespace

void write_image_to_file(const Image &image, const std::string &filename)
{
    std::string full_filename = filename + ".bmp";
    uint32_t header_size = 54;                                 // BMP header size
    uint32_t row_size = (image.width * 3 + 3) / 4 * 4;         // 3 bytes per pixel, rows padded to 4 bytes
    uint32_t pixel_data_size = row_size * image.height;
    uint32_t file_size = header_size + pixel_data_size;
    std::vector<unsigned char> bmp_file(file_size);
    unsigned char *bmp_data = bmp_file.data();
    unsigned char *pixel_data = bmp_data + header_size;

    // https://en.wikipedia.org/wiki/BMP_file_format
    // BMP header
    bmp_data[0] = 'B';
    bmp_data[1] = 'M';
    put_u32(bmp_data + 2, file_size);        // file size
    put_u32(bmp_data + 10, header_size);     // offset to pixel data
    put_u32(bmp_data + 14, 40);              // DIB header size
    put_u32(bmp_data + 18, image.width);     // image width
    put_u32(bmp_data + 22, image.height);    // image height
    put_u16(bmp_data + 26, 1);               // number of color planes
    put_u16(bmp_data + 28, 24);              // bits per pixel
    put_u32(bmp_data + 30, 0);               // compression (none)
    put_u32(bmp_data + 34, pixel_data_size); // size of pixel data
    put_u32(bmp_data + 38, 2835);            // horizontal resolution (72 DPI)
    put_u32(bmp_data + 42, 2835);            // vertical resolution (72 DPI)
    put_u32(bmp_data + 46, 0);               // number of colors in palette
    put_u32(bmp_data + 50, 0);               // important colors

    // fill the data
    for (int j = 0; j < image.height; ++j)
    {
        // BMP rows are stored bottom-up, Image rows top-down.
        unsigned char *row = pixel_data + (image.height - 1 - j) * row_size;

        for (int i = 0; i < image.width; ++i)
        {
            uint32_t pixel = image.pixels[get_index(i, j, image.width)];
            // Extract from ARGB8888
            unsigned char r = (pixel >> 16) & 0xFF;
            unsigned char g = (pixel >> 8) & 0xFF;
            unsigned char b = pixel & 0xFF;
            
            row[i * 3 + 0] = b; // BGR format
            row[i * 3 + 1] = g;
            row[i * 3 + 2] = r;
        }
    }

    FILE *file = fopen(full_filename.c_str(), "wb");
    if (!file)
        throw std::runtime_error("Failed to open file for writing: " + full_filename);

    const bool written = fwrite(bmp_data, 1, file_size, file) == file_size;
    // fclose flushes buffered data, so it can fail too
    const bool closed = fclose(file) == 0;
    if (!written || !closed)
        throw std::runtime_error("Failed to write file: " + full_filename);
}
