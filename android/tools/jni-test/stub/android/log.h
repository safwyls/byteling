#pragma once
#include <stdio.h>
#define ANDROID_LOG_INFO 4
#define __android_log_print(p, tag, ...) (fprintf(stderr, "[%s] ", tag), fprintf(stderr, __VA_ARGS__), fprintf(stderr, "\n"))
