// kt_vc2 —— 引擎映射表 + 输入偏移的变声
// 用法: kt_vc2 <params.txt> <out.wav> <voice> <baseF1> <baseF2> <baseF3> [pitch_scale]
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "voice.h"
#include "wav.h"
#include "tts/config.h"
#include "tts/synth_internal.h"
#include "tts/tts.h"

int main(int argc, char** argv) {
    if (argc < 7) { std::fprintf(stderr, "用法: kt_vc2 <params> <out> <voice> <bF1> <bF2> <bF3> [pitchScale]\n"); return 2; }
    FILE* f = std::fopen(argv[1], "r");
    if (!f) return 1;
    std::vector<std::vector<float>> rows; float a[13];
    while (std::fscanf(f, "%f %f %f %f %f %f %f %f %f %f %f %f %f",
                       &a[0],&a[1],&a[2],&a[3],&a[4],&a[5],&a[6],&a[7],
                       &a[8],&a[9],&a[10],&a[11],&a[12]) == 13)
        rows.emplace_back(a, a+13);
    std::fclose(f);
    if (rows.empty()) return 1;

    const std::string voice = argv[3];
    const float bF1 = (float)std::atof(argv[4]);
    const float bF2 = (float)std::atof(argv[5]);
    const float bF3 = (float)std::atof(argv[6]);
    const float pscale = argc > 7 ? (float)std::atof(argv[7]) : 1.0f;

    // 输入的中性声道：取中位数
    std::vector<float> m[5];
    for (auto& r : rows) if (r[2] > 100)
        for (int k = 0; k < 5; ++k) m[k].push_back(r[2 + 2*k]);
    if (m[0].empty()) return 1;
    auto med = [](std::vector<float>& v) { std::sort(v.begin(), v.end()); return v[v.size()/2]; };
    float nm[5]; for (int k = 0; k < 5; ++k) nm[k] = med(m[k]);

    tts::VoiceParams vp = tts::DefaultVoiceParams();
    vx::applyVoice(vx::voiceByName(voice), vp);
    vp.f0_scale = 1.0f;      // 变声默认保持原调，音高由 pscale 单独控制
    // 用 F3 的偏移比例带动 F4-F10，避免高频固定不变（蚊子声）
    const float hiRatio = std::clamp(bF3 / std::max(1.f, nm[2]), 0.6f, 1.8f);
    vp.f4 = 3800.f * hiRatio; vp.b4 = 260.f;
    vp.f5 = 4700.f * hiRatio; vp.b5 = 300.f;
    vp.f6 = 5800.f * hiRatio; vp.b6 = 340.f;
    vp.f7 = 6600.f * hiRatio; vp.f8 = 7600.f * hiRatio;
    vp.f9 = 8600.f * hiRatio; vp.f10 = 9800.f * hiRatio;

    const size_t n = rows.size();
    tts::synth_detail::ParamTracks tr; tr.n = n;
    std::vector<float> f1(n),f2(n),f3(n),b1(n),b2(n),b3(n),av(n),ah(n),af(n),
        nasal(n,0.f),fnp(n,0.f),fnz(n,0.f),fric(n,0.f),acc(n,0.f),f0(n);
    std::vector<uint8_t> major(n,0);
    float emax = 1e-6f; for (auto& r : rows) emax = std::max(emax, r[12]);
    // F4/F5 用输入均值套到目标比例（4k/5k），F6-F10 按同一比例上移
    float hi4 = 0.f;
    for (size_t i = 0; i < n; ++i) {
        auto& r = rows[i];
        float rr[5];
        for (int k = 0; k < 5; ++k) rr[k] = r[2+2*k] > 100 ? r[2+2*k]/nm[k] : 1.f;
        f1[i] = std::clamp(bF1 * rr[0], 180.f, 1200.f);
        f2[i] = std::clamp(bF2 * rr[1], 600.f, 3000.f);
        f3[i] = std::clamp(bF3 * rr[2], 1500.f, 4200.f);
        b1[i] = 80; b2[i] = 110; b3[i] = 160;
        hi4 += 0; (void)0;
        const float e = std::min(1.f, r[12] / (emax * 0.4f));
        av[i] = e; ah[i] = e * 0.01f; af[i] = 0.f;
        f0[i] = r[1] * pscale;
    }
    tr.f1=f1.data(); tr.f2=f2.data(); tr.f3=f3.data();
    tr.b1=b1.data(); tr.b2=b2.data(); tr.b3=b3.data();
    tr.av=av.data(); tr.af=af.data(); tr.ah=ah.data();
    tr.nasal=nasal.data(); tr.fnp=fnp.data(); tr.fnz=fnz.data();
    tr.fric_cf=fric.data(); tr.accent=acc.data(); tr.f0=f0.data(); tr.major=major.data();

    tts::KlattSynth synth(22050.f, tts::synth_detail::MakeKlattParams(vp));
    std::vector<float> pcm; std::vector<float> buf(110);
    for (size_t i = 0; i < n; ++i) {
        auto cur = tts::synth_detail::FrameAt(tr, i);
        auto nxt = tts::synth_detail::FrameAt(tr, std::min(n-1, i+1));
        synth.RenderFrame(cur, nxt, 110, buf.data());
        pcm.insert(pcm.end(), buf.begin(), buf.end());
    }
    float pk = 1e-6f; for (float v : pcm) pk = std::max(pk, std::fabs(v));
    for (float& v : pcm) v = std::clamp(v * (0.9f/pk), -0.95f, 0.95f);
    vx::writeWav16(argv[2], pcm, 22050);
    std::printf("中性 %.0f/%.0f/%.0f/%.0f/%.0f -> 引擎 %.0f/%.0f/%.0f  高频×%.2f  %.2fs\n",
                nm[0], nm[1], nm[2], nm[3], nm[4], bF1, bF2, bF3, hiRatio, pcm.size()/22050.0);
    return 0;
}
