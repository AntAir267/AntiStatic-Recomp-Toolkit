/* The host window (SDL3) as USER32 sees it, plus the keyboard tables shared with it. */
#pragma once
#include <stdint.h>

void host_window_create(const char *title, int w, int h);
void host_window_show(int visible);
void host_window_resize(int w, int h);
void host_game_size(int *w, int *h);           /* the game's resolution (host_window_resize's), 0 x 0 before */
void host_window_title(const char *title);
void host_desktop_size(int *w, int *h);
void host_window_pixels(int *w, int *h);      /* the window's size now (presentation) */
void host_pump(void);
void host_cursor_visible(int visible);
void host_message_box(const char *caption, const char *text);
void host_show_bitmap(uint32_t dib_resource, int x, int y, int w, int h);
/* The program set a display mode (DirectDraw): size the host window for it (an integer
   multiple that fits the desktop) unless we are in borderless fullscreen. Fullscreen on the
   host is always a borderless window: the desktop mode is never changed. */
void host_display_mode(int w, int h);
/* The SDL window (created with SDL_WINDOW_VULKAN), or NULL when headless. Opaque here so
   files without SDL headers can include this one. */
void *host_sdl_window(void);
int host_vk_down(int vk);
int host_shift_down(void);

/* USER32's queue (user32.c) */
void post_message(uint32_t msg, uint32_t wparam, uint32_t lparam);
void program_screen_size(int *w, int *h);   /* the screen the program sees (user32x.c; port.h PORT_SCREEN_W/H) */
/* the mouse in the game's pixels (user32.c): a controller's pointer, scripted input */
void host_mouse_at(int x, int y);
int host_no_screen(void);                 /* SDL's offscreen driver: no real screen (win.c) */
/* option screen's choices for a port's settings row (win.c): values for option_set("screen", v)
   then options_changed(), labels to show; returns how many (at most max) */
int host_screen_choices(const char **values, const char **labels, int max);
void host_mouse_where(int *x, int *y);
void raw_mouse(int dx, int dy, int button, int down, int wheel);   /* as raw input, when the game asked for it */
int host_mouse_recentred(void);           /* the game puts the cursor back every frame (mouse look) */
uint32_t host_mouse_moved(int relative, int x, int y);
void host_mouse_button(int b, int down);   /* 0 left, 1 right, 2 middle */

/* keyboard tables (keys.c) */
int vk_to_char(uint32_t vk, int shift);
uint32_t vk_to_scan(uint32_t vk);
uint32_t scan_to_vk(uint32_t scan);
const char *scan_name(uint32_t scan);
