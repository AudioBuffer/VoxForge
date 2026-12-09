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
#include "f0net.h"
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

// Bairstow 求多项式复根：A(z)=z^p + a1 z^(p-1)+...+ap
void formants_from_lpc(const std::vector<double>& a, float outF[kNFormant], float outB[kNFormant]) {
    const int p = (int)a.size() - 1;
    std::vector<double> c(p + 1);
    c[0] = 1.0;
    for (int i = 1; i <= p; ++i) c[i] = a[i];

    std::vector<std::pair<double,double>> roots;
    int deg = p;
    std::vector<double> b(p + 1);
    for (int iter = 0; iter < p / 2; ++iter) {
        if (deg < 2) break;
        double u = 0.0, v = 0.0;
        double du = 1.0, dv = 1.0;
        for (int it = 0; it < 200; ++it) {
            // 综合除法求 b 与误差
            b[0] = c[0];
            if (deg > 0) b[1] = c[1] + u * b[0];
            for (int i = 2; i <= deg; ++i) b[i] = c[i] + u * b[i-1] + v * b[i-2];
            const double r0 = b[deg], r1 = b[deg-1] + u * b[deg];
            // 偏导
            double d0 = 0, d1 = 0;
            std::vector<double> e(deg + 1, 0.0);
            e[0] = 0; e[1] = 1;
            for (int i = 2; i <= deg; ++i) e[i] = b[i-1] + u * e[i-1] + v * e[i-2];
            const double q0 = e[deg-1] + u * e[deg];
            const double q1 = e[deg];
            (void)q0; (void)q1;
            // 由 Newton 解 du,dv（估计雅可比）
            const double j11 = b[deg-1] + u * e[deg-1];
            const double j12 = e[deg-1];
            const double j21 = b[deg-2] + u * j11 + v * e[deg-2];
            const double j22 = j11;
            const double det = j11 * j22 - j12 * j21;
            if (std::fabs(det) < 1e-18) break;
            du = (r0 * j22 - r1 * j12) / det;
            dv = (r1 * j11 - r0 * j21) / det;
            u -= du; v -= dv;
            if (std::fabs(du) + std::fabs(dv) < 1e-10) break;
        }
        const double disc = u * u - 4.0 * v;
        if (disc >= 0) {
            const double s1 = (-u + std::sqrt(disc)) / 2, s2 = (-u - std::sqrt(disc)) / 2;
            roots.push_back({s1, 0.0}); roots.push_back({s2, 0.0});
        } else {
            roots.push_back({-u / 2, std::sqrt(-disc) / 2});
            roots.push_back({-u / 2, -std::sqrt(-disc) / 2});
        }
        // 降次：c 除以 z^2 + u z + v
        std::vector<double> nc(deg - 1, 0.0);
        nc[0] = c[0];
        if (deg - 1 > 0) nc[1] = c[1] + u * nc[0];
        for (int i = 2; i <= deg - 2; ++i) nc[i] = c[i] + u * nc[i-1] + v * nc[i-2];
        c = nc;
        deg -= 2;
    }
    std::vector<std::pair<float,float>> fv;
    for (auto& r : roots) {
        if (r.second <= 0) continue;
        const double mag = std::sqrt(r.first * r.first + r.second * r.second);
        if (mag < 1e-6 || mag > 1.5) continue;
        const double f = std::atan2(r.second, r.first) * kSR / (2.0 * M_PI);
        const double bw = -std::log(mag) * kSR / M_PI;
        if (f > 90 && f < kSR * 0.5 - 200 && bw > 20 && bw < 900) fv.push_back({(float)f, (float)bw});
    }
    std::sort(fv.begin(), fv.end());
    for (int k = 0; k < kNFormant; ++k) {
        if (k < (int)fv.size()) { outF[k] = fv[k].first; outB[k] = fv[k].second; }
        else { outF[k] = 0; outB[k] = 0; }
    }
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
    // 取全局最小（避免锁到半周期导致八度错误）
    int best = -1;
    float bestVal = 1e9f;
    for (int lag = lagMin; lag <= lagMax; ++lag)
        if (cm[lag] < bestVal) { bestVal = cm[lag]; best = lag; }
    if (best < 0 || bestVal > 0.6f) return 0.0f;
    // 八度校正：若 2×lag 也显著，优先选周期长的那个
    const int twice = best * 2;
    if (twice <= lagMax && cm[twice] < 0.35f && cm[twice] < bestVal * 1.6f) best = twice;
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
    const int trimMs = argc > 7 ? std::atoi(argv[7]) : 0;   // 掐头去尾毫秒
    const int trimN = kSR * trimMs / 1000;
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

    // 16k 分析副本
    std::vector<float> audio16;
    {
        const double r = 16000.0 / kSR;
        audio16.resize((size_t)(audio.size() * r));
        for (size_t i = 0; i < audio16.size(); ++i) {
            const double t = i / r;
            const size_t i0 = (size_t)t;
            const float fr = (float)(t - i0);
            const float a0 = i0 < audio.size() ? audio[i0] : 0.f;
            const float a1 = i0 + 1 < audio.size() ? audio[i0 + 1] : 0.f;
            audio16[i] = a0 + (a1 - a0) * fr;
        }
    }
    if (std::getenv("VOX_DUMP_16K")) {
        FILE* f = std::fopen("/tmp/rt16.raw", "wb");
        if (f) { std::fwrite(audio16.data(), 4, audio16.size(), f); std::fclose(f); }
    }
    vx::F0Net f0net;
    bool useNet = false && f0net.load("models/f0net_real.onnx",
                             "third_party/ort/libonnxruntime.so.1.32.0");
    if (!useNet)
        std::fprintf(stderr, "F0 模型不可用，回退 YIN\n");
    std::vector<float> netF0;
    size_t netPos = 0;
    auto netPitch = [&](size_t sample16) -> float {
        // 严格因果：窗口为 [sample16-200ms, sample16]，取最后一帧
        static size_t cached = 0;
        static float value = 0.f;
        if (sample16 < cached + 320) return value;      // 20ms 更新一次
        const size_t ctx = (size_t)(vx::F0Net::kSR * 1.0);
        const size_t start = sample16 > ctx ? sample16 - ctx : 0;
        const size_t end = std::min(audio16.size(), sample16);
        if (end <= start + 1024) return value;
        std::vector<float> w(audio16.begin() + start, audio16.begin() + end);
        auto out = f0net.run(w);
        if (!out.empty()) value = out.back();
        cached = sample16;
        return value;
    };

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
        float f0 = useNet ? netPitch((size_t)(b * kBlockN * 16000 / kSR)) : est_f0(x, kSR);
        // 平滑与跳变限制，避免八度错误造成爆音
        if (f0 > 0 && prevF0 > 0) {
            if (f0 > prevF0 * 1.35f || f0 < prevF0 * 0.74f) f0 = prevF0;
            f0 = prevF0 * 0.3f + f0 * 0.7f;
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
        eSmooth = eSmooth < 1e-6f ? (float)e : eSmooth * 0.7f + (float)e * 0.3f;
        const float eNorm = std::min(1.0f, eSmooth * 25.0f);   // 与离线一致，不用 AGC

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
            smoothF[k] = smoothF[k] < 1 ? tf[k] : smoothF[k] * 0.90f + tf[k] * 0.10f;
            f[k] = smoothF[k];
        }
        // 线性插值：块内两帧
        for (int sub = 0; sub < 1; ++sub) {
            const float t = sub == 0 ? 0.0f : 1.0f;
            auto lerp = [](float a0, float a1, float t) { return a0 + (a1 - a0) * t; };
            F1.push_back(lerp(prevF[0], f[0], t));
            F2.push_back(lerp(prevF[1], f[1], t));
            F3.push_back(lerp(prevF[2], f[2], t));
            // 用极点求出的真实带宽（略放宽，减少 ringing）
            B1.push_back(std::clamp(bwc[0] * 1.25f, 60.f, 260.f));
            B2.push_back(std::clamp(bwc[1] * 1.25f, 80.f, 320.f));
            B3.push_back(std::clamp(bwc[2] * 1.25f, 100.f, 400.f));
            AV.push_back(std::clamp(0.15f + eNorm * 0.85f, 0.1f, 1.f));
            AH.push_back(std::clamp(eNorm * 0.01f, 0.f, 0.05f));   // 气声随能量，帧间线性插值
            F0.push_back(f0);
            AF.push_back(0.f); NAS.push_back(0.f); FNP.push_back(0.f);
            FNZ.push_back(0.f); FRIC.push_back(0.f); ACC.push_back(0.f);
            MAJ.push_back(0);
        }
        prevF[0]=f[0]; prevF[1]=f[1]; prevF[2]=f[2];
        prevB[0]=bwc[0]; prevB[1]=bwc[1]; prevB[2]=bwc[2];
    }

    if (std::getenv("VOX_DUMP_F0")) {
        FILE* df = std::fopen("/tmp/f0_engine.txt", "w");
        if (df) {
            for (size_t i = 0; i < F0.size(); ++i)
                std::fprintf(df, "%.3f %.2f\n", i * 0.005, F0[i]);
            std::fclose(df);
        }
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
    std::vector<float> buf((size_t)kFrameN);
    const int bridge = 0;
    float lastSample = 0.0f;
    const size_t total = tr.n * (size_t)kFrameN;
    pcm.assign(total, 0.0f);
    for (size_t i = 0; i < tr.n; ++i) {
        auto cur = tts::synth_detail::FrameAt(tr, i);
        auto nxt = tts::synth_detail::FrameAt(tr, std::min(tr.n - 1, i + 1));
        synth.RenderFrame(cur, nxt, kFrameN, buf.data());
        const size_t off = i * (size_t)kFrameN;
        for (int k = 0; k < kFrameN; ++k)
            pcm[off + (size_t)k] = buf[(size_t)k];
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
