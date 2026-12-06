#pragma once
#include <jni.h>
#include <stdint.h>
typedef struct { uint32_t width, height, stride; int32_t format; uint32_t flags; } AndroidBitmapInfo;
#define ANDROID_BITMAP_FORMAT_RGB_565 4
static inline int AndroidBitmap_getInfo(JNIEnv*, jobject, AndroidBitmapInfo*) { return -1; }
static inline int AndroidBitmap_lockPixels(JNIEnv*, jobject, void**) { return -1; }
static inline int AndroidBitmap_unlockPixels(JNIEnv*, jobject) { return 0; }
