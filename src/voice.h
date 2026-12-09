// 多声线预设
//
// 声线不是「换个人重新录」，而是同一套音素表的参数缩放：
//   f0_scale       整体音高倍数
//   formant_scale  共振峰整体缩放（声道长度差异，别超过 ±15%）
//   breath         气声量
//   tilt_db        声源频谱倾斜（越大越柔）
//
// 注意：f0_start 是绝对起始频率，不再跟着 f0_scale 一起缩，
// 否则男声会掉到 60Hz 变成恐龙叫。
#pragma once
#include "tts/config.h"
#include <string>

namespace vx {

struct VoicePreset {
    std::string name;
    float f0Scale = 1.0f;
    float formantScale = 1.0f;
    float breath = 0.0f;
    float tiltDb = 6.0f;
    float f0Start = 118.0f;
    float bwScale = 1.0f;
    float hfBoostDb = 0.0f;    // 高频搁架提升（男声提亮用）      // 共振峰带宽缩放（女声更宽）
    float f6Scale = 1.0f;      // F6 乘法缩放（高频泛音位置）
    float f7Scale = 1.0f;      // F7 乘法缩放
    float lfRd = 0.0f;
    float power = 0.5f;     // 力度 0 弱声 .. 1 嘶吼
    float drive = 0.0f;      // 0 正常 .. 1 嘶吼         // LF 声门形状（0 = 用默认 0.5，越小越亮）
};

inline const VoicePreset& voiceByName(const std::string& n) {
    static const VoicePreset kMale{"male", 0.58f, 1.06f, 0.05f, 3.5f, 110.0f, 1.10f, 0.0f, 1.00f, 1.00f, 0.0f, 0.55f};
    static const VoicePreset kFemale{"female", 1.62f, 1.20f, 0.12f, 6.0f, 210.0f, 1.30f, 0.0f, 1.06f, 1.08f, 0.0f, 0.45f};
    static const VoicePreset kChild{"child", 1.00f, 1.24f, 0.10f, 7.0f, 240.0f, 1.28f, 0.0f, 1.00f, 1.04f, 0.0f, 0.50f};
    static const VoicePreset kNeutral{"neutral", 1.0f, 1.0f, 0.02f, 6.0f, 118.0f, 1.00f, 0.0f, 1.00f, 1.00f, 0.0f, 0.50f};
    if (n == "male") return kMale;
    if (n == "female") return kFemale;
    if (n == "child") return kChild;
    return kNeutral;
}

// 把预设写进引擎的 VoiceParams
inline void applyVoice(const VoicePreset& v, tts::VoiceParams& p) {
    p.f0_scale = v.f0Scale;
    p.formant_scale = v.formantScale;
    p.bw_scale = v.bwScale;
    p.hf_boost_db = v.hfBoostDb;
    if (v.lfRd > 0.0f) p.lf_rd = v.lfRd;
    p.drive = v.drive;
    p.power = v.power;
    p.breath = v.breath;
    p.source_tilt_db = v.tiltDb;
    p.f0_start = v.f0Start;
    p.f0_end = v.f0Start * 0.97f;      // 句尾轻微下降，别太狠
    p.final_fall_hz = 6.0f;
    if (v.f6Scale != 1.0f) p.f6 *= v.f6Scale;
    if (v.f7Scale != 1.0f) p.f7 *= v.f7Scale;
}

}  // namespace vx
