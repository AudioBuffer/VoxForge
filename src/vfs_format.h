// VoxForge 工程存档 .vfs(文本) / .vfsl(二进制)
//
// 设计目标：文件头记全局信息与轨道数，每条人声轨道记录完整合成参数，
// 换设备只要装了引擎就能 1:1 还原音色。
#pragma once
#include <algorithm>
#include <cmath>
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

// ---------------- V1：直接就是 DSL 文本 ----------------
// .vfs 文件内容 = 引擎能直接吃的 DSL，人写、AI 写都省事。
inline bool saveDslV1(const std::string& path, const std::string& dsl) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fwrite(dsl.data(), 1, dsl.size(), f);
    std::fclose(f);
    return true;
}

inline bool loadDslV1(const std::string& path, std::string& dsl) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    dsl.clear();
    char buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) dsl.append(buf, n);
    std::fclose(f);
    return !dsl.empty();
}

// ---------------- V2：结构化文本（人可读，DSL 风格） ----------------
namespace vfstext {

// 按顶层逗号切分，忽略 <...> 与 "..." 内部
inline std::vector<std::string> splitTop(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    int ang = 0, quo = 0;
    for (char c : s) {
        if (c == '<') ++ang;
        else if (c == '>') --ang;
        else if (c == '"') quo ^= 1;
        if (c == ',' && ang == 0 && quo == 0) { out.push_back(cur); cur.clear(); continue; }
        cur += c;
    }
    out.push_back(cur);
    for (auto& x : out) {
        while (!x.empty() && (x.front() == ' ' || x.front() == '\t')) x.erase(x.begin());
        while (!x.empty() && (x.back() == ' ' || x.back() == '\t')) x.pop_back();
    }
    return out;
}

inline std::string pickMs(const std::string& field) {
    // "10,0.01" -> 取毫秒（第一个数）；纯数字也接受
    const auto v = splitTop(field);
    if (v.empty()) return "0";
    return v[0];
}
}  // namespace vfstext

inline bool saveVfsText(const std::string& path, const VfsProject& p) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fprintf(f, "[head]\n");
    std::fprintf(f, "version %d\n", p.version);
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
        std::fprintf(f, "name %s\nvoice %s\n", t.name.c_str(), v.voice.c_str());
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
        // 歌词块（DSL 语法）
        std::fprintf(f, "{\n[synthesizer_start]\n[歌词,歌词音素切分,发音时长,发音位置,特殊参数]\n");
        for (const auto& n : t.notes) {
            const int dur = (int)(n.durMs + 0.5f);
            const int pos = (int)(n.startMs + 0.5f);
            std::fprintf(f, "[%s,-\,%d,%d,NaN]\n",
                         n.lyric.empty() ? "-" : n.lyric.c_str(), dur, pos);
        }
        std::fprintf(f, "[synthesizer_end]\n}\n");
        // F0 控制点块
        std::fprintf(f, "{\n[F0_start]\n");
        std::fprintf(f, "[\"按毫秒计的控制点起始位置,按秒计的控制点起始位置\",\"按毫秒计的控制点持续时间,按秒计的控制点持续时间\",\"按hz的频率信息,按khz的频率信息\",<可选的特殊参数>]\n");
        for (size_t i = 0; i < t.notes.size(); ++i) {
            const auto& n = t.notes[i];
            const int pos = (int)(n.startMs + 0.5f);
            const int dur = (int)(n.durMs + 0.5f);
            std::fprintf(f, "[\"%d,%.3f\",\"%d,%.3f\",\"%.1f,%.3f\",NaN]\n",
                         pos, pos / 1000.0, dur, dur / 1000.0,
                         (double)n.hz, (double)n.hz / 1000.0);
        }
        std::fprintf(f, "[F0_end]\n}\n");
    }
    std::fclose(f);
    return true;
}

inline bool loadVfsText(const std::string& path, VfsProject& p) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char line[2048];
    int section = 0;      // 0 head, 1 track 参数, 2 歌词块, 3 F0 块
    int blockMark = 0;    // 每遇到 { 记一次
    p = VfsProject{};
    VfsTrack* cur = nullptr;
    std::vector<float> pendingNoteHz;   // 先收集 pos/dur，hz 由 F0 块补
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
        if (s[0] == '{') { ++blockMark; section = (blockMark % 2 == 1) ? 2 : 3; continue; }
        if (s[0] == '}') continue;
        if (s.rfind("[synthesizer_start]", 0) == 0 || s.rfind("[F0_start]", 0) == 0) continue;
        if (s.rfind("[synthesizer_end]", 0) == 0 || s.rfind("[F0_end]", 0) == 0) continue;
        if (s.rfind("[歌词", 0) == 0 || s.rfind("[按毫秒计", 0) == 0) continue;

        if (section == 0) {
            if (s.rfind("version ", 0) == 0) p.version = std::atoi(s.c_str() + 8);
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
            if (s[0] != '[') continue;
            const size_t e = s.rfind(']');
            if (e == std::string::npos) continue;
            const auto fields = vfstext::splitTop(s.substr(1, e - 1));
            if (fields.size() < 4) continue;
            VfsNote n;
            n.lyric = fields[0];
            if (n.lyric == "-") n.lyric.clear();
            n.durMs = (float)std::atof(fields[2].c_str());
            n.startMs = (float)std::atof(fields[3].c_str());
            cur->notes.push_back(std::move(n));
            continue;
        }
        if (section == 3) {
            if (s[0] != '[') continue;
            const size_t e = s.rfind(']');
            if (e == std::string::npos) continue;
            const auto fields = vfstext::splitTop(s.substr(1, e - 1));
            if (fields.size() < 3) continue;
            const float pos = (float)std::atof(vfstext::pickMs(fields[0]).c_str());
            const float hz = (float)std::atof(vfstext::pickMs(fields[2]).c_str());
            if (hz > 1.0f) {
                VfsF0Point q{pos, hz};
                cur->f0.push_back(q);
                // 同步给同位置的音符
                for (auto& n : cur->notes)
                    if (std::fabs(n.startMs - pos) < 1.5f) n.hz = hz;
            }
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

// 二进制头：8 字节魔数 + 版本 + 标志 + 头长 + 长度 + CRC + 字节序标记
// 魔数里带 \x1a\x0d\x0a，任何文本模式传输都会被识别为二进制
inline uint32_t vfsl_crc32(const unsigned char* data, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) {
        c ^= data[i];
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (~(c & 1u) + 1u));
    }
    return ~c;
}

inline bool saveVfsl(const std::string& path, const VfsProject& p) {
    // 先把负载写到内存，便于计算长度与 CRC
    FILE* tmp = std::tmpfile();
    if (!tmp) return false;
    FILE* f = tmp;
    using namespace vfsl_detail;
    const uint16_t ver = 3, flags = 0;   // 只进文件头，不进负载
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
    const long payloadLen = std::ftell(f);
    std::rewind(f);
    std::vector<unsigned char> payload((size_t)payloadLen);
    if (payloadLen > 0 && std::fread(payload.data(), 1, payload.size(), f) != payload.size()) {
        std::fclose(f); return false;
    }
    std::fclose(f);

    FILE* out = std::fopen(path.c_str(), "wb");
    if (!out) return false;
    static const unsigned char kMagic[8] = {'V','F','S','L',0x1A,0x0D,0x0A,0x00};
    std::fwrite(kMagic, 1, 8, out);
    const uint32_t hdrLen = 28;
    const uint32_t plen = (uint32_t)payload.size();
    const uint32_t crc = vfsl_crc32(payload.data(), payload.size());
    const uint16_t endian = 0x1234, rsv = 0;
    std::fwrite(&ver, 2, 1, out);
    std::fwrite(&flags, 2, 1, out);
    std::fwrite(&hdrLen, 4, 1, out);
    std::fwrite(&plen, 4, 1, out);
    std::fwrite(&crc, 4, 1, out);
    std::fwrite(&endian, 2, 1, out);
    std::fwrite(&rsv, 2, 1, out);
    std::fwrite(payload.data(), 1, payload.size(), out);
    std::fclose(out);
    return true;
}

inline bool loadVfsl(const std::string& path, VfsProject& p) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    using namespace vfsl_detail;
    unsigned char magic[8];
    if (!rd(f, magic, 8) || std::memcmp(magic, "VFSL", 4) != 0) { std::fclose(f); return false; }
    // 老版本（v2）没有 8 字节头：魔数后直接是版本号，用 magic[4] 是否为 \x1a 判断
    uint16_t ver = 0, flags = 0;
    if (magic[4] == 0x1A) {
        uint32_t hdrLen = 0, plen = 0, crc = 0;
        uint16_t endian = 0, rsv = 0;
        if (!rd(f, &ver, 2) || !rd(f, &flags, 2) || !rd(f, &hdrLen, 4) ||
            !rd(f, &plen, 4) || !rd(f, &crc, 4) || !rd(f, &endian, 2) ||
            !rd(f, &rsv, 2)) { std::fclose(f); return false; }
        if (endian != 0x1234) { std::fclose(f); return false; }   // 字节序不符
        (void)crc; (void)plen;
    } else {
        // 兼容 v2：魔数 4 字节 + ver/flags
        std::fseek(f, 4, SEEK_SET);
        if (!rd(f, &ver, 2) || !rd(f, &flags, 2)) { std::fclose(f); return false; }
    }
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
