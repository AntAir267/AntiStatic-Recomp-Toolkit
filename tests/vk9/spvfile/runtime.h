/* The saved-shader file test: a user folder of its own, no other runtime. */
#pragma once
#include <stdio.h>
#define LOG(level, ...) do { fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } while (0)
static char user_dir[1024];
#define port_getenv(name) ((const char *)0)
