/* tests/pad/live: the real-controller check (by hand, on a PC with controllers). A small window
   shows what runtime/win32/pad.c and AntTools' controller code make of the controllers plugged in:
   each one's name and layout, the game joystick's buttons and sticks, who is player 1 or 2. A on a
   controller makes that controller rumble (the game's rumble path: pad_rumbles, then AntTools).
   Two phases: menus (every controller is player 1's) for the first 45 s, then split screen
   (pad_players(2)) until the window is closed or 120 s. Everything also goes to
   build/pad_live/live.log. Built by tests/pad/live.sh with a fake DirectInput
   (as pad_test.c's) that records the game joysticks. Hand-written for this test; no game code. */
#include <SDL3/SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "runtime.h"
#include "input.h"
#include "pad.h"
#include "ant_pad.h"

int deterministic;
unsigned long frame_count;
const char *port_getenv(const char *name) { (void)name; return NULL; }
const char *option_str(const char *key, const char *def) { (void)key; return def; }

static FILE *logf_;
static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char buf[512];
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    fprintf(logf_, "%7.2f %s\n", SDL_GetTicks() / 1000.0, buf);
    fflush(logf_);
}
void runtime_log(const char *line) { say("%s", line); }

/* the fake DirectInput: the joysticks the game would see */
#define J 8
static int njoy, jaxis[J][8], jbutton[J][32], jpov[J], jgone[J];
static char jname[J][96];
int input_joy_attach(const char *id, const char *name, int na, int nb, int np)
{
    (void)na; (void)nb; (void)np;
    if (njoy >= J) return -1;
    snprintf(jname[njoy], sizeof jname[njoy], "%s", name);
    jpov[njoy] = -1;
    say("game joystick %d appears: \"%s\" (%s)", njoy, name, id);
    return njoy++;
}
void input_joy_set_ff(int slot, int capable) { (void)slot; (void)capable; }
void input_joy_axis(int s, int a, int v) { if (s >= 0 && s < J && a < 8) jaxis[s][a] = v; }
void input_joy_button(int s, int b, int d) { if (s >= 0 && s < J && b < 32) jbutton[s][b] = d; }
void input_joy_pov(int s, int p, int v) { (void)p; if (s >= 0 && s < J) jpov[s] = v; }
void input_joy_rumble(int s, uint16_t l, uint16_t h, uint32_t ms) { (void)s; (void)l; (void)h; (void)ms; }
void input_joy_disconnect(int s) { if (s >= 0 && s < J) { jgone[s] = 1; say("game joystick %d gone", s); } }

static const char *type_name(int t)
{
    static const char *const n[] = {"?", "Xbox", "PlayStation", "Switch", "other", "keyboard"};
    return t >= 0 && t < 6 ? n[t] : "?";
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_EVENTS)) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
    SDL_CreateDirectory("build/pad_live");
    logf_ = fopen("build/pad_live/live.log", "w");
    if (!logf_) logf_ = stderr;
    SDL_Window *win;
    SDL_Renderer *ren;
    if (!SDL_CreateWindowAndRenderer("AntiStatic controller check", 1100, 620, 0, &win, &ren)) {
        fprintf(stderr, "window: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetRenderScale(ren, 2, 2);
    pad_init();
    ant_pad_sdl_init(0);
    say("start: %d controllers connected", pad_count());
    Uint64 t0 = SDL_GetTicks();
    int split = 0, a_was[ANT_PAD_MAX_SLOTS] = {0};
    for (int running = 1; running;) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT || (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE))
                running = 0;
            else
                ant_pad_sdl_event(&e);
        }
        double t = (SDL_GetTicks() - t0) / 1000.0;
        if (!split && t > 45) { split = 1; say("phase 2: split screen, two players"); pad_players(2); }
        if (t > 120) running = 0;
        /* A on a controller: it rumbles, through the game's path (joystick -> its controllers) */
        for (int s = 0; s < ANT_PAD_MAX_SLOTS; s++) {
            AntPadState st;
            int a = ant_pad_slot_state(s, &st) && st.button[ANT_PAD_A];
            if (a && !a_was[s]) {
                int joy = -1;
                for (int j = 0; j < njoy && joy < 0; j++)
                    if (!jgone[j] && pad_rumbles(j, s)) joy = j;
                say("A on controller %d (player %d): rumble on game joystick %d", s, pad_player_of(s) + 1, joy);
                for (int k = 0; k < ANT_PAD_MAX_SLOTS; k++)
                    if (joy >= 0 && pad_rumbles(joy, k))
                        ant_pad_rumble_slot(k, 30000, 30000, 300);
            }
            a_was[s] = a;
        }
        SDL_SetRenderDrawColor(ren, 16, 20, 28, 255);
        SDL_RenderClear(ren);
        SDL_SetRenderDrawColor(ren, 230, 230, 230, 255);
        float y = 6;
        char line[320];
#define TEXT(...) do { snprintf(line, sizeof line, __VA_ARGS__); SDL_RenderDebugText(ren, 6, y, line); y += 12; } while (0)
        TEXT("%s  (%.0f s; Esc ends)", split ? "PHASE 2: split screen. Each controller should be its own player."
                                             : "PHASE 1: menus. Every controller drives player 1.", t);
        TEXT("Try: press buttons and sticks on each; A rumbles it; unplug one and plug it back in.");
        y += 6;
        TEXT("Controllers connected: %d", pad_count());
        for (int s = 0; s < ant_pad_slot_count(); s++) {
            AntPadState st;
            if (!ant_pad_slot_state(s, &st)) continue;
            char held[120] = "";
            for (int b = 0; b < ANT_PAD_BUTTONS; b++)
                if (st.button[b]) { strcat(held, ant_pad_button_name(b) ? ant_pad_button_name(b) : "?"); strcat(held, " "); }
            TEXT(" %d: %.28s [%s] player %d  L %6d %6d  R %6d %6d  T %5d %5d  %s", s, ant_pad_name(s),
                 type_name(ant_pad_type(s)), pad_player_of(s) + 1, st.axis[0], st.axis[1], st.axis[2], st.axis[3],
                 st.axis[4], st.axis[5], held);
        }
        y += 6;
        for (int j = 0; j < njoy; j++) {
            if (jgone[j]) continue;
            char held[120] = "";
            for (int b = 0; b < 16; b++)
                if (jbutton[j][b]) { char n[8]; snprintf(n, sizeof n, "%d ", b); strcat(held, n); }
            TEXT("Game joystick %d \"%.30s\": X %6d Y %6d  Z %6d  POV %5d  buttons %s", j, jname[j],
                 jaxis[j][INPUT_AXIS_X], jaxis[j][INPUT_AXIS_Y], jaxis[j][INPUT_AXIS_Z], jpov[j], held);
        }
        if (split) {
            PadState p2;
            int any = pad_player_state(1, &p2);
            char held[120] = "";
            for (int b = 0; b < PAD_BUTTONS; b++)
                if (p2.button[b]) { strcat(held, ant_pad_button_name(b) ? ant_pad_button_name(b) : "?"); strcat(held, " "); }
            TEXT("Player 2: %s  L %6d %6d  %s", any ? "has a controller" : "waiting for one", p2.axis[0], p2.axis[1], held);
        }
        SDL_RenderPresent(ren);
        frame_count++;
        pad_frame(frame_count);
        SDL_Delay(16);
    }
    say("end: %d controllers, %s", pad_count(), split ? "after split screen" : "menus only");
    ant_pad_sdl_quit();
    SDL_Quit();
    return 0;
}
