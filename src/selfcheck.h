// 启动自检：性能探针 + 结果缓存
#pragma once
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "render.h"
#include "version.h"

namespace vx {

struct SelfCheck {
    bool cached = false;
    double floatOpsMs = 0.0;     // 100k 浮点加乘
    double synthMs = 0.0;        // 0.5 秒音频合成
    double estimate30Min = 0.0;  // 秒
    int maxTracks = 10;
    std::string cpu;
};

inline std::string cachePath() {
    const char* home = std::getenv("HOME");
    std::string dir = home ? std::string(home) + "/.cache/voxforge" : "/tmp/voxforge";
    return dir + "/selfcheck.json";
}

inline std::string cpuModel() {
#if defined(__linux__)
    FILE* f = std::fopen("/proc/cpuinfo", "r");
    if (f) {
        char line[256];
        while (std::fgets(line, sizeof line, f)) {
            if (std::strncmp(line, "model name", 10) == 0 ||
                std::strncmp(line, "Hardware", 8) == 0) {
                const char* c = std::strchr(line, ':');
                if (c) {
                    std::string s(c + 1);
                    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
                    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
                    std::fclose(f);
                    return s;
                }
            }
        }
        std::fclose(f);
    }
#endif
    return "unknown";
}

inline void ensureCacheDir() {
    const std::string p = cachePath();
    std::string dir = p.substr(0, p.find_last_of('/'));
    std::string cmd = "mkdir -p '" + dir + "' 2>/dev/null";
    if (std::system(cmd.c_str()) != 0) { /* 忽略 */ }
}

inline double probeFloatOps() {
    const int N = 100000;
    volatile double sink = 0.0;
    const auto t0 = std::chrono::steady_clock::now();
    double a = 1.0001;
    for (int i = 0; i < N; ++i) { a = a * 1.000001 + 0.5; sink += a; }
    const auto t1 = std::chrono::steady_clock::now();
    (void)sink;
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
}

inline double probeSynth() {
    VfsProject p;
    p.sampleRate = 44100;
    VfsTrack t;
    t.name = "probe";
    t.voice.voice = "male";
    t.notes = {{0, 250, 220.0f, "a"}, {250, 250, 262.0f, "a"}};
    p.tracks = {t};
    const auto t0 = std::chrono::steady_clock::now();
    auto r = renderProject(p, 64);
    const auto t1 = std::chrono::steady_clock::now();
    (void)r;
    return std::chrono::duration<double>(t1 - t0).count() * 1000.0;
}

inline bool loadCache(SelfCheck& sc) {
    FILE* f = std::fopen(cachePath().c_str(), "rb");
    if (!f) return false;
    char buf[1024];
    const size_t n = std::fread(buf, 1, sizeof buf - 1, f);
    std::fclose(f);
    buf[n] = 0;
    const std::string s(buf);
    auto grab = [&](const char* key) {
        const std::string k = std::string("\"") + key + "\":";
        const size_t p = s.find(k);
        if (p == std::string::npos) return std::string();
        const size_t b = s.find('"', p + k.size());
        if (b == std::string::npos) return std::string();
        const size_t e = s.find('"', b + 1);
        return s.substr(b + 1, e - b - 1);
    };
    if (grab("version") != kVoxVersion) return false;
    sc.floatOpsMs = std::atof(grab("floatOpsMs").c_str());
    sc.synthMs = std::atof(grab("synthMs").c_str());
    sc.estimate30Min = std::atof(grab("est30").c_str());
    sc.maxTracks = std::atoi(grab("maxTracks").c_str());
    sc.cpu = grab("cpu");
    sc.cached = sc.synthMs > 0;
    return sc.cached;
}

inline void saveCache(const SelfCheck& sc) {
    ensureCacheDir();
    FILE* f = std::fopen(cachePath().c_str(), "wb");
    if (!f) return;
    std::fprintf(f,
                 "{\"version\":\"%s\",\"floatOpsMs\":%.3f,\"synthMs\":%.3f,"
                 "\"est30\":%.1f,\"maxTracks\":%d,\"cpu\":\"%s\"}\n",
                 kVoxVersion, sc.floatOpsMs, sc.synthMs, sc.estimate30Min,
                 sc.maxTracks, sc.cpu.c_str());
    std::fclose(f);
}

// 完整自检（带进度回调）
template <typename ProgressFn>
inline SelfCheck runSelfCheck(ProgressFn progress) {
    SelfCheck sc;
    sc.cpu = cpuModel();

    progress(1, "检查运行环境");
    sc.floatOpsMs = probeFloatOps();
    progress(2, "硬件性能评估");

    sc.synthMs = probeSynth();
    progress(3, "合成引擎基准");

    // 0.5 秒音频 → 30 分钟按比例外推
    sc.estimate30Min = sc.synthMs / 0.5 * 1800.0 / 1000.0;
    progress(4, "长音频压力评估");

    sc.maxTracks = sc.synthMs < 200.0 ? 64 : 10;
    saveCache(sc);
    return sc;
}

}  // namespace vx
