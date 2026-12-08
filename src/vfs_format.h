// VoxForge 工程存档 .vfs(文本) / .vfsl(二进制)
//
// 设计目标：文件头记全局信息与轨道数，每条人声轨道记录完整合成参数，
// 换设备只要装了引擎就能 1:1 还原音色。
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace vx {

// 一条轨道上的合成器参数（与 tts::VoiceParams 一一对应）
struct VfsVoice {
    std::string voice = "male";   // 预设名
    float f0Scale = 1.0f;
    float formantScale = 1.0f;
    float bwsScale = 1.0f;
    float tiltDb = 6.0f;
    float breath = 0.02f;
    float f0Start = 118.0f;
    float hfBoostDb = 0.0f;
    float f6Scale = 1.0f;
    float f7Scale = 1.0f;
    float lfRd = 0.0f;            // 0 = Rosenberg
    float jitter = 0.0022f;
    float shimmer = 0.012f;
    float glottalOpen = 0.40f;
    float hfTrack = 1.0f;         // F7-F10 跟随 F3/F4
};

struct VfsNote {
    float startMs = 0.0f;
    float durMs = 400.0f;
    float hz = 262.0f;
    std::string lyric;
};

struct VfsF0Point { float ms = 0.0f; float hz = 0.0f; };

struct VfsTrack {
    std::string name = "轨道";
    VfsVoice voice;
    float gain = 1.0f;
    float pan = 0.0f;
    bool mute = false;
    std::vector<VfsNote> notes;
    std::vector<VfsF0Point> f0;

    float endMs() const {
        float d = 0.0f;
        for (const auto& n : notes) d = std::max(d, n.startMs + n.durMs);
        for (const auto& p : f0) d = std::max(d, p.ms);
        return d;
    }
};

struct VfsProject {
    int version = 2;
    std::string name = "未命名";
    std::string author;
    float tempo = 120.0f;
    std::string timesig = "4/4";
    int sampleRate = 44100;
    std::vector<VfsTrack> tracks;

    float durationMs() const {
        float d = 0.0f;
        for (const auto& t : tracks) d = std::max(d, t.endMs());
        return d;
    }
    size_t noteCount() const {
        size_t n = 0;
        for (const auto& t : tracks) n += t.notes.size();
        return n;
    }
};

// ---------------- 文本 ----------------
inline bool saveVfsText(const std::string& path, const VfsProject& p) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fprintf(f, "vfs %d\n", p.version);
    std::fprintf(f, "name %s\n", p.name.c_str());
    if (!p.author.empty()) std::fprintf(f, "author %s\n", p.author.c_str());
    std::fprintf(f, "tempo %.2f\n", (double)p.tempo);
    std::fprintf(f, "timesig %s\n", p.timesig.c_str());
    std::fprintf(f, "sr %d\n", p.sampleRate);
    std::fprintf(f, "tracks %zu\n", p.tracks.size());

    for (size_t ti = 0; ti < p.tracks.size(); ++ti) {
        const auto& t = p.tracks[ti];
        const auto& v = t.voice;
        std::fprintf(f, "\n[track %zu]\n", ti);
        std::fprintf(f, "name %s\n", t.name.c_str());
        std::fprintf(f, "voice %s\n", v.voice.c_str());
        std::fprintf(f, "f0scale %.4f\nformant %.4f\nbw %.4f\ntilt %.2f\nbreath %.3f\n",
                     (double)v.f0Scale, (double)v.formantScale, (double)v.bwsScale,
                     (double)v.tiltDb, (double)v.breath);
        std::fprintf(f, "f0start %.1f\nhfboost %.2f\nf6 %.3f\nf7 %.3f\nlfrd %.2f\n",
                     (double)v.f0Start, (double)v.hfBoostDb, (double)v.f6Scale,
                     (double)v.f7Scale, (double)v.lfRd);
        std::fprintf(f, "jitter %.5f\nshimmer %.5f\nopen %.3f\nhftrack %.3f\n",
                     (double)v.jitter, (double)v.shimmer, (double)v.glottalOpen,
                     (double)v.hfTrack);
        std::fprintf(f, "gain %.3f\npan %.3f\nmute %d\n",
                     (double)t.gain, (double)t.pan, t.mute ? 1 : 0);
        std::fprintf(f, "[notes] %zu\n", t.notes.size());
        for (const auto& n : t.notes)
            std::fprintf(f, "%s\t%.1f\t%.1f\t%.2f\n", n.lyric.empty() ? "-" : n.lyric.c_str(),
                         (double)n.startMs, (double)n.durMs, (double)n.hz);
        std::fprintf(f, "[f0] %zu\n", t.f0.size());
        for (const auto& q : t.f0)
            std::fprintf(f, "%.1f\t%.2f\n", (double)q.ms, (double)q.hz);
    }
    std::fclose(f);
    return true;
}

inline bool loadVfsText(const std::string& path, VfsProject& p) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char line[1024];
    int section = 0;             // 0 头, 1 轨道参数, 2 notes, 3 f0
    p = VfsProject{};
    VfsTrack* cur = nullptr;
    while (std::fgets(line, sizeof line, f)) {
        std::string s(line);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        if (s.empty() || s[0] == '#') continue;
        if (s.rfind("[track", 0) == 0) {
            p.tracks.emplace_back();
            cur = &p.tracks.back();
            section = 1;
            continue;
        }
        if (s.rfind("[notes]", 0) == 0) { section = 2; continue; }
        if (s.rfind("[f0]", 0) == 0) { section = 3; continue; }

        if (section == 0) {
            if (s.rfind("vfs ", 0) == 0) p.version = std::atoi(s.c_str() + 4);
            else if (s.rfind("name ", 0) == 0) p.name = s.substr(5);
            else if (s.rfind("author ", 0) == 0) p.author = s.substr(7);
            else if (s.rfind("tempo ", 0) == 0) p.tempo = (float)std::atof(s.c_str() + 6);
            else if (s.rfind("timesig ", 0) == 0) p.timesig = s.substr(8);
            else if (s.rfind("sr ", 0) == 0) p.sampleRate = std::atoi(s.c_str() + 3);
            continue;
        }
        if (!cur) continue;
        if (section == 1) {
            auto val = [&](const char* k, float& dst) {
                const size_t n = std::strlen(k);
                if (s.rfind(k, 0) == 0) { dst = (float)std::atof(s.c_str() + n); return true; }
                return false;
            };
            if (s.rfind("name ", 0) == 0) cur->name = s.substr(5);
            else if (s.rfind("voice ", 0) == 0) cur->voice.voice = s.substr(6);
            else if (val("f0scale ", cur->voice.f0Scale)) {}
            else if (val("formant ", cur->voice.formantScale)) {}
            else if (val("bw ", cur->voice.bwsScale)) {}
            else if (val("tilt ", cur->voice.tiltDb)) {}
            else if (val("breath ", cur->voice.breath)) {}
            else if (val("f0start ", cur->voice.f0Start)) {}
            else if (val("hfboost ", cur->voice.hfBoostDb)) {}
            else if (val("f6 ", cur->voice.f6Scale)) {}
            else if (val("f7 ", cur->voice.f7Scale)) {}
            else if (val("lfrd ", cur->voice.lfRd)) {}
            else if (val("jitter ", cur->voice.jitter)) {}
            else if (val("shimmer ", cur->voice.shimmer)) {}
            else if (val("open ", cur->voice.glottalOpen)) {}
            else if (val("hftrack ", cur->voice.hfTrack)) {}
            else if (val("gain ", cur->gain)) {}
            else if (val("pan ", cur->pan)) {}
            else if (s.rfind("mute ", 0) == 0) cur->mute = std::atoi(s.c_str() + 5) != 0;
            continue;
        }
        if (section == 2) {
            const size_t t1 = s.find('\t');
            if (t1 == std::string::npos) continue;
            const size_t t2 = s.find('\t', t1 + 1), t3 = s.find('\t', t2 + 1);
            if (t2 == std::string::npos || t3 == std::string::npos) continue;
            VfsNote n;
            n.lyric = s.substr(0, t1);
            if (n.lyric == "-") n.lyric.clear();
            n.startMs = (float)std::atof(s.substr(t1 + 1, t2 - t1 - 1).c_str());
            n.durMs = (float)std::atof(s.substr(t2 + 1, t3 - t2 - 1).c_str());
            n.hz = (float)std::atof(s.substr(t3 + 1).c_str());
            cur->notes.push_back(std::move(n));
            continue;
        }
        if (section == 3) {
            const size_t t = s.find('\t');
            if (t == std::string::npos) continue;
            VfsF0Point q;
            q.ms = (float)std::atof(s.substr(0, t).c_str());
            q.hz = (float)std::atof(s.substr(t + 1).c_str());
            cur->f0.push_back(q);
        }
    }
    std::fclose(f);
    return !p.tracks.empty();
}

// ---------------- 二进制 ----------------
namespace vfsl_detail {
inline void wr(FILE* f, const void* p, size_t n) { std::fwrite(p, 1, n, f); }
inline bool rd(FILE* f, void* p, size_t n) { return std::fread(p, 1, n, f) == n; }
inline void wstr(FILE* f, const std::string& s) {
    const uint32_t n = (uint32_t)s.size();
    wr(f, &n, 4);
    if (n) wr(f, s.data(), n);
}
inline bool rstr(FILE* f, std::string& s) {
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
    const uint16_t ver = 2, flags = 0;
    wr(f, &ver, 2); wr(f, &flags, 2);
    wstr(f, p.name); wstr(f, p.author);
    wr(f, &p.tempo, 4);
    wstr(f, p.timesig);
    const int32_t sr = p.sampleRate;
    wr(f, &sr, 4);
    const uint32_t nt = (uint32_t)p.tracks.size();
    wr(f, &nt, 4);
    for (const auto& t : p.tracks) {
        wstr(f, t.name);
        wstr(f, t.voice.voice);
        wr(f, &t.voice.f0Scale, 4); wr(f, &t.voice.formantScale, 4);
        wr(f, &t.voice.bwsScale, 4); wr(f, &t.voice.tiltDb, 4);
        wr(f, &t.voice.breath, 4); wr(f, &t.voice.f0Start, 4);
        wr(f, &t.voice.hfBoostDb, 4); wr(f, &t.voice.f6Scale, 4);
        wr(f, &t.voice.f7Scale, 4); wr(f, &t.voice.lfRd, 4);
        wr(f, &t.voice.jitter, 4); wr(f, &t.voice.shimmer, 4);
        wr(f, &t.voice.glottalOpen, 4); wr(f, &t.voice.hfTrack, 4);
        wr(f, &t.gain, 4); wr(f, &t.pan, 4);
        const uint8_t mute = t.mute ? 1 : 0;
        wr(f, &mute, 1);
        const uint32_t nn = (uint32_t)t.notes.size();
        wr(f, &nn, 4);
        for (const auto& n : t.notes) {
            wr(f, &n.startMs, 4); wr(f, &n.durMs, 4); wr(f, &n.hz, 4);
            wstr(f, n.lyric);
        }
        const uint32_t nf = (uint32_t)t.f0.size();
        wr(f, &nf, 4);
        for (const auto& q : t.f0) { wr(f, &q.ms, 4); wr(f, &q.hz, 4); }
    }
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
    if (!rstr(f, p.name) || !rstr(f, p.author)) { std::fclose(f); return false; }
    if (!rd(f, &p.tempo, 4) || !rstr(f, p.timesig)) { std::fclose(f); return false; }
    int32_t sr = 44100;
    if (!rd(f, &sr, 4)) { std::fclose(f); return false; }
    p.sampleRate = sr;
    uint32_t nt = 0;
    if (!rd(f, &nt, 4) || nt > 4096) { std::fclose(f); return false; }
    p.tracks.resize(nt);
    for (auto& t : p.tracks) {
        if (!rstr(f, t.name) || !rstr(f, t.voice.voice)) { std::fclose(f); return false; }
        auto& v = t.voice;
        if (!rd(f, &v.f0Scale, 4) || !rd(f, &v.formantScale, 4) ||
            !rd(f, &v.bwsScale, 4) || !rd(f, &v.tiltDb, 4) ||
            !rd(f, &v.breath, 4) || !rd(f, &v.f0Start, 4) ||
            !rd(f, &v.hfBoostDb, 4) || !rd(f, &v.f6Scale, 4) ||
            !rd(f, &v.f7Scale, 4) || !rd(f, &v.lfRd, 4) ||
            !rd(f, &v.jitter, 4) || !rd(f, &v.shimmer, 4) ||
            !rd(f, &v.glottalOpen, 4) || !rd(f, &v.hfTrack, 4) ||
            !rd(f, &t.gain, 4) || !rd(f, &t.pan, 4)) { std::fclose(f); return false; }
        uint8_t mute = 0;
        if (!rd(f, &mute, 1)) { std::fclose(f); return false; }
        t.mute = mute != 0;
        uint32_t nn = 0;
        if (!rd(f, &nn, 4) || nn > (1u << 24)) { std::fclose(f); return false; }
        t.notes.resize(nn);
        for (auto& n : t.notes)
            if (!rd(f, &n.startMs, 4) || !rd(f, &n.durMs, 4) ||
                !rd(f, &n.hz, 4) || !rstr(f, n.lyric)) { std::fclose(f); return false; }
        uint32_t nf = 0;
        if (!rd(f, &nf, 4) || nf > (1u << 24)) { std::fclose(f); return false; }
        t.f0.resize(nf);
        for (auto& q : t.f0)
            if (!rd(f, &q.ms, 4) || !rd(f, &q.hz, 4)) { std::fclose(f); return false; }
    }
    std::fclose(f);
    return true;
}

}  // namespace vx
