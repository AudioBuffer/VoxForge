// kt_vc —— 参数化变声合成：读取逐帧参数，用 Klatt 重合成
// 用法: kt_vc <params.txt> <out.wav> [声线] [共振峰缩放] [倾斜dB] [drive]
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
    if (argc < 3) { std::fprintf(stderr, "用法: kt_vc <params> <out> [voice] [fscale] [tilt] [drive]\n"); return 2; }
    FILE* f = std::fopen(argv[1], "r");
    if (!f) { std::fprintf(stderr, "读不到 %s\n", argv[1]); return 1; }
    std::vector<std::vector<float>> rows;
    float a[9];
    while (std::fscanf(f, "%f %f %f %f %f %f %f %f %f",
                       &a[0],&a[1],&a[2],&a[3],&a[4],&a[5],&a[6],&a[7],&a[8]) == 9)
        rows.push_back(std::vector<float>(a, a+9));
    std::fclose(f);
    if (rows.empty()) { std::fprintf(stderr, "参数为空\n"); return 1; }

    const std::string voiceName = argc > 3 ? argv[3] : "female";
    const float fscale = argc > 4 ? (float)std::atof(argv[4]) : 1.0f;
    const float tiltArg = argc > 5 ? (float)std::atof(argv[5]) : 0.0f;
    const float drive = argc > 6 ? (float)std::atof(argv[6]) : 0.0f;

    tts::VoiceParams vp = tts::DefaultVoiceParams();
    vx::applyVoice(vx::voiceByName(voiceName), vp);
    vp.source_tilt_db += tiltArg;
    vp.drive = drive;

    const size_t n = rows.size();
    tts::synth_detail::ParamTracks tr;
    tr.n = n;
    std::vector<float> f1(n), f2(n), f3(n), b1(n), b2(n), b3(n), av(n), af(n), ah(n),
        nasal(n, 0.f), fnp(n, 0.f), fnz(n, 0.f), fric(n, 0.f), acc(n, 0.f), f0(n);
    std::vector<uint8_t> major(n, 0);

    float emax = 1e-6f;
    for (auto& r : rows) emax = std::max(emax, r[8]);
    for (size_t i = 0; i < n; ++i) {
        auto& r = rows[i];
        f1[i] = r[2] * fscale; f2[i] = r[4] * fscale; f3[i] = r[6] * fscale;
        b1[i] = std::max(40.0f, r[3]); b2[i] = std::max(50.0f, r[5]); b3[i] = std::max(60.0f, r[7]);
        const float e = std::min(1.0f, r[8] / (emax * 0.5f));
        av[i] = e; ah[i] = e * 0.02f; af[i] = 0.f;
        f0[i] = r[1] * vp.f0_scale;
    }
    tr.f1=f1.data(); tr.f2=f2.data(); tr.f3=f3.data();
    tr.b1=b1.data(); tr.b2=b2.data(); tr.b3=b3.data();
    tr.av=av.data(); tr.af=af.data(); tr.ah=ah.data();
    tr.nasal=nasal.data(); tr.fnp=fnp.data(); tr.fnz=fnz.data();
    tr.fric_cf=fric.data(); tr.accent=acc.data(); tr.f0=f0.data(); tr.major=major.data();

    tts::KlattSynth synth(22050.0f, tts::synth_detail::MakeKlattParams(vp));
    std::vector<float> pcm;
    const int spf = 110;   // 5ms @ 22050
    std::vector<float> buf(spf);
    for (size_t i = 0; i < n; ++i) {
        auto cur = tts::synth_detail::FrameAt(tr, i);
        auto nxt = tts::synth_detail::FrameAt(tr, std::min(n-1, i+1));
        synth.RenderFrame(cur, nxt, spf, buf.data());
        pcm.insert(pcm.end(), buf.begin(), buf.end());
    }
    float pk = 1e-6f;
    for (float v : pcm) pk = std::max(pk, std::fabs(v));
    for (float& v : pcm) v = std::max(-0.95f, std::min(0.95f, v * (0.9f / pk)));
    vx::writeWav16(argv[2], pcm, 22050);
    std::printf("%s  %.2fs  %zu 帧  声线 %s  fscale %.2f\n", argv[2], pcm.size()/22050.0,
                n, voiceName.c_str(), fscale);
    return 0;
}
