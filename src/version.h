// 版本与构建信息
#pragma once

namespace vx {
inline constexpr const char* kVoxVersion = "0.1.0-beta";
inline constexpr const char* kVoxName = "VoxForgeSynth 101";
inline constexpr const char* kVoxRepo = "https://github.com/AudioBuffer/VoxForge";

#ifndef VOX_BUILD_HASH
#define VOX_BUILD_HASH "dev"
#endif
#ifndef VOX_BUILD_DATE
#define VOX_BUILD_DATE __DATE__
#endif

inline constexpr const char* kVoxBuildHash = VOX_BUILD_HASH;
inline constexpr const char* kVoxBuildDate = VOX_BUILD_DATE;
}  // namespace vx
