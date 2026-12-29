#!/usr/bin/env bash
# tests/pad/live.sh: builds tests/pad/live (the real-controller check, live.c says what it shows) as
# one program with SDL3 linked in, then runs it unless --build-only. SDL3=<an SDL3 build with
# lib/libSDL3.a>. Its log: build/pad_live/live.log.
set -eu
cd "$(dirname "$0")/../.."
B=build/pad_live; AT=third_party/anttools/pad
SDL3=${SDL3:?set SDL3 to an SDL3 build}
mkdir -p $B
sed 's|"../../third_party/anttools/pad/|"'"$PWD"'/third_party/anttools/pad/|' runtime/win32/pad.c > $B/pad.c
cat > $B/runtime.h <<'H'
/* tests/pad/live: the little of the runtime pad.c uses, its log to live.log */
#pragma once
#include <stdint.h>
#include <stdio.h>
struct CPU;
#define LOG_ALWAYS 1
#define LOG_INPUT 2
void runtime_log(const char *line);
#define LOG(cat, ...) do { (void)(cat); char lb_[400]; snprintf(lb_, sizeof lb_, __VA_ARGS__); runtime_log(lb_); } while (0)
extern int deterministic;
extern unsigned long frame_count;
const char *port_getenv(const char *name);
H
cp tests/pad/options.h $B/
${CC:-gcc} -O1 -Wall -I$B -Iruntime/win32 -I$AT -I"$SDL3/include" -o $B/live \
    tests/pad/live.c $B/pad.c $AT/ant_pad.c $AT/ant_pad_sdl.c $AT/ant_pad_script.c \
    "$SDL3/lib/libSDL3.a" -lm -ldl -pthread
echo "built $B/live"
[ "${1:-}" = --build-only ] || $B/live
