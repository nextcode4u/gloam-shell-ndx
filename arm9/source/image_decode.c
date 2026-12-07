/* Bounded PNG/JPEG decoding with optional cooperative progress checkpoints. */
#include "image_job.h"
#define STBI_JPEG_PROGRESS() image_decode_checkpoint()
#define STBI_JPEG_CANCELLED() image_decode_cancelled()
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_SUPPORT_ZLIB
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define EMBEDDED_JPEG_LIMIT 768
#define STBI_MAX_DIMENSIONS EMBEDDED_JPEG_LIMIT
#include "image_decode.h"
#include "lodepng.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "stb_image.h"
#pragma GCC diagnostic pop
#include <stdlib.h>
#include <string.h>

/* Fixed-output zlib decoding for prepared splash frames. stb never grows this
 * buffer; verify the stream's Adler checksum as well as its exact output size. */
bool image_decode_zlib(unsigned char *out, size_t size, const unsigned char *data, size_t bytes)
{
    if (!out || !data || !size || size > 512u * 1024 || bytes < 6 || bytes > size + 1024)
        return false;
    if (stbi_zlib_decode_buffer((char *)out, (int)size, (const char *)data, (int)bytes) !=
        (int)size)
        return false;
    unsigned a = 1, b = 0;
    for (size_t start = 0; start < size;) {
        size_t end = start + 5552 < size ? start + 5552 : size;
        while (start < end) {
            a += out[start++];
            b += a;
        }
        a %= 65521;
        b %= 65521;
    }
    const unsigned char *sum = data + bytes - 4;
    uint32_t expected =
        (uint32_t)sum[0] << 24 | (uint32_t)sum[1] << 16 | (uint32_t)sum[2] << 8 | sum[3];
    return (b << 16 | a) == expected;
}

bool image_decode_zlib_frame(unsigned char *out, size_t size, const unsigned char *data,
                             size_t bytes)
{
    return size <= 256u * 192 * 2 && image_decode_zlib(out, size, data, bytes);
}

static uint16_t rgb(unsigned r, unsigned g, unsigned b)
{
    return 0x8000 | (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10);
}
static unsigned char *decode_rgba(const unsigned char *data, size_t size, unsigned *out_width,
                                  unsigned *out_height)
{
    if (!data || size < 24 || size > 1024 * 1024)
        return NULL;
    unsigned char *rgba = NULL;
    unsigned width = 0, height = 0;
    if (!memcmp(data, "\x89PNG\r\n\x1a\n", 8)) {
        width = ((unsigned)data[16] << 24) | ((unsigned)data[17] << 16) |
                ((unsigned)data[18] << 8) | data[19];
        height = ((unsigned)data[20] << 24) | ((unsigned)data[21] << 16) |
                 ((unsigned)data[22] << 8) | data[23];
        if (!width || !height || width > 512 || height > 512 ||
            lodepng_decode32(&rgba, &width, &height, data, size)) {
            free(rgba);
            return NULL;
        }
    } else if (data[0] == 0xFF && data[1] == 0xD8) {
        int w, h, channels;
        if (!stbi_info_from_memory(data, (int)size, &w, &h, &channels) || w < 1 || h < 1 ||
            w > 512 || h > 512)
            return NULL;
        rgba = stbi_load_from_memory(data, (int)size, &w, &h, &channels, 4);
        if (!rgba)
            return NULL;
        width = (unsigned)w;
        height = (unsigned)h;
    } else
        return NULL;
    *out_width = width;
    *out_height = height;
    return rgba;
}
bool image_decode_material(uint8_t shades[256 * 192 / 2], const unsigned char *data, size_t size)
{
    static const unsigned char dimensions[] = {0, 0, 1, 0, 0, 0, 0, 192};
    if (!shades || !data || size < 24 || size > 256 * 1024 ||
        memcmp(data, "\x89PNG\r\n\x1a\n", 8) || memcmp(data + 16, dimensions, sizeof dimensions))
        return false;
    unsigned width, height;
    unsigned char *rgba = decode_rgba(data, size, &width, &height);
    if (!rgba)
        return false;
    bool valid = width == 256 && height == 192;
    for (unsigned i = 0; valid && i < 256 * 192; i += 2) {
        if (!(i % 256)) {
            image_decode_checkpoint();
            if (image_decode_cancelled()) {
                valid = false;
                break;
            }
        }
        unsigned pair = 0;
        for (unsigned half = 0; half < 2; half++) {
            const unsigned char *pixel = rgba + (i + half) * 4;
            valid &= pixel[3] == 255;
            unsigned luminance = (77u * pixel[0] + 150u * pixel[1] + 29u * pixel[2]) >> 8;
            pair |= (luminance >> 4) << (half * 4);
        }
        shades[i / 2] = pair;
    }
    free(rgba);
    return valid;
}

bool image_decode_icon(uint16_t pixels[32 * 32], const unsigned char *data, size_t size)
{
    return image_decode_component(pixels, NULL, data, size);
}

bool image_decode_component(uint16_t pixels[32 * 32], uint8_t coverage[256],
                            const unsigned char *data, size_t size)
{
    static const unsigned char dimensions[] = {0, 0, 0, 32, 0, 0, 0, 32};
    if (!data || size < 24 || size > 65536 || memcmp(data, "\x89PNG\r\n\x1a\n", 8) ||
        memcmp(data + 16, dimensions, sizeof dimensions))
        return false;
    unsigned width, height;
    unsigned char *rgba = decode_rgba(data, size, &width, &height);
    if (!rgba)
        return false;
    if (coverage)
        memset(coverage, 0, 256);
    for (int i = 0; i < 32 * 32; i++) {
        unsigned char *pixel = rgba + i * 4;
        unsigned alpha = coverage ? (pixel[3] * 3u + 127) / 255 : pixel[3] < 128 ? 0 : 3;
        pixels[i] = alpha ? rgb(pixel[0], pixel[1], pixel[2]) : 0;
        if (coverage)
            coverage[i / 4] |= alpha << ((i % 4) * 2);
    }
    stbi_image_free(rgba);
    return true;
}

static void artwork_dimensions(unsigned width, unsigned height, int *out_width, int *out_height)
{
    int scaled_width = 96, scaled_height = (int)(height * 96 / width);
    if (scaled_height > 104) {
        scaled_height = 104;
        scaled_width = (int)(width * 104 / height);
    }
    if (scaled_width < 1)
        scaled_width = 1;
    if (scaled_height < 1)
        scaled_height = 1;
    *out_width = scaled_width;
    *out_height = scaled_height;
}

/* stb's component decoder is shared with the ordinary JPEG path. Sample only
 * the rows and pixels the thumbnail needs, with the same chroma interpolation.
 * No source-size RGB(A) image is allocated for a music cover. */
static bool jpeg_artwork_pixels(Artwork *artwork, stbi__jpeg *jpeg)
{
    stbi__context *image = jpeg->s;
    int width, height;
    artwork_dimensions(image->img_x, image->img_y, &width, &height);
    unsigned short columns[96];
    stbi_uc scratch[EMBEDDED_JPEG_LIMIT + 3];
    stbi_uc samples[3][96], rgb_row[96 * 3 + 1];
    bool rgb_source =
        image->img_n == 3 && (jpeg->rgb == 3 || (jpeg->app14_color_transform == 0 && !jpeg->jfif));
    for (int x = 0; x < width; x++)
        columns[x] = x * image->img_x / width;
    for (int y = 0; y < height; y++) {
        image_decode_checkpoint();
        if (image_job_cancelled())
            return false;
        int source_y = y * image->img_y / height;
        for (int c = 0; c < image->img_n; c++) {
            int h = jpeg->img_h_max / jpeg->img_comp[c].h;
            int v = jpeg->img_v_max / jpeg->img_comp[c].v;
            int phase = source_y + v / 2;
            int far_row = phase / v - 1, near_row = phase / v;
            int last_row = jpeg->img_comp[c].y - 1;
            if (far_row < 0)
                far_row = 0;
            if (near_row > last_row)
                near_row = last_row;
            if (phase % v < v / 2) {
                int swap = far_row;
                far_row = near_row;
                near_row = swap;
            }
            int stride = jpeg->img_comp[c].w2;
            stbi_uc *near = jpeg->img_comp[c].data + near_row * stride;
            stbi_uc *far = jpeg->img_comp[c].data + far_row * stride;
            int low_width = jpeg->img_comp[c].x;
            resample_row_func resample = resample_row_1;
            if (h == 1 && v == 2)
                resample = stbi__resample_row_v_2;
            else if (h == 2 && v == 1)
                resample = stbi__resample_row_h_2;
            else if (h == 2 && v == 2)
                resample = jpeg->resample_row_hv_2_kernel;
            else if (h != 1 || v != 1)
                resample = stbi__resample_row_generic;
            const stbi_uc *row = resample(scratch, near, far, low_width, h);
            for (int x = 0; x < width; x++)
                samples[c][x] = row[columns[x]];
        }
        if (image->img_n == 3 && !rgb_source)
            jpeg->YCbCr_to_RGB_kernel(rgb_row, samples[0], samples[1], samples[2], width, 3);
        for (int x = 0; x < width; x++) {
            unsigned r = samples[0][x], g = r, b = r;
            if (image->img_n == 3) {
                r = rgb_source ? samples[0][x] : rgb_row[3 * x];
                g = rgb_source ? samples[1][x] : rgb_row[3 * x + 1];
                b = rgb_source ? samples[2][x] : rgb_row[3 * x + 2];
            }
            artwork->pixels[y * width + x] = rgb(r, g, b);
        }
    }
    artwork->width = width;
    artwork->height = height;
    artwork->ready = true;
    return true;
}

bool image_decode_album_cover(Artwork *artwork, const unsigned char *data, size_t size)
{
    if (size < 24 || size > 1024 * 1024 || data[0] != 0xff || data[1] != 0xd8)
        return image_decode(artwork, data, size);

    stbi__context image;
    stbi__start_mem(&image, data, (int)size);
    stbi__jpeg *jpeg = calloc(1, sizeof *jpeg);
    if (!jpeg)
        return false;
    jpeg->s = &image;
    stbi__setup_jpeg(jpeg);
    if (!stbi__decode_jpeg_header(jpeg, STBI__SCAN_header)) {
        free(jpeg);
        return false;
    }
    /* Progressive JPEGs retain coefficient planes. Keep their existing limit,
     * and let the ordinary path handle rare four-component covers unchanged. */
    bool ordinary = jpeg->progressive || image.img_n == 4;
    if (ordinary) {
        free(jpeg);
        return image_decode(artwork, data, size);
    }
    /* The header-only pass allocated no planes. Reset metadata before decode. */
    stbi__start_mem(&image, data, (int)size);
    memset(jpeg, 0, sizeof *jpeg);
    jpeg->s = &image;
    stbi__setup_jpeg(jpeg);
    bool ready = stbi__decode_jpeg_image(jpeg) && !image_job_cancelled() &&
                 jpeg_artwork_pixels(artwork, jpeg);
    stbi__cleanup_jpeg(jpeg);
    free(jpeg);
    return ready;
}

bool image_decode(Artwork *artwork, const unsigned char *data, size_t size)
{
    unsigned width, height;
    unsigned char *rgba = decode_rgba(data, size, &width, &height);
    if (!rgba || image_job_cancelled()) {
        stbi_image_free(rgba);
        return false;
    }
    int scaled_width, scaled_height;
    artwork_dimensions(width, height, &scaled_width, &scaled_height);
    for (int y = 0; y < scaled_height; y++) {
        image_decode_checkpoint();
        if (image_job_cancelled()) {
            stbi_image_free(rgba);
            return false;
        }
        for (int x = 0; x < scaled_width; x++) {
            const unsigned char *pixel =
                rgba + 4 * ((y * height / scaled_height) * width + x * width / scaled_width);
            unsigned a = pixel[3];
            artwork->pixels[y * scaled_width + x] =
                rgb((pixel[0] * a + 19 * (255 - a)) / 255, (pixel[1] * a + 24 * (255 - a)) / 255,
                    (pixel[2] * a + 34 * (255 - a)) / 255);
        }
    }
    stbi_image_free(rgba); /* Both configured decoders use malloc/free. */
    artwork->width = scaled_width;
    artwork->height = scaled_height;
    artwork->ready = true;
    return true;
}

bool image_decode_surface(uint16_t pixels[256 * 192], const unsigned char *data, size_t size,
                          unsigned opacity)
{
    static const unsigned char dimensions[] = {0, 0, 1, 0, 0, 0, 0, 192};
    if (!pixels || !data || size < 24 || size > 256 * 1024 || opacity > 100 ||
        memcmp(data, "\x89PNG\r\n\x1a\n", 8) || memcmp(data + 16, dimensions, sizeof dimensions))
        return false;
    unsigned width, height;
    unsigned char *rgba = decode_rgba(data, size, &width, &height);
    if (!rgba)
        return false;
    for (unsigned i = 0; i < 256 * 192; i++) {
        if (!(i % 256)) {
            image_decode_checkpoint();
            if (image_decode_cancelled()) {
                stbi_image_free(rgba);
                return false;
            }
        }
        const unsigned char *pixel = rgba + i * 4;
        unsigned alpha = pixel[3] * opacity;
        if (!alpha)
            continue;
        unsigned color = 0x8000;
        for (unsigned channel = 0; channel < 3; channel++) {
            unsigned shift = channel * 5;
            color |= (((pixel[channel] >> 3) * alpha +
                       ((pixels[i] >> shift) & 31) * (25500 - alpha) + 12750) /
                      25500)
                     << shift;
        }
        pixels[i] = color;
    }
    stbi_image_free(rgba);
    return true;
}

bool image_decode_background(uint16_t pixels[256 * 192], const unsigned char *data, size_t size,
                             uint16_t matte, unsigned strength)
{
    if (!pixels || strength > 100)
        return false;
    unsigned width, height;
    unsigned char *rgba = decode_rgba(data, size, &width, &height);
    if (!rgba)
        return false;
    unsigned crop_width = width, crop_height = height;
    if (width * 192 > height * 256)
        crop_width = height * 256 / 192;
    else
        crop_height = width * 192 / 256;
    if (!crop_width)
        crop_width = 1;
    if (!crop_height)
        crop_height = 1;
    unsigned origin_x = (width - crop_width) / 2, origin_y = (height - crop_height) / 2;
    unsigned bg[3] = {(matte & 31) * 255 / 31, ((matte >> 5) & 31) * 255 / 31,
                      ((matte >> 10) & 31) * 255 / 31};
    for (unsigned y = 0; y < 192; y++) {
        image_decode_checkpoint();
        if (image_decode_cancelled()) {
            stbi_image_free(rgba);
            return false;
        }
        for (unsigned x = 0; x < 256; x++) {
            const unsigned char *pixel = rgba + 4 * ((origin_y + y * crop_height / 192) * width +
                                                     origin_x + x * crop_width / 256);
            unsigned alpha = pixel[3] * strength;
            unsigned r = (pixel[0] * alpha + bg[0] * (25500 - alpha)) / 25500;
            unsigned g = (pixel[1] * alpha + bg[1] * (25500 - alpha)) / 25500;
            unsigned b = (pixel[2] * alpha + bg[2] * (25500 - alpha)) / 25500;
            pixels[y * 256 + x] = rgb(r, g, b);
        }
    }
    stbi_image_free(rgba);
    return true;
}
