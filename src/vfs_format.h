// VoxForge 工程存档格式
//
//   .vfs   纯文本（UTF-8），人可读写，git diff 友好
//   .vfsl  二进制，加载快、体积小，用于分发/运行时
//
// 两种格式表达同一个工程：声线 + 采样率 + 音符（歌词/起点/时长/音高）+ 音高控制点
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <string>
#include <vector>

namespace vx {

struct VfsNote {
    float startMs = 0.0f;
    float durMs = 400.0f;
    float hz = 262.0f;
    std::string lyric;      // UTF-8，可空
};

struct VfsF0Point {
    float ms = 0.0f;
    float hz = 0.0f;
};

struct VfsProject {
    int version = 1;
    std::string name = "未命名";
    std::string voice = "male";
    int sampleRate = 44100;
    float tempo = 120.0f;
    std::vector<VfsNote> notes;
    std::vector<VfsF0Point> f0;

    float durationMs() const {
        float d = 0.0f;
        for (const auto& n : notes) d = std::max(d, n.startMs + n.durMs);
        for (const auto& p : f0) d = std::max(d, p.ms);
        return d;
    }
};

// ---------------- 文本格式 (.vfs) ----------------
inline bool saveVfsText(const std::string& path, const VfsProject& p) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fprintf(f, "vfs %d\n", p.version);
    std::fprintf(f, "name %s\n", p.name.c_str());
    std::fprintf(f, "voice %s\n", p.voice.c_str());
    std::fprintf(f, "sr %d\n", p.sampleRate);
    std::fprintf(f, "tempo %.2f\n", (double)p.tempo);
    std::fprintf(f, "\n# 音符：lyric<TAB>start_ms<TAB>dur_ms<TAB>hz\n");
    std::fprintf(f, "[notes] %zu\n", p.notes.size());
    for (const auto& n : p.notes)
        std::fprintf(f, "%s\t%.1f\t%.1f\t%.2f\n", n.lyric.empty() ? "-" : n.lyric.c_str(),
                     (double)n.startMs, (double)n.durMs, (double)n.hz);
    std::fprintf(f, "\n# 音高控制点：ms<TAB>hz\n");
    std::fprintf(f, "[f0] %zu\n", p.f0.size());
    for (const auto& q : p.f0)
        std::fprintf(f, "%.1f\t%.2f\n", (double)q.ms, (double)q.hz);
    std::fclose(f);
    return true;
}

inline bool loadVfsText(const std::string& path, VfsProject& p) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char line[1024];
    int section = 0;          // 0 头，1 notes，2 f0
    size_t remain = 0;
    p = VfsProject{};
    while (std::fgets(line, sizeof line, f)) {
        std::string s(line);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        if (s.empty() || s[0] == '#') continue;
        if (s.rfind("[notes]", 0) == 0) { section = 1; remain = (size_t)std::atoi(s.c_str() + 7); continue; }
        if (s.rfind("[f0]", 0) == 0)   { section = 2; remain = (size_t)std::atoi(s.c_str() + 4); continue; }
        if (section == 0) {
            if (s.rfind("name ", 0) == 0) p.name = s.substr(5);
            else if (s.rfind("voice ", 0) == 0) p.voice = s.substr(6);
            else if (s.rfind("sr ", 0) == 0) p.sampleRate = std::atoi(s.c_str() + 3);
            else if (s.rfind("tempo ", 0) == 0) p.tempo = (float)std::atof(s.c_str() + 6);
            else if (s.rfind("vfs ", 0) == 0) p.version = std::atoi(s.c_str() + 4);
            continue;
        }
        if (section == 1) {
            const size_t t1 = s.find('\t');
            if (t1 == std::string::npos) continue;
            const size_t t2 = s.find('\t', t1 + 1);
            const size_t t3 = s.find('\t', t2 + 1);
            if (t2 == std::string::npos || t3 == std::string::npos) continue;
            VfsNote n;
            n.lyric = s.substr(0, t1);
            if (n.lyric == "-") n.lyric.clear();
            n.startMs = (float)std::atof(s.substr(t1 + 1, t2 - t1 - 1).c_str());
            n.durMs = (float)std::atof(s.substr(t2 + 1, t3 - t2 - 1).c_str());
            n.hz = (float)std::atof(s.substr(t3 + 1).c_str());
            p.notes.push_back(std::move(n));
            continue;
        }
        if (section == 2) {
            const size_t t = s.find('\t');
            if (t == std::string::npos) continue;
            VfsF0Point q;
            q.ms = (float)std::atof(s.substr(0, t).c_str());
            q.hz = (float)std::atof(s.substr(t + 1).c_str());
            p.f0.push_back(q);
        }
    }
    std::fclose(f);
    return true;
}

// ---------------- 二进制格式 (.vfsl) ----------------
namespace vfsl_detail {
inline void wr(FILE* f, const void* p, size_t n) { std::fwrite(p, 1, n, f); }
inline bool rd(FILE* f, void* p, size_t n) { return std::fread(p, 1, n, f) == n; }
inline void wrStr(FILE* f, const std::string& s) {
    const uint32_t n = (uint32_t)s.size();
    wr(f, &n, 4);
    if (n) wr(f, s.data(), n);
}
inline bool rdStr(FILE* f, std::string& s) {
    uint32_t n = 0;
    if (!rd(f, &n, 4) || n > (1u << 20)) return false;
    s.assign(n, '\0');
    return n == 0 || rd(f, &s[0], n);
}
}  // namespace vfsl_detail

inline bool saveVfsl(const std::string& path, const VfsProject& p) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    using namespace vfsl_detail;
    wr(f, "VFSL", 4);
    uint16_t ver = 1;
    uint16_t flags = 0;
    wr(f, &ver, 2); wr(f, &flags, 2);
    wrStr(f, p.name);
    wrStr(f, p.voice);
    int32_t sr = p.sampleRate;
    wr(f, &sr, 4);
    wr(f, &p.tempo, 4);
    const uint32_t nn = (uint32_t)p.notes.size();
    wr(f, &nn, 4);
    for (const auto& n : p.notes) {
        wr(f, &n.startMs, 4); wr(f, &n.durMs, 4); wr(f, &n.hz, 4);
        wrStr(f, n.lyric);
    }
    const uint32_t nf = (uint32_t)p.f0.size();
    wr(f, &nf, 4);
    for (const auto& q : p.f0) { wr(f, &q.ms, 4); wr(f, &q.hz, 4); }
    std::fclose(f);
    return true;
}

inline bool loadVfsl(const std::string& path, VfsProject& p) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    using namespace vfsl_detail;
    char magic[4];
    if (!rd(f, magic, 4) || std::memcmp(magic, "VFSL", 4) != 0) { std::fclose(f); return false; }
    uint16_t ver = 0, flags = 0;
    if (!rd(f, &ver, 2) || !rd(f, &flags, 2)) { std::fclose(f); return false; }
    p = VfsProject{};
    p.version = ver;
    if (!rdStr(f, p.name) || !rdStr(f, p.voice)) { std::fclose(f); return false; }
    int32_t sr = 44100;
    if (!rd(f, &sr, 4) || !rd(f, &p.tempo, 4)) { std::fclose(f); return false; }
    p.sampleRate = sr;
    uint32_t nn = 0;
    if (!rd(f, &nn, 4) || nn > (1u << 24)) { std::fclose(f); return false; }
    p.notes.resize(nn);
    for (auto& n : p.notes) {
        if (!rd(f, &n.startMs, 4) || !rd(f, &n.durMs, 4) || !rd(f, &n.hz, 4) ||
            !rdStr(f, n.lyric)) { std::fclose(f); return false; }
    }
    uint32_t nf = 0;
    if (!rd(f, &nf, 4) || nf > (1u << 24)) { std::fclose(f); return false; }
    p.f0.resize(nf);
    for (auto& q : p.f0)
        if (!rd(f, &q.ms, 4) || !rd(f, &q.hz, 4)) { std::fclose(f); return false; }
    std::fclose(f);
    return true;
}

}  // namespace vx
