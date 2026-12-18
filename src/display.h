// Объявляет функции работы с дисплеем Linux.

#ifndef DISPLAY_H
#define DISPLAY_H

#include <linux/fb.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

struct Display {
    int console = -1;
    int framebuffer = -1;
    struct fb_var_screeninfo mode{};
    struct fb_fix_screeninfo layout{};
    unsigned char *pixels = nullptr;
    size_t mapped_size = 0;
};

int display_open(struct Display *display);
int display_graphics(struct Display *display);
int display_photo(struct Display *display, const char *path);
void display_text(struct Display *display);
void display_off(struct Display *display);
pid_t display_video(struct Display *display, const char *path);
void display_close(struct Display *display);

#endif
