// 多轨渲染：歌词 → 音素 → Klatt → 混音
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "cantonese.h"
#include "pitch_curve.h"
#include "pan.h"
#include "vfs_format.h"
#include "voice.h"

#include "tts/config.h"
#include "tts/synth_internal.h"
#include "tts/tts.h"

namespace vx {

struct RenderResult {
    bool ok = false;
    std::string error;
    std::vector<float> left, right;
    int sampleRate = 44100;
    float durationSec = 0;
    int skippedNotes = 0;
};


namespace pinyin {

// 声母 → 引擎音素名
inline std::string initialOf(const std::string& py, size_t& used) {
    static const struct { const char* py; const char* ph; } kInit[] = {
        {"zh", "ʈʂ"}, {"ch", "ʈʂʰ"}, {"sh", "ʂ"},
        {"b", "p"}, {"p", "pʰ"}, {"m", "m"}, {"f", "f"},
        {"d", "t"}, {"t", "tʰ"}, {"n", "n"}, {"l", "l"},
        {"g", "k"}, {"k", "kʰ"}, {"h", "h"},
        {"j", "tɕ"}, {"q", "tɕʰ"}, {"x", "ɕ"},
        {"r", "ɻ"}, {"z", "ts"}, {"c", "tsʰ"}, {"s", "s"},
    };
    for (const auto& e : kInit) {
        const std::string k = e.py;
        if (py.size() >= k.size() && py.compare(0, k.size(), k) == 0) {
            used = k.size();
            return e.ph;
        }
    }
    used = 0;
    return {};
}

// 韵母 → 音素序列
inline std::vector<std::string> finalOf(const std::string& f) {
    static const struct { const char* py; std::vector<const char*> ph; } kFin[] = {
        {"iang", {"i", "ɑ", "ŋ"}}, {"iong", {"y", "ʊ", "ŋ"}},
        {"uang", {"ʊ", "ɑ", "ŋ"}}, {"ueng", {"ʊ", "ə", "ŋ"}},
        {"ang", {"ɑ", "ŋ"}}, {"eng", {"ə", "ŋ"}}, {"ing", {"i", "ŋ"}},
        {"ong", {"ʊ", "ŋ"}}, {"ian", {"i", "ɛ", "n"}}, {"iao", {"i", "ɑ", "ʊ"}},
        {"iou", {"i", "o", "ʊ"}}, {"iu", {"i", "o", "ʊ"}},
        {"uai", {"ʊ", "ɑ", "i"}}, {"uei", {"ʊ", "e", "i"}}, {"ui", {"ʊ", "e", "i"}},
        {"van", {"y", "ɛ", "n"}}, {"uen", {"ʊ", "ə", "n"}}, {"un", {"ʊ", "ə", "n"}},
        {"ai", {"ɑ", "i"}}, {"ei", {"e", "i"}}, {"ao", {"ɑ", "ʊ"}},
        {"ou", {"o", "ʊ"}}, {"an", {"ɑ", "n"}}, {"en", {"ə", "n"}},
        {"ia", {"i", "ɑ"}}, {"ie", {"i", "ɛ"}}, {"ua", {"ʊ", "ɑ"}},
        {"uo", {"ʊ", "ɔ"}}, {"ue", {"y", "ɛ"}}, {"ve", {"y", "ɛ"}},
        {"er", {"ɝ"}}, {"a", {"ɑ"}}, {"o", {"ɔ"}}, {"e", {"ə"}},
        {"i", {"i"}}, {"u", {"ʊ"}}, {"v", {"y"}},
    };
    for (const auto& e : kFin) {
        if (f == e.py) return std::vector<std::string>(e.ph.begin(), e.ph.end());
    }
    return {};
}

}  // namespace pinyin

namespace render_detail {

inline void applyVoiceParams(const VfsVoice& v, tts::VoiceParams& p) {
    p.f0_scale = v.f0Scale;
    p.formant_scale = v.formantScale;
    p.bw_scale = v.bwsScale;
    p.source_tilt_db = v.tiltDb;
    p.breath = v.breath;
    p.f0_start = v.f0Start;
    p.hf_boost_db = v.hfBoostDb;
    p.f6 = v.f6Scale > 0 ? 6500.0f : -1.0f;
    p.lf_rd = v.lfRd > 0.0f ? v.lfRd : -1.0f;
    p.jitter = v.jitter;
    p.shimmer = v.shimmer;
    p.glottal_open = v.glottalOpen;
    p.hf_track = v.hfTrack;
    p.drive = 0.0f;
}

}  // namespace render_detail

// 两轨混合（等功率 + 0.3ms ITD）
inline void mixTrack(std::vector<float>& L, std::vector<float>& R,
                     const std::vector<float>& mono, float gain, float pan) {
    const size_t n = std::min(L.size(), mono.size());
    const float a = (pan + 1.0f) * 0.5f;
    const float gL = std::cos(a * 1.5707963f);
    const float gR = std::sin(a * 1.5707963f);
    const int d = (int)(0.0003f * 44100.0f * pan);
    for (size_t i = 0; i < n; ++i) {
        const size_t sL = d > 0 ? (i >= (size_t)d ? i - (size_t)d : 0) : i;
        const size_t sR = d < 0 ? (i >= (size_t)(-d) ? i - (size_t)(-d) : 0) : i;
        L[i] += mono[sL] * gain * gL;
        R[i] += mono[sR] * gain * gR;
    }
}

// 汉字 → 拼音（首次调用时加载 data/g2p_char.txt）
inline const std::string* lookupPinyin(const std::string& ch) {
    static std::map<std::string, std::string> dict;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        const char* paths[] = {
            "data/g2p_char.txt",
            "../data/g2p_char.txt",
            "/root/workspace/VoxSynth/data/g2p_char.txt",
        };
        for (const char* p : paths) {
            FILE* f = std::fopen(p, "rb");
            if (!f) continue;
            char line[512];
            while (std::fgets(line, sizeof line, f)) {
                std::string s2(line);
                const size_t tab = s2.find('\t');
                if (tab == std::string::npos) continue;
                std::string key = s2.substr(0, tab);
                std::string val = s2.substr(tab + 1);
                const size_t comma = val.find(',');
                if (comma != std::string::npos) val = val.substr(0, comma);
                const size_t colon = val.find(':');
                if (colon != std::string::npos) val = val.substr(0, colon);
                if (!key.empty() && !val.empty()) dict[key] = val;
            }
            std::fclose(f);
            break;
        }
    }
    auto it = dict.find(ch);
    return it == dict.end() ? nullptr : &it->second;
}

inline RenderResult renderProject(const VfsProject& proj, int maxTracks) {
    RenderResult res;
    if (proj.tracks.empty()) { res.error = "工程里还没有轨道"; return res; }
    if ((int)proj.tracks.size() > maxTracks) {
        res.error = "轨道数超过当前设备上限（" + std::to_string(maxTracks) + "）";
        return res;
    }
    const int sr = proj.sampleRate > 8000 ? proj.sampleRate : 44100;
    res.sampleRate = sr;

    double endMs = 0;
    for (const auto& t : proj.tracks) endMs = std::max(endMs, (double)t.endMs());
    if (endMs <= 0) { res.error = "工程里还没有音符"; return res; }
    endMs += 300.0;

    const size_t total = (size_t)(endMs / 1000.0 * sr) + 1;
    res.left.assign(total, 0.0f);
    res.right.assign(total, 0.0f);

    for (const auto& tr : proj.tracks) {
        if (tr.mute) continue;
        if (tr.notes.empty()) continue;

        tts::VoiceParams vp = tts::DefaultVoiceParams();
        render_detail::applyVoiceParams(tr.voice, vp);
        if (const auto* preset = &voiceByName(tr.voice.voice);
            !preset->name.empty()) {
            // 预设提供缺省值，工程值优先
            if (tr.voice.f0Scale == 0.0f) vp.f0_scale = preset->f0Scale;
        }

        // 歌词 → 音素
        std::vector<std::string> phones;
        int skipped = 0;
        for (const auto& n : tr.notes) {
            if (n.lyric.empty()) { ++skipped; continue; }
            auto yue = cantonese::toPhones(n.lyric);
            if (!yue.empty()) {
                phones.insert(phones.end(), yue.begin(), yue.end());
                continue;
            }
            // 汉字 → 拼音（运行时字典）
            if (!n.lyric.empty() && (unsigned char)n.lyric[0] >= 0xE0) {
                if (const std::string* py = lookupPinyin(n.lyric)) {
                    size_t used = 0;
                    const std::string ini = pinyin::initialOf(*py, used);
                    if (!ini.empty()) phones.push_back(ini);
                    auto fin = pinyin::finalOf(py->substr(used));
                    phones.insert(phones.end(), fin.begin(), fin.end());
                    continue;
                }
            }
            // 单字母/拼音：n/i 形式
            std::string field = n.lyric;
            size_t p = 0;
            bool any = false;
            while (p <= field.size()) {
                const size_t q = field.find('/', p);
                const std::string part =
                    field.substr(p, (q == std::string::npos ? field.size() : q) - p);
                if (!part.empty()) { phones.push_back(part); any = true; }
                if (q == std::string::npos) break;
                p = q + 1;
            }
            if (!any) ++skipped;
        }
        res.skippedNotes += skipped;
        if (phones.empty()) continue;

        auto segs = tts::synth_detail::BuildSegments(phones, vp);
        float natural = 0.0f;
        for (const auto& s : segs) natural += s.dur_ms;
        const float scale = natural > 1.0f ? (float)(endMs / natural) : 1.0f;
        const size_t nFrames = tts::synth_detail::CountFrames(segs, scale);
        if (!nFrames) continue;

        tts::synth_detail::ParamTracks pt;
        pt.n = nFrames;
        std::vector<float> f1(nFrames), f2(nFrames), f3(nFrames), b1(nFrames), b2(nFrames),
            b3(nFrames), av(nFrames), af(nFrames), ah(nFrames), nasal(nFrames),
            fnp(nFrames), fnz(nFrames), fric(nFrames), acc(nFrames), f0(nFrames);
        std::vector<uint8_t> major(nFrames, 0);
        pt.f1 = f1.data(); pt.f2 = f2.data(); pt.f3 = f3.data();
        pt.b1 = b1.data(); pt.b2 = b2.data(); pt.b3 = b3.data();
        pt.av = av.data(); pt.af = af.data(); pt.ah = ah.data();
        pt.nasal = nasal.data(); pt.fnp = fnp.data(); pt.fnz = fnz.data();
        pt.fric_cf = fric.data(); pt.accent = acc.data(); pt.f0 = f0.data();
        pt.major = major.data();
        tts::synth_detail::FillParamTracks(segs, vp, scale, false, pt);

        // 音高：工程 F0 控制点或默认音高线
        std::vector<PitchNote> pn;
        for (const auto& n : tr.notes) {
            PitchNote x;
            x.startSec = n.startMs / 1000.0;
            x.durSec = std::max(0.05f, n.durMs / 1000.0f);
            x.hz = n.hz > 1.0f ? n.hz : 220.0f;
            pn.push_back(x);
        }
        auto curve = defaultPitchCurve(pn, endMs / 1000.0);
        for (size_t i = 0; i < nFrames; ++i)
            f0[i] = (i < curve.size() ? curve[i] : 220.0f) * vp.f0_scale;

        tts::KlattSynth synth((float)sr, tts::synth_detail::MakeKlattParams(vp));
        const int spf = (int)(sr * 0.005);
        std::vector<float> buf((size_t)spf);
        std::vector<float> mono;
        mono.reserve(nFrames * (size_t)spf);
        for (size_t i = 0; i < nFrames; ++i) {
            auto cur = tts::synth_detail::FrameAt(pt, i);
            auto nxt = tts::synth_detail::FrameAt(pt, std::min(nFrames - 1, i + 1));
            synth.RenderFrame(cur, nxt, spf, buf.data());
            mono.insert(mono.end(), buf.begin(), buf.end());
        }
        mixTrack(res.left, res.right, mono, tr.gain, tr.pan);
    }

    float peak = 1e-6f;
    for (size_t i = 0; i < res.left.size(); ++i)
        peak = std::max(peak, std::max(std::fabs(res.left[i]), std::fabs(res.right[i])));
    const float g = 0.92f / peak;
    for (size_t i = 0; i < res.left.size(); ++i) {
        res.left[i] = std::max(-0.98f, std::min(0.98f, res.left[i] * g));
        res.right[i] = std::max(-0.98f, std::min(0.98f, res.right[i] * g));
    }
    res.durationSec = (float)res.left.size() / (float)sr;
    res.ok = true;
    return res;
}

}  // namespace vx
