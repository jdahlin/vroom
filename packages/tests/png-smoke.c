/* Linked against the vcpkg-built libpng (and its zlib): write a small RGB image to memory, read it back, compare. */
#include <png.h>
#include <stdio.h>
#include <string.h>

struct Buffer {
    unsigned char data[65536];
    size_t size, pos;
};

static void write_data(png_structp png, png_bytep bytes, size_t n)
{
    struct Buffer *b = png_get_io_ptr(png);
    memcpy(b->data + b->size, bytes, n);
    b->size += n;
}

static void flush_data(png_structp png) { (void)png; }

static void read_data(png_structp png, png_bytep bytes, size_t n)
{
    struct Buffer *b = png_get_io_ptr(png);
    memcpy(bytes, b->data + b->pos, n);
    b->pos += n;
}

int main(void)
{
    enum { W = 16, H = 16 };
    static struct Buffer buf;
    unsigned char image[H][W * 3], back[H][W * 3];
    png_bytep rows[H];
    png_structp png;
    png_infop info;

    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W * 3; x++)
            image[y][x] = (unsigned char)(x * 3 + y * 11);
        rows[y] = image[y];
    }
    png = png_create_write_struct(PNG_LIBPNG_VER_STRING, 0, 0, 0);
    info = png_create_info_struct(png);
    png_set_write_fn(png, &buf, write_data, flush_data);
    png_set_IHDR(png, info, W, H, 8, PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT,
                 PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);
    png_write_image(png, rows);
    png_write_end(png, 0);
    png_destroy_write_struct(&png, &info);
    if (png_sig_cmp(buf.data, 0, 8))
        return 1;

    png = png_create_read_struct(PNG_LIBPNG_VER_STRING, 0, 0, 0);
    info = png_create_info_struct(png);
    png_set_read_fn(png, &buf, read_data);
    png_read_info(png, info);
    if (png_get_image_width(png, info) != W || png_get_image_height(png, info) != H)
        return 1;
    for (int y = 0; y < H; y++)
        rows[y] = back[y];
    png_read_image(png, rows);
    png_destroy_read_struct(&png, &info, 0);
    if (memcmp(image, back, sizeof image))
        return 1;
    printf("png %s ok size=%zu\n", PNG_LIBPNG_VER_STRING, buf.size);
    return 0;
}
