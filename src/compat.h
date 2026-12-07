// 跨平台兼容宏（Windows / MSVC 与 POSIX 差异）
#pragma once
#include <cmath>
#include <cstddef>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#ifndef M_PI_2
#define M_PI_2 1.57079632679489661923
#endif
#ifndef M_TWOPI
#define M_TWOPI 6.28318530717958647692
#endif

#if defined(_MSC_VER)
#include <BaseTsd.h>
using ssize_t = SSIZE_T;
#define VX_INLINE inline
#define VX_RESTRICT __restrict
#else
#include <sys/types.h>
#define VX_INLINE inline
#define VX_RESTRICT __restrict__
#endif

#if defined(_WIN32)
#define VX_EXPORT __declspec(dllexport)
#else
#define VX_EXPORT __attribute__((visibility("default")))
#endif
