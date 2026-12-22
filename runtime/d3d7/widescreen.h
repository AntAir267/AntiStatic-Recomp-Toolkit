/* Widescreen (widescreen.c): Hor+ picture at the screen's own shape. */
#pragma once

void widescreen_init(void);
void widescreen_options(void);            /* the option changed */
int widescreen_on(void);
void widescreen_screen(int w, int h);     /* the renderer reports the picture area */
extern float ws_aspect;                    /* target width / height */
extern float ws_world_aspect;              /* y/x scale of the widened camera's projection */
/* (1NSANE's renderer spreads a race frame's HUD by these; LI2 does not use them yet: 0) */
extern int ws_race_depth, ws_hud_depth, ws_menu_depth;
/* raised by a port around views whose bounds a widened camera projected (1NSANE's in-car mirrors):
   they also move their centre outward by the widening (vk.c) */
extern int ws_projected_view_depth;
