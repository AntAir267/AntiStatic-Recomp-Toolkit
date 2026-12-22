/* Standalone shader compiler tests have no runtime or on-disk shader cache. */
#pragma once
#include <stdio.h>
#define LOG(level, ...) do { fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } while (0)
#define user_dir ""
#define port_getenv(name) "0"
