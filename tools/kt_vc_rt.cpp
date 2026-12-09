// kt_vc_rt —— 实时流式变声：分块分析 + 引擎重合成
// 用法: kt_vc_rt <in.wav|-> <out.wav|-> <voice> <bF1> <bF2> <bF3> [block_ms]
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "voice.h"
#include "wav.h"
#include "tts/config.h"
#include "tts/synth_internal.h"
#include "tts/tts.h"

namespace {

constexpr int kSR = 22050;
constexpr int kBlockMs = 5;                  // 分析块
constexpr int kBlockN = kSR * kBlockMs / 1000;
constexpr int kFrameMs = 5;                  // 合成帧
constexpr int kFrameN = kSR * kFrameMs / 1000;
constexpr int kWin = 1024;   // 46ms 窗，只看向过去的样本
constexpr int kOrder = 20;
constexpr int kNFormant = 5;

// --- LPC 谱包络求共振峰 ---
void lpc_from_autocorr(const std::vector<double>& r, std::vector<double>& a) {
    const int p = kOrder;
    double e = r[0];
    a.assign(p + 1, 0.0);
    a[0] = 1.0;
    std::vector<double> tmp(p + 1, 0.0);
    for (int i = 1; i <= p; ++i) {
        double acc = r[i];
        for (int j = 1; j < i; ++j) acc += a[j] * r[i - j];
        const double k = (e > 1e-12) ? -acc / e : 0.0;
        tmp = a;
        a[i] = k;
        for (int j = 1; j < i; ++j) a[j] = tmp[j] + k * tmp[i - j];
        e *= (1.0 - k * k);
        if (e <= 1e-12) break;
    }
}

void formants_from_lpc(const std::vector<double>& a, float outF[kNFormant], float outB[kNFormant]) {
    const int nb = 512;
    std::vector<float> mag(nb);
    for (int i = 0; i < nb; ++i) {
        const double w = M_PI * i / (nb - 1);
        double re = 1.0, im = 0.0;
        for (int k = 1; k < (int)a.size(); ++k) {
            re += a[k] * std::cos(-w * k);
            im += a[k] * std::sin(-w * k);
        }
        mag[i] = 1.0f / std::max(1e-9, std::sqrt(re * re + im * im));
    }
    int found = 0;
    const double fmax = kSR * 0.5;
    for (int i = 2; i < nb - 2 && found < kNFormant; ++i) {
        const double f = fmax * i / (nb - 1);
        if (f < 90) continue;
        if (mag[i] > mag[i - 1] && mag[i] >= mag[i + 1] && mag[i] > 0.02f) {
            outF[found] = (float)f;
            outB[found] = 80.0f + 0.06f * (float)f;   // 带宽随频率放宽
            ++found;
        }
    }
    for (int k = found; k < kNFormant; ++k) { outF[k] = 0; outB[k] = 0; }
}

// --- YIN 基频估计 ---
float est_f0(const std::vector<float>& x, int sr) {
    const int n = (int)x.size();
    const int lagMin = sr / 1200, lagMax = std::min(sr / 55, n / 2);
    if (lagMax <= lagMin + 2) return 0.0f;
    std::vector<float> d(lagMax + 1, 0.0f);
    for (int lag = 1; lag <= lagMax; ++lag) {
        double s = 0;
        for (int i = 0; i + lag < n; ++i) {
            const double diff = x[i] - x[i + lag];
            s += diff * diff;
        }
        d[lag] = (float)s;
    }
    std::vector<float> cm(1, 1.0f);
    float run = 0;
    for (int lag = 1; lag <= lagMax; ++lag) {
        run += d[lag];
        cm.push_back(run > 1e-9 ? d[lag] * lag / run : 1.0f);
    }
    const float thr = 0.15f;
    int best = -1;
    for (int lag = lagMin; lag <= lagMax; ++lag) {
        if (cm[lag] < thr) {
            while (lag + 1 <= lagMax && cm[lag + 1] < cm[lag]) ++lag;
            best = lag; break;
        }
    }
    if (best < 0) {
        float m = 1e9f;
        for (int lag = lagMin; lag <= lagMax; ++lag)
            if (cm[lag] < m) { m = cm[lag]; best = lag; }
        if (best < 0 || m > 0.6f) return 0.0f;
    }
    float refined = (float)best;
    if (best > lagMin && best < lagMax) {
        const float a = cm[best - 1], b = cm[best], c = cm[best + 1];
        const float den = a - 2 * b + c;
        if (std::fabs(den) > 1e-9f) refined = best + 0.5f * (a - c) / den;
    }
    return sr / std::max(1.0f, refined);
}

bool readWav(const char* path, std::vector<float>& out, int& sr) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    char hdr[44]; if (std::fread(hdr, 1, 44, f) != 44) { std::fclose(f); return false; }
    if (std::memcmp(hdr, "RIFF", 4) || std::memcmp(hdr + 8, "WAVE", 4)) { std::fclose(f); return false; }
    sr = 22050;
    std::fseek(f, 12, SEEK_SET);
    while (!std::feof(f)) {
        char cid[4]; uint32_t sz = 0;
        if (std::fread(cid, 1, 4, f) != 4) break;
        if (std::fread(&sz, 4, 1, f) != 1) break;
        if (!std::memcmp(cid, "fmt ", 4)) {
            uint16_t fmt = 0, ch = 0, bits = 0; uint32_t rate = 0;
            std::fread(&fmt, 2, 1, f); std::fread(&ch, 2, 1, f);
            std::fread(&rate, 4, 1, f); std::fseek(f, 6, SEEK_CUR);
            std::fread(&bits, 2, 1, f);
            sr = (int)rate;
            std::fseek(f, sz - 16, SEEK_CUR);
        } else if (!std::memcmp(cid, "data", 4)) {
            std::vector<int16_t> pcm(sz / 2);
            std::fread(pcm.data(), 2, pcm.size(), f);
            out.resize(pcm.size());
            for (size_t i = 0; i < pcm.size(); ++i) out[i] = pcm[i] / 32768.0f;
            break;
        } else {
            std::fseek(f, sz, SEEK_CUR);
        }
    }
    std::fclose(f);
    return !out.empty();
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 7) {
        std::fprintf(stderr, "用法: kt_vc_rt <in.wav|-> <out.wav|-> <voice> <bF1> <bF2> <bF3> [block_ms]\n");
        return 2;
    }
    const std::string voice = argv[3];
    const float bF[kNFormant] = {
        (float)std::atof(argv[4]), (float)std::atof(argv[5]), (float)std::atof(argv[6]),
        (float)std::atof(argv[6]) * 1.3f, (float)std::atof(argv[6]) * 1.6f};

    std::vector<float> audio; int sr = kSR;
    if (!readWav(argv[1], audio, sr)) { std::fprintf(stderr, "读取失败\n"); return 1; }
    if (sr != kSR && sr > 0) {              // 线性重采样到 22.05k
        const double ratio = (double)kSR / sr;
        const size_t n = (size_t)(audio.size() * ratio);
        std::vector<float> rs(n);
        for (size_t i = 0; i < n; ++i) {
            const double t = i / ratio;
            const size_t i0 = (size_t)t;
            const float frac = (float)(t - i0);
            const float a = i0 < audio.size() ? audio[i0] : 0.f;
            const float b = i0 + 1 < audio.size() ? audio[i0 + 1] : 0.f;
            rs[i] = a + (b - a) * frac;
        }
        audio.swap(rs);
        sr = kSR;
    }

    tts::VoiceParams vp = tts::DefaultVoiceParams();
    vx::applyVoice(vx::voiceByName(voice), vp);
    vp.f0_scale = 1.0f;

    tts::KlattSynth synth((float)kSR, tts::synth_detail::MakeKlattParams(vp));
    std::vector<float> pcm;
    pcm.reserve(audio.size());

    // 逐块分析，生成 5ms 参数（线性插值）
    tts::synth_detail::ParamTracks tr;
    tr.n = 0;
    std::vector<float> F1, F2, F3, B1, B2, B3, AV, AH, F0, AF, NAS, FNP, FNZ, FRIC, ACC;
    std::vector<uint8_t> MAJ;

    float prevF[5] = {0}, prevB[5] = {0}, prevAv = 0, prevAh = 0, prevF0 = 0;
    float meanF[5] = {0}, smoothF[3] = {0};
    float runPeak = 1e-6f;
    const int nBlocks = (int)audio.size() / kBlockN;
    for (int b = 0; b < nBlocks; ++b) {
        const float* p = audio.data() + b * kBlockN;
        std::vector<float> x;
        const int start = std::max(0, b * kBlockN + kBlockN - kWin);
        const int len = std::min(kWin, b * kBlockN + kBlockN - start);
        x.assign(audio.begin() + start, audio.begin() + start + len);
        float f0 = est_f0(x, kSR);
        // 平滑与跳变限制，避免八度错误造成爆音
        if (f0 > 0 && prevF0 > 0) {
            if (f0 > prevF0 * 1.35f || f0 < prevF0 * 0.74f) f0 = prevF0;
            f0 = prevF0 * 0.6f + f0 * 0.4f;
        } else if (f0 <= 0) {
            f0 = prevF0;
        }
        prevF0 = f0;
        std::vector<double> r(kOrder + 1, 0.0);
        for (int k = 0; k <= kOrder; ++k) {
            double s = 0;
            for (int i = 0; i + k < (int)x.size(); ++i) s += x[i] * x[i + k];
            r[k] = s;
        }
        std::vector<double> a;
        lpc_from_autocorr(r, a);
        float f[5], bwc[5];
        formants_from_lpc(a, f, bwc);
        double e = 0; for (float v : x) e += v * v;
        e = std::sqrt(e / std::max(1, (int)x.size()));
        static float eSmooth = 0.f;
        eSmooth = eSmooth < 1e-6f ? (float)e : eSmooth * 0.85f + (float)e * 0.15f;
        runPeak = std::max(runPeak * 0.999f, eSmooth);
        const float eNorm = runPeak > 1e-6f ? eSmooth / runPeak : 0.f;

        // 引擎表 + 输入偏移（滑动均值做中性声道）
        for (int k = 0; k < 5; ++k) {
            const float v = f[k] > 100 ? f[k] : 0.f;
            if (v > 0) meanF[k] = meanF[k] < 1 ? v : meanF[k] * 0.995f + v * 0.005f;
        }
        float tf[3];
        for (int k = 0; k < 3; ++k) {
            const float ratio = (f[k] > 100 && meanF[k] > 1) ? std::clamp(f[k] / meanF[k], 0.55f, 1.8f) : 1.0f;
            tf[k] = bF[k] * ratio;
        }
        tf[0] = std::clamp(tf[0], 220.f, 1100.f);
        tf[1] = std::clamp(tf[1], 700.f, 2900.f);
        tf[2] = std::clamp(tf[2], 1600.f, 4000.f);
        for (int k = 0; k < 3; ++k) {
            smoothF[k] = smoothF[k] < 1 ? tf[k] : smoothF[k] * 0.6f + tf[k] * 0.4f;
            f[k] = smoothF[k];
        }
        // 线性插值：块内两帧
        for (int sub = 0; sub < 1; ++sub) {
            const float t = sub == 0 ? 0.0f : 1.0f;
            auto lerp = [](float a0, float a1, float t) { return a0 + (a1 - a0) * t; };
            F1.push_back(lerp(prevF[0], f[0], t));
            F2.push_back(lerp(prevF[1], f[1], t));
            F3.push_back(lerp(prevF[2], f[2], t));
            B1.push_back(lerp(prevB[0], bwc[0], t));
            B2.push_back(lerp(prevB[1], bwc[1], t));
            B3.push_back(lerp(prevB[2], bwc[2], t));
            AV.push_back(std::clamp(0.15f + eNorm * 0.85f, 0.1f, 1.f));
            AH.push_back(std::clamp(eNorm * 0.10f, 0.f, 0.35f));   // 气声随能量，帧间线性插值
            F0.push_back(f0);
            AF.push_back(0.f); NAS.push_back(0.f); FNP.push_back(0.f);
            FNZ.push_back(0.f); FRIC.push_back(0.f); ACC.push_back(0.f);
            MAJ.push_back(0);
        }
        prevF[0]=f[0]; prevF[1]=f[1]; prevF[2]=f[2];
        prevB[0]=bwc[0]; prevB[1]=bwc[1]; prevB[2]=bwc[2];
    }

    tr.n = F1.size();
    tr.f1=F1.data(); tr.f2=F2.data(); tr.f3=F3.data();
    tr.b1=B1.data(); tr.b2=B2.data(); tr.b3=B3.data();
    tr.av=AV.data(); tr.af=AF.data(); tr.ah=AH.data();
    tr.nasal=NAS.data(); tr.fnp=FNP.data(); tr.fnz=FNZ.data();
    tr.fric_cf=FRIC.data(); tr.accent=ACC.data(); tr.f0=F0.data(); tr.major=MAJ.data();

    {   // 诊断
        int voiced = 0; float sumAv = 0, sumF0 = 0;
        for (size_t i = 0; i < tr.n; ++i) {
            if (F0[i] > 0) ++voiced;
            sumAv += AV[i]; sumF0 += F0[i];
        }
        std::fprintf(stderr, "[dbg] 帧 %zu  有声 %d  平均av %.3f  平均f0 %.1f\n",
                     tr.n, voiced, sumAv / std::max<size_t>(1, tr.n), sumF0 / std::max<size_t>(1, tr.n));
    }
    std::vector<float> buf(kFrameN);
    for (size_t i = 0; i < tr.n; ++i) {
        auto cur = tts::synth_detail::FrameAt(tr, i);
        auto nxt = tts::synth_detail::FrameAt(tr, std::min(tr.n - 1, i + 1));
        synth.RenderFrame(cur, nxt, kFrameN, buf.data());
        pcm.insert(pcm.end(), buf.begin(), buf.end());
    }
    double rms = 0; for (float v : pcm) rms += (double)v * v;
    rms = std::sqrt(rms / std::max<size_t>(1, pcm.size()));
    const float g = (float)(0.18 / std::max(1e-6, rms));
    for (float& v : pcm) v = std::clamp(v * g, -0.95f, 0.95f);
    vx::writeWav16(argv[2], pcm, kSR);
    std::fprintf(stderr, "实时变声：%.2fs 音频 -> %.3fMB  %zu 帧\n",
                 pcm.size() / (double)kSR, pcm.size() * 2 / 1e6, tr.n);
    return 0;
}
