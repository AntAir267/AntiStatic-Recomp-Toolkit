/* Controllers as DirectInput joysticks (pad.h). The controllers themselves are AntTools' pad/
   (third_party/anttools, built through anttools_pad*.c): SDL3 gamepads coming and going, players,
   merging, the dead zone and <PORT_ENV>_PAD, the scripted controller for headless tests, all
   from this file's own earlier code (offroad-native's two joysticks, players and late plug-in,
   etm-native's one merged joystick). What stays here is the game's side: the joysticks the game
   sees, what each is given, and where a game's rumble goes.

   ANY CONTROLLER WORKS (GAME-GOALS). Games list their joysticks once, at start-up, and bind a
   player to one of them, so pads[] holds each real controller and the game sees PORT_PAD_JOYS
   joysticks (default 1, up to 4) that are always there, plugged in or not. Each is the
   controllers it has merged: buttons held on any, each stick from the controller pushing it
   furthest, each trigger likewise, rumble on all. So a controller works whenever it is plugged
   in, in any order, and a handheld's several devices for one controller (one handheld PC shows a
   Generic X-Box pad, a Microsoft X-Box 360 pad and a Handheld Daemon Controller, some silent)
   cannot leave the game on a silent one. Outside split screen every joystick has every
   controller; in split screen (pad_players) joystick k is player k+1's controller alone.

   THE LAYOUT is the one Windows gives an Xbox controller under DirectInput, so games that know
   it work as they did: X, Y the left stick, Z the triggers together (LT +, RT -), Rx, Ry the
   right stick, the D-pad as POV 0, buttons 0 A, 1 B, 2 X, 3 Y, 4 LB, 5 RB, 6 Back, 7 Start,
   8 left stick, 9 right stick, 10 Guide. A port wanting another one has port_pad_send.

   Both sticks get a round dead zone against resting drift (controller_deadzone in options.txt,
   percent, default 6), the rest of the travel stretched over the range. */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "runtime.h"
#include "input.h"
#include "options.h"
#include "pad.h"
#include "../../third_party/anttools/pad/ant_pad.h"

_Static_assert((int)PAD_BUTTONS == (int)ANT_PAD_BUTTONS && (int)PAD_AXES == (int)ANT_PAD_AXES &&
               (int)PAD_A == (int)ANT_PAD_A && (int)PAD_MISC1 == (int)ANT_PAD_MISC1 && (int)PAD_RT == (int)ANT_PAD_RT &&
               PAD_MAX_PLAYERS == ANT_PAD_MAX_PLAYERS,
               "pad.h numbers as AntTools' ant_pad.h");

/* the joysticks the game sees: axes and buttons (port.h; TDOR3's had 4 and 8, which its
   controls page lists) */
#ifndef PORT_PAD_AXES
#define PORT_PAD_AXES 6
#endif
#ifndef PORT_PAD_BUTTONS
#define PORT_PAD_BUTTONS 16
#endif

#ifndef PORT_PAD_JOYS
#define PORT_PAD_JOYS 1
#endif
/* PORT_PAD_JOYS 0: one joystick per controller instead, made when it is plugged in (named after
   it), gone when it is unplugged, each with only its own controller's state: the game sees what
   is plugged in, none with none (1NSANE: its --test runs and its own controller set-up for a late
   controller, padgame.c's claim_joysticks). Rumble goes to that controller alone. */
#define PER_CONTROLLER (PORT_PAD_JOYS == 0)
/* PORT_PAD_JOYS -1: ONE merged joystick that comes with the first controller plugged in and goes
   with the last one unplugged: every controller drives it (as the default's), and a session with
   no controller has no joystick at all, as the game shipped (1NSANE: the game drives a race from
   the one joystick it was set up with, so a joystick per controller left a second controller
   steering nothing; its --test runs and its own late-controller set-up need "none with none").
   Named after the controller that made it appear. */
#define MERGED_LATE (PORT_PAD_JOYS < 0)
#define GAME_JOYS (PORT_PAD_JOYS < 1 ? 1 : PORT_PAD_JOYS > PAD_MAX_PLAYERS ? PAD_MAX_PLAYERS : PORT_PAD_JOYS)
#define SLOTS ANT_PAD_MAX_SLOTS

/* what this side last saw of each controller (sync() compares): connected, its own game joystick
   (PORT_PAD_JOYS 0), the buttons held (a new press: the device used last, a film skipped) */
/* (atomic: a game may set rumble on any thread, while the main one sees a controller come or go) */
typedef struct { _Atomic int connected, joy; uint8_t button[PAD_BUTTONS]; } Seen;
static Seen seen[SLOTS];
static _Atomic int game_joy[PAD_MAX_PLAYERS] = {-1, -1, -1, -1};

/* SDL button -> joystick button (-1: the D-pad, the POV) */
static const int joy_button[PAD_BUTTONS] = {0, 1, 2, 3, 6, 10, 7, 8, 9, 4, 5, -1, -1, -1, -1, 11,
                                            12, 13, 14, 15, -1, -1, -1, -1, -1, -1};

static int clamp16(int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }

static int last_controller;             /* the device used last was a controller */
static int active_slot = -1;            /* the controller used last */
int pad_active_slot(void) { return active_slot; }
void input_used(int controller) { last_controller = controller != 0; }
int input_controller_last(void) { return last_controller; }

/* ------------------------------------------------------------------ port defaults */
__attribute__((weak)) int port_pad_send(int joy, const PadState *st) { (void)joy; (void)st; return 0; }
__attribute__((weak)) const char *port_pad_name(int joy)
{
    /* (what DirectInput calls an Xbox 360 controller; a second one the same) */
    (void)joy;
    return "Controller (XBOX 360 For Windows)";
}
__attribute__((weak)) void port_pad_frame(unsigned long frame) { (void)frame; }
__attribute__((weak)) int ifc_rumble_wanted(void) { return !deterministic; }

/* the game's joysticks exist from the start (pad_init), so it has them when it lists them */
static void game_joys_ensure(void)
{
    if (PER_CONTROLLER || MERGED_LATE)
        return;                         /* (made when a controller is plugged in) */
    for (int j = 0; j < GAME_JOYS; j++)
        if (game_joy[j] < 0) {
            char id[32];
            snprintf(id, sizeof id, j ? "controllers-%d" : "controllers", j + 1);
            game_joy[j] = input_joy_attach(id, port_pad_name(j), PORT_PAD_AXES, PORT_PAD_BUTTONS, 1);
            if (game_joy[j] >= 0)
                input_joy_set_ff(game_joy[j], ifc_rumble_wanted());    /* force feedback plays as rumble */
        }
}

/* ------------------------------------------------------------------ players */
int pad_player_of(int slot) { return ant_pad_player_of(slot); }

/* does controller s feed joystick j? Outside split screen every joystick has every controller;
   in split screen joystick j is player j+1's, and joysticks past the players player 1's */
static int member(int j, int s)
{
    int p = ant_pad_player_of(s);
    if (p < 0)
        return 0;
    if (ant_pad_player_count() <= 1)
        return 1;
    return j < ant_pad_player_count() ? p == j : p == 0;
}

/* the game joystick of player j (0-based), -1 none: XInput's rumble goes to it (xinput.c) */
int pad_game_joy(int j)
{
    return j >= 0 && j < GAME_JOYS ? game_joy[j] : -1;
}

/* does controller `slot` shake with game joystick `joy`? */
int pad_rumbles(int joy, int slot)
{
    if (slot < 0 || slot >= SLOTS)
        return 0;
    if (PER_CONTROLLER)
        return seen[slot].connected && seen[slot].joy == joy;
    for (int j = 0; j < GAME_JOYS; j++)
        if (game_joy[j] == joy && member(j, slot))
            return 1;
    return 0;
}

/* ------------------------------------------------------------------ the joysticks' state */
static void from_ant(PadState *st, const AntPadState *a)
{
    memcpy(st->button, a->button, sizeof st->button);
    for (int k = 0; k < PAD_AXES; k++)
        st->axis[k] = a->axis[k];
}

/* a player's controller(s), dead zone applied: for a player the game has no joystick for (a
   port reading player 2 itself), or a port's own menus */
int pad_player_state(int player, PadState *st)
{
    AntPadState a;
    int any = ant_pad_player_state(player, &a);
    from_ant(st, &a);
    return any;
}

static void send_state(int joy, const PadState *in)
{
    PadState st = *in;
    if (port_pad_send(joy, &st))
        return;
    input_joy_axis(joy, INPUT_AXIS_X, st.axis[PAD_LX]);
    input_joy_axis(joy, INPUT_AXIS_Y, st.axis[PAD_LY]);
    input_joy_axis(joy, INPUT_AXIS_RX, st.axis[PAD_RX]);
    input_joy_axis(joy, INPUT_AXIS_RY, st.axis[PAD_RY]);
    input_joy_axis(joy, INPUT_AXIS_Z, clamp16(st.axis[PAD_LT] - st.axis[PAD_RT]));
    for (int b = 0; b < PAD_BUTTONS; b++)
        if (joy_button[b] >= 0)
            input_joy_button(joy, joy_button[b], st.button[b]);
    int up = st.button[PAD_DUP], dn = st.button[PAD_DDOWN], l = st.button[PAD_DLEFT], r = st.button[PAD_DRIGHT];
    int v = INPUT_POV_CENTERED;
    if (up && r) v = 4500; else if (r && dn) v = 13500;
    else if (dn && l) v = 22500; else if (l && up) v = 31500;
    else if (up) v = 0; else if (r) v = 9000; else if (dn) v = 18000; else if (l) v = 27000;
    input_joy_pov(joy, 0, v);
}

static void send_all(void)
{
    PadState st;
    AntPadState a;
    if (PER_CONTROLLER) {
        for (int s = 0; s < SLOTS; s++) {
            if (!seen[s].connected || seen[s].joy < 0)
                continue;
            memset(&a, 0, sizeof a);
            ant_pad_slot_state(s, &a);
            from_ant(&st, &a);
            send_state(seen[s].joy, &st);
        }
        return;
    }
    for (int j = 0; j < GAME_JOYS; j++) {
        if (game_joy[j] < 0)
            continue;
        int n = ant_pad_player_count();
        memset(&a, 0, sizeof a);
        ant_pad_player_state(n <= 1 ? 0 : j < n ? j : 0, &a);
        from_ant(&st, &a);
        send_state(game_joy[j], &st);
    }
}

/* AntTools' controllers changed (one came or went, a button, a stick, the players): the game's
   joysticks follow. Called on the thread that made the change (SDL's events and the scripted
   controller: the game's main thread; a port's own controllers and pad_players: any). */
static void sync(void)
{
    static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
    static __thread int busy;
    if (busy)
        return;                         /* (a change made from in here) */
    busy = 1;
    pthread_mutex_lock(&mx);            /* (another thread's change waits, so none is missed; nothing called from
                                           here may run the game's code or wait for a --test turn: port_pad_send too) */
    AntPadState a;
    for (int s = 0; s < SLOTS; s++) {
        int on = ant_pad_slot_state(s, &a) != 0;
        if (ant_pad_type(s) == ANT_PAD_TYPE_KEYBOARD)
            on = 0;                     /* (a keyboard slot is no game joystick: not attached here) */
        Seen *v = &seen[s];
        if (on && !v->connected) {      /* plugged in */
            game_joys_ensure();
            v->connected = 1;
            v->joy = -1;
            memset(v->button, 0, sizeof v->button);
            const char *name = ant_pad_name(s), *id = ant_pad_id(s);
            if (MERGED_LATE && game_joy[0] < 0) {   /* the first controller: the merged joystick appears */
                int joy = input_joy_attach("controllers", name && *name ? name : "Controller", PORT_PAD_AXES, PORT_PAD_BUTTONS, 1);
                if (joy >= 0)
                    input_joy_set_ff(joy, ifc_rumble_wanted());
                game_joy[0] = joy;
            }
            if (PER_CONTROLLER) {       /* its own joystick, named after it */
                int joy = input_joy_attach(id && *id ? id : "controller", name && *name ? name : "Controller",
                                           PORT_PAD_AXES, PORT_PAD_BUTTONS, 1);
                if (joy >= 0)
                    input_joy_set_ff(joy, ifc_rumble_wanted());   /* force feedback plays as rumble */
                v->joy = joy;
            }
            input_used(1);
            active_slot = s;
        } else if (!on && v->connected) {   /* unplugged (its player, if it had one, waits for it) */
            if (PER_CONTROLLER && v->joy >= 0)
                input_joy_disconnect(v->joy);      /* (the game sees it unplugged) */
            v->connected = 0;
            v->joy = -1;
            if (MERGED_LATE && game_joy[0] >= 0 && !ant_pad_count()) {
                input_joy_disconnect(game_joy[0]);      /* the last one gone: the merged joystick too */
                game_joy[0] = -1;
            }
            if (active_slot == s)
                active_slot = -1;
            if (!ant_pad_count())
                input_used(0);
        }
        if (!on)
            continue;
        for (int b = 0; b < PAD_BUTTONS; b++) {
            if (a.button[b] && !v->button[b]) {     /* a new press */
                input_used(1);
                active_slot = s;
#if defined(PORT_FILM_SKIP_ANY) && PORT_FILM_SKIP_ANY
                video_skip_press();       /* (a film: skipped when the game next looks) */
#endif
            }
            v->button[b] = a.button[b];
        }
        for (int k = 0; k < PAD_AXES; k++)
            if (a.axis[k] > 12000 || a.axis[k] < -12000) {
                input_used(1);
                active_slot = s;
            }
    }
    send_all();
    pthread_mutex_unlock(&mx);
    busy = 0;
}

void pad_players(int n)
{
    n = n < 1 ? 1 : n > PAD_MAX_PLAYERS ? PAD_MAX_PLAYERS : n;
    LOG(LOG_INPUT, "players: %d (frame %lu)", n, frame_count);
    ant_pad_players(n);                 /* (the connected ones in the order they came: the first stays player 1) */
    sync();
}

void pad_two_players(int on) { pad_players(on ? 2 : 1); }
int pad_player_count(void) { return ant_pad_player_count(); }   /* 1 outside split screen */

/* ------------------------------------------------------------------ controllers come and go */
/* (a port's own source of controllers; SDL's gamepads and the scripted controller are AntTools') */
int pad_attach(const char *id, const char *name) { return ant_pad_attach(id && *id ? id : "controller", name); }
void pad_detach(int slot) { ant_pad_detach(slot); }
void pad_axis(int slot, int axis, int value) { ant_pad_axis(slot, axis, value); }
void pad_button(int slot, int button, int down) { ant_pad_button(slot, button, down); }

int pad_prompts(void) { return last_controller && pad_count() > 0; }
int pad_held(int button) { return ant_pad_held(button); }
int pad_count(void) { return ant_pad_count(); }

int pad_axis_value(int axis)
{
    int r = 0;
    AntPadState a;
    if (axis < 0 || axis >= PAD_AXES)
        return 0;
    for (int s = 0; s < ant_pad_slot_count(); s++)
        if (ant_pad_slot_state(s, &a) && abs(a.axis[axis]) > abs(r))
            r = a.axis[axis];
    return r;
}

/* at exit: every controller's motors stopped */
__attribute__((weak)) void ifc_exit(void)   /* (a port's own may replace it: 1NSANE's ifc21.c) */
{
    for (int j = 0; j < GAME_JOYS; j++)
        if (game_joy[j] >= 0)
            input_joy_rumble(game_joy[j], 0, 0, 0);
    for (int s = 0; s < SLOTS; s++)
        if (seen[s].connected && seen[s].joy >= 0)
            input_joy_rumble(seen[s].joy, 0, 0, 0);
}

/* ------------------------------------------------------------------ start-up, <PORT_ENV>_PAD, frames */
/* AntTools' lines: the scripted controller's always (the checks read them), the rest as input */
static void pad_log(const char *line)
{
    if (strstr(line, "PAD: frame") || strstr(line, "scripted") || strstr(line, "not frame:") || strstr(line, "PAD: unknown"))
        LOG(LOG_ALWAYS, "%s", line);
    else
        LOG(LOG_INPUT, "%s", line);
}

void pad_options(void)
{
    const char *dz = option_str("controller_deadzone", NULL);
    double v = dz ? atof(dz) : 6;
    ant_pad_deadzone(v < 0 ? 0 : v > 90 ? 90 : v);
    sync();
}

void pad_init(void)
{
    static int once;
    if (!once++) {
        ant_pad_log(pad_log);
        ant_pad_on_change(sync);
        ant_pad_rumble_enable(!deterministic);
    }
    pad_options();
    const char *env = port_getenv("PAD");
#ifndef PORT_PAD_ALWAYS
#define PORT_PAD_ALWAYS 0   /* (port.h 1: the game's joystick is there in --test runs without a script too) */
#endif
    if (!deterministic || (env && *env) || PORT_PAD_ALWAYS)   /* (keyboard test runs stay as the original, for
                                               lockstep; an empty value is no script: LEGO Island 2's hash runs) */
        game_joys_ensure();
    if (env && *env)
        ant_pad_script(env);            /* (its controller attached now unless the script plugs it in later) */
    sync();
}

__attribute__((weak)) long input_script_mark_frame(void);

void pad_frame(unsigned long frame)
{
    long mark = input_script_mark_frame ? input_script_mark_frame() : -1;
    if (mark >= 0)
        ant_pad_script_mark((unsigned long)mark);
    ant_pad_script_frame(frame);
    port_pad_frame(frame);
}

/* A port's film player, once per wait while a film plays (no frames are presented then): the
   scripted controller's "~ticks:" inputs count these instead of frames */
void pad_film_tick(void)
{
    ant_pad_script_film_tick();
}
