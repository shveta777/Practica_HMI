// Выводит графику и фото на дисплей, запускает видео через FFmpeg.

#include "display.h"

#include <cerrno>
#include <new>
#include <fcntl.h>
#include <linux/kd.h>
#include <setjmp.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <jpeglib.h>

extern char **environ;

struct JpegReader
{
    struct jpeg_decompress_struct decoder;
    struct jpeg_error_mgr errors;
    jmp_buf failure;
    unsigned char *pixels;
};

static void jpeg_failure(j_common_ptr decoder)
{
    auto *reader = static_cast<JpegReader *>(decoder->client_data);
    (*decoder->err->output_message)(decoder);
    longjmp(reader->failure, 1);
}

static unsigned char *load_jpeg(const char *path, unsigned *width, unsigned *height)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        return nullptr;
    }

    auto *reader = new (std::nothrow) JpegReader{};
    if (!reader) {
        fclose(file);
        return nullptr;
    }

    reader->decoder.err = jpeg_std_error(&reader->errors);
    reader->errors.error_exit = jpeg_failure;
    reader->decoder.client_data = reader;
    if (setjmp(reader->failure)) {
        free(reader->pixels);
        reader->pixels = nullptr;
    } else {
        jpeg_create_decompress(&reader->decoder);
        jpeg_stdio_src(&reader->decoder, file);
        jpeg_read_header(&reader->decoder, TRUE);
        reader->decoder.out_color_space = JCS_RGB;
        jpeg_start_decompress(&reader->decoder);
        *width = reader->decoder.output_width;
        *height = reader->decoder.output_height;
        if (*width > 0 && *height > 0 && *width <= 8192 && *height <= 8192) {
            size_t stride = (size_t)*width * 3;
            reader->pixels = static_cast<unsigned char *>(malloc(stride * *height));
            if (reader->pixels) {
                while (reader->decoder.output_scanline < *height) {
                    JSAMPROW row = reader->pixels + stride * reader->decoder.output_scanline;
                    jpeg_read_scanlines(&reader->decoder, &row, 1);
                }
                jpeg_finish_decompress(&reader->decoder);
            }
        }
    }

    jpeg_destroy_decompress(&reader->decoder);
    fclose(file);
    unsigned char *pixels = reader->pixels;
    delete reader;
    return pixels;
}

int display_open(struct Display *display)
{
    *display = {};
    display->console = open("/dev/tty1", O_RDWR | O_NOCTTY | O_CLOEXEC);
    display->framebuffer = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (display->console < 0 || display->framebuffer < 0 ||
        ioctl(display->framebuffer, FBIOGET_VSCREENINFO, &display->mode) < 0 ||
        ioctl(display->framebuffer, FBIOGET_FSCREENINFO, &display->layout) < 0)
    {
        display_close(display);
        return -1;
    }

    struct fb_var_screeninfo *mode = &display->mode;
    if (mode->bits_per_pixel != 32 || mode->red.length != 8 || mode->green.length != 8 ||
        mode->blue.length != 8 || mode->xres == 0 || mode->yres == 0 ||
        mode->xoffset + mode->xres > display->layout.line_length / 4 ||
        (uint64_t)(mode->yoffset + mode->yres) * display->layout.line_length >
            display->layout.smem_len)
    {
        display_close(display);
        errno = ENOTSUP;
        return -1;
    }

    display->mapped_size = display->layout.smem_len;
    void *pixels = mmap(nullptr, display->mapped_size, PROT_READ | PROT_WRITE,
                        MAP_SHARED, display->framebuffer, 0);
    if (pixels == MAP_FAILED) {
        display_close(display);
        return -1;
    }
    display->pixels = static_cast<unsigned char *>(pixels);
    return 0;
}

int display_graphics(struct Display *display)
{
    // В графическом режиме fbcon не перерисовывает изображение поверх HMI.
    if (ioctl(display->console, KDSETMODE, KD_GRAPHICS) < 0) {
        return -1;
    }
    ioctl(display->framebuffer, FBIOBLANK, FB_BLANK_UNBLANK);
    memset(display->pixels, 0, display->mapped_size);
    return 0;
}

int display_photo(struct Display *display, const char *path)
{
    unsigned width, height;
    unsigned char *image = load_jpeg(path, &width, &height);
    if (!image) {
        return -1;
    }
    if (display_graphics(display) < 0) {
        free(image);
        return -1;
    }

    const struct fb_var_screeninfo *mode = &display->mode;
    unsigned target_width = mode->xres;
    unsigned target_height = (unsigned)((uint64_t)height * target_width / width);
    if (target_height > mode->yres) {
        target_height = mode->yres;
        target_width = (unsigned)((uint64_t)width * target_height / height);
    }
    unsigned left = mode->xoffset + (mode->xres - target_width) / 2;
    unsigned top = mode->yoffset + (mode->yres - target_height) / 2;

    for (unsigned y = 0; y < target_height; ++y) {
        size_t source_y = (size_t)y * height / target_height;
        uint32_t *target = (uint32_t *)(display->pixels +
            (size_t)(top + y) * display->layout.line_length) + left;
        for (unsigned x = 0; x < target_width; ++x) {
            size_t source_x = (size_t)x * width / target_width;
            const unsigned char *rgb = image + (source_y * width + source_x) * 3;
            target[x] = ((uint32_t)rgb[0] << mode->red.offset) |
                        ((uint32_t)rgb[1] << mode->green.offset) |
                        ((uint32_t)rgb[2] << mode->blue.offset);
        }
    }
    free(image);
    return 0;
}

void display_text(struct Display *display)
{
    ioctl(display->framebuffer, FBIOBLANK, FB_BLANK_UNBLANK);
    ioctl(display->console, KDSETMODE, KD_TEXT);
    dprintf(display->console, "\x1b[2J\x1b[H\x1b[?25l");
}

void display_off(struct Display *display)
{
    if (display_graphics(display) == 0 &&
        ioctl(display->framebuffer, FBIOBLANK, FB_BLANK_POWERDOWN) < 0)
    {
        perror("FBIOBLANK");
    }
}

pid_t display_video(struct Display *display, const char *path)
{
    if (access(path, R_OK) < 0 || display_graphics(display) < 0) {
        return -1;
    }

    char filter[180];
    unsigned width = display->mode.xres;
    unsigned height = display->mode.yres;
    if (display->mode.red.offset != 16 || display->mode.green.offset != 8 ||
        display->mode.blue.offset != 0)
    {
        errno = ENOTSUP;
        return -1;
    }
    snprintf(filter, sizeof(filter),
             "fps=25,scale=%u:%u:force_original_aspect_ratio=decrease,pad=%u:%u:(ow-iw)/2:(oh-ih)/2,format=bgra",
             width, height, width, height);
    const char *args[] = {
        HMI_FFMPEG, "-hide_banner", "-loglevel", "error", "-nostdin", "-re",
        "-i", path, "-map", "0:v:0", "-an", "-threads", "2",
        "-vf", filter, "-c:v", "rawvideo", "-f", "fbdev", "/dev/fb0", nullptr
    };
    pid_t pid;
    int error = posix_spawnp(&pid, HMI_FFMPEG, nullptr, nullptr, const_cast<char *const *>(args), environ);
    if (error != 0) {
        errno = error;
        return -1;
    }
    return pid;
}

void display_close(struct Display *display)
{
    int error = errno;
    if (display->pixels) {
        munmap(display->pixels, display->mapped_size);
    }
    if (display->framebuffer >= 0) {
        ioctl(display->framebuffer, FBIOBLANK, FB_BLANK_UNBLANK);
        close(display->framebuffer);
    }
    if (display->console >= 0) {
        ioctl(display->console, KDSETMODE, KD_TEXT);
        close(display->console);
    }
    *display = {};
    errno = error;
}
