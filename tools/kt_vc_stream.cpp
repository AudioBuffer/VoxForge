// kt_vc_stream —— 1ms 环形缓冲流水线变声
// 输入 / 合成 / 输出 三段并行，合成器相位连续
#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "voice.h"
#include "wav.h"
#include "tts/config.h"
#include "tts/synth_internal.h"
#include "tts/tts.h"

namespace {

constexpr int kSR = 22050;
constexpr int kMs = kSR / 1000;            // 22 采样/ms
constexpr int kFrameMs = 5;                 // 参数帧
constexpr int kFrameN = kMs * kFrameMs;     // 110
constexpr int kWin = 1024;
constexpr int kOrder = 20;

// ---------------- 环形缓冲（单生产/单消费） ----------------
class Ring {
public:
    explicit Ring(size_t cap) : buf_(cap), cap_(cap) {}
    bool push(const float* d, size_t n) {
        std::lock_guard<std::mutex> lk(m_);
        if (size_ + n > cap_) return false;
        for (size_t i = 0; i < n; ++i) buf_[(head_ + size_ + i) % cap_] = d[i];
        size_ += n;
        cv_.notify_all();
        return true;
    }
    size_t pop(float* d, size_t n, bool block) {
        std::unique_lock<std::mutex> lk(m_);
        if (block) cv_.wait(lk, [&] { return size_ >= n || done_; });
        n = std::min(n, size_);
        for (size_t i = 0; i < n; ++i) d[i] = buf_[(head_ + i) % cap_];
        head_ = (head_ + n) % cap_;
        size_ -= n;
        return n;
    }
    void finish() { std::lock_guard<std::mutex> lk(m_); done_ = true; cv_.notify_all(); }
    bool done() const { return done_; }
private:
    std::vector<float> buf_;
    size_t cap_, head_ = 0, size_ = 0;
    bool done_ = false;
    mutable std::mutex m_;
    std::condition_variable cv_;
};

// ---------------- LPC / Bairstow（与 kt_vc_rt 相同） ----------------
void lpc_from_autocorr(const std::vector<double>& r, std::vector<double>& a) {
    const int p = kOrder;
    double e = r[0];
    a.assign(p + 1, 0.0); a[0] = 1.0;
    std::vector<double> tmp(p + 1, 0.0);
    for (int i = 1; i <= p; ++i) {
        double acc = r[i];
        for (int j = 1; j < i; ++j) acc += a[j] * r[i - j];
        const double k = (e > 1e-12) ? -acc / e : 0.0;
        tmp = a; a[i] = k;
        for (int j = 1; j < i; ++j) a[j] = tmp[j] + k * tmp[i - j];
        e *= (1.0 - k * k);
        if (e <= 1e-12) break;
    }
}

void formants(const std::vector<double>& a, float outF[10], float outB[10]) {
    const int p = (int)a.size() - 1;
    std::vector<double> c(p + 1); c[0] = 1.0;
    for (int i = 1; i <= p; ++i) c[i] = a[i];
    std::vector<std::pair<double,double>> roots;
    int deg = p;
    std::vector<double> b(p + 1);
    for (int it = 0; it < p / 2 && deg >= 2; ++it) {
        double u = 0, v = 0, du = 1, dv = 1;
        for (int i = 0; i < 100; ++i) {
            b[0] = c[0];
            if (deg > 0) b[1] = c[1] + u * b[0];
            for (int k = 2; k <= deg; ++k) b[k] = c[k] + u * b[k-1] + v * b[k-2];
            std::vector<double> e(deg + 1, 0.0);
            e[0] = 0; if (deg >= 1) e[1] = 1;
            for (int k = 2; k <= deg; ++k) e[k] = b[k-1] + u * e[k-1] + v * e[k-2];
            const double r0 = b[deg], r1 = b[deg-1] + u * b[deg];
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
        const double disc = u * u - 4 * v;
        if (disc >= 0) {
            roots.push_back({(-u + std::sqrt(disc)) / 2, 0});
            roots.push_back({(-u - std::sqrt(disc)) / 2, 0});
        } else {
            roots.push_back({-u / 2, std::sqrt(-disc) / 2});
            roots.push_back({-u / 2, -std::sqrt(-disc) / 2});
        }
        std::vector<double> nc(std::max(1, deg - 1), 0.0);
        nc[0] = c[0];
        if (deg - 1 > 0) nc[1] = c[1] + u * nc[0];
        for (int k = 2; k <= deg - 2; ++k) nc[k] = c[k] + u * nc[k-1] + v * nc[k-2];
        c = nc; deg -= 2;
    }
    std::vector<std::pair<float,float>> fv;
    for (auto& r : roots) {
        if (r.second <= 0) continue;
        const double mag = std::sqrt(r.first*r.first + r.second*r.second);
        const double f = std::atan2(r.second, r.first) * kSR / (2 * M_PI);
        const double bw = -std::log(std::max(1e-6, mag)) * kSR / M_PI;
        if (f > 90 && f < kSR/2 - 150 && bw > 20 && bw < 1200) fv.push_back({(float)f, (float)bw});
    }
    std::sort(fv.begin(), fv.end());
    for (int i = 0; i < 10; ++i) {
        outF[i] = i < (int)fv.size() ? fv[i].first : 0;
        outB[i] = i < (int)fv.size() ? fv[i].second : 0;
    }
}

float yin_f0(const std::vector<float>& x, int sr) {
    const int n = (int)x.size();
    const int lagMin = sr / 1200, lagMax = std::min(sr / 55, n / 2);
    if (lagMax <= lagMin + 2) return 0;
    std::vector<float> d(lagMax + 1, 0.f);
    for (int lag = 1; lag <= lagMax; ++lag) {
        double s = 0;
        for (int i = 0; i + lag < n; ++i) { const double t = x[i] - x[i+lag]; s += t*t; }
        d[lag] = (float)s;
    }
    std::vector<float> cm(1, 1.f); float run = 0;
    for (int lag = 1; lag <= lagMax; ++lag) { run += d[lag]; cm.push_back(run > 1e-9 ? d[lag]*lag/run : 1.f); }
    int best = -1; float bv = 1e9f;
    for (int lag = lagMin; lag <= lagMax; ++lag) if (cm[lag] < bv) { bv = cm[lag]; best = lag; }
    if (best < 0 || bv > 0.6f) return 0;
    if (best * 2 <= lagMax && cm[best*2] < 0.35f && cm[best*2] < bv * 1.6f) best *= 2;
    float refined = (float)best;
    if (best > lagMin && best < lagMax) {
        const float A = cm[best-1], B = cm[best], C = cm[best+1];
        const float den = A - 2*B + C;
        if (std::fabs(den) > 1e-9f) refined = best + 0.5f*(A-C)/den;
    }
    return sr / std::max(1.f, refined);
}

bool readWav(const char* path, std::vector<float>& out, int& sr) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    char hdr[44];
    if (std::fread(hdr, 1, 44, f) != 44) { std::fclose(f); return false; }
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
        } else std::fseek(f, sz, SEEK_CUR);
    }
    std::fclose(f);
    return !out.empty();
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 7) {
        std::fprintf(stderr, "用法: kt_vc_stream <in> <out> <voice> <bF1> <bF2> <bF3>\n");
        return 2;
    }
    const float bF[3] = {(float)std::atof(argv[4]), (float)std::atof(argv[5]), (float)std::atof(argv[6])};
    std::vector<float> src; int sr = kSR;
    if (!readWav(argv[1], src, sr)) { std::fprintf(stderr, "读取失败\n"); return 1; }
    if (sr != kSR) {
        const double r = (double)kSR / sr;
        std::vector<float> rs((size_t)(src.size() * r));
        for (size_t i = 0; i < rs.size(); ++i) {
            const double t = i / r; const size_t i0 = (size_t)t; const float fr = (float)(t - i0);
            rs[i] = src[i0] + ((i0 + 1 < src.size() ? src[i0+1] : 0.f) - src[i0]) * fr;
        }
        src.swap(rs);
    }

    // 预扫描：取前 6 秒估计输入的中性 F1-F10
    static const float kRef[10] = {500, 1500, 2500, 3500, 4500, 5600, 6500, 7500, 8500, 10000};
    float inMean[10] = {0};
    float ratio[10];
    {
        const size_t limit = std::min(src.size(), (size_t)(kSR * 6));
        std::vector<std::vector<float>> acc(10);
        std::vector<double> r(kOrder + 1, 0.0);
        for (size_t pos = 0; pos + kWin <= limit; pos += kFrameN) {
            std::vector<float> x(src.begin() + pos, src.begin() + pos + kWin);
            for (int k = 0; k <= kOrder; ++k) {
                double sum = 0;
                for (int i = 0; i + k < kWin; ++i) sum += x[i] * x[i + k];
                r[k] = sum;
            }
            std::vector<double> a; lpc_from_autocorr(r, a);
            float f10[10], b10[10]; formants(a, f10, b10);
            for (int k = 0; k < 10; ++k) if (f10[k] > 90) acc[k].push_back(f10[k]);
        }
        for (int k = 0; k < 10; ++k) {
            if (acc[k].empty()) { inMean[k] = kRef[k]; continue; }
            std::sort(acc[k].begin(), acc[k].end());
            inMean[k] = acc[k][acc[k].size() / 2];
            ratio[k] = std::clamp(inMean[k] / kRef[k], 0.75f, 1.35f);
        }
    }

    tts::VoiceParams vp = tts::DefaultVoiceParams();
    vx::applyVoice(vx::voiceByName(argv[3]), vp);
    vp.f0_scale = 1.0f;
    // 软件自身的 F4-F10 按输入偏移量移动
    const float fscale = (float)std::atof(argv[6]) / 2500.f;   // 相对 bF3 的音色缩放
    vp.f4  = 3500.f  * ratio[3] * fscale;
    vp.f5  = 4500.f  * ratio[4] * fscale;
    vp.f6  = 5600.f  * ratio[5] * fscale;
    vp.f7  = 6500.f  * ratio[6] * fscale;
    vp.f8  = 7500.f  * ratio[7] * fscale;
    vp.f9  = 8500.f  * ratio[8] * fscale;
    vp.f10 = 10000.f * ratio[9] * fscale;
    // 钳制到 Nyquist 以下，并保证严格递增，避免谐振器发散
    const float kMaxF = kSR * 0.42f;
    float* hi[7] = {&vp.f4, &vp.f5, &vp.f6, &vp.f7, &vp.f8, &vp.f9, &vp.f10};
    for (int i = 0; i < 7; ++i) {
        float& f = *hi[i];
        const float lo = i == 0 ? 2500.f : *hi[i-1] + 150.f;
        f = std::clamp(f, lo, kMaxF);
    }

    Ring inRing(1 << 16), outRing(1 << 16);
    std::vector<float> pcm;
    std::atomic<bool> synthDone{false};
    std::atomic<size_t> pcmProduced{0};

    // 读入线程：每次 1ms
    std::thread reader([&] {
        size_t pos = 0;
        while (pos < src.size()) {
            const size_t n = std::min((size_t)kMs, src.size() - pos);
            while (!inRing.push(src.data() + pos, n)) std::this_thread::sleep_for(std::chrono::microseconds(200));
            pos += n;
        }
        inRing.finish();
    });

    // 合成线程：调参数、持续出样
    std::thread synth([&] {
        tts::KlattSynth klatt((float)kSR, tts::synth_detail::MakeKlattParams(vp));
        std::vector<float> hist;                 // 分析历史
        float meanF[3] = {0,0,0}, smoothF[3] = {0,0,0}, prevF0 = 0;
        size_t framesDone = 0;
        std::vector<float> acc;
        float buf[kFrameN];
        while (true) {
            float blk[kMs];
            const size_t got = inRing.pop(blk, kMs, true);
            if (got == 0 && inRing.done()) break;
            hist.insert(hist.end(), blk, blk + got);
            if ((int)hist.size() < kFrameN) continue;
            // 取最近 kFrameN 作为一帧
            std::vector<float> frame(hist.end() - kFrameN, hist.end());
            hist.erase(hist.end() - kFrameN, hist.end());

            std::vector<float> x(kWin, 0.f);
            const int n = std::min(kWin, (int)frame.size());
            for (int i = 0; i < n; ++i) x[i] = frame[frame.size() - n + i];
            float f0 = yin_f0(x, kSR);
            if (f0 > 0 && prevF0 > 0) {
                if (f0 > prevF0 * 1.35f || f0 < prevF0 * 0.74f) f0 = prevF0;
                f0 = prevF0 * 0.3f + f0 * 0.7f;
            } else if (f0 <= 0) f0 = prevF0;
            prevF0 = f0;

            std::vector<double> r(kOrder + 1, 0.0);
            for (int k = 0; k <= kOrder; ++k) {
                double s = 0;
                for (int i = 0; i + k < (int)x.size(); ++i) s += x[i] * x[i+k];
                r[k] = s;
            }
            std::vector<double> a; lpc_from_autocorr(r, a);
            float ff[10], bb[10]; formants(a, ff, bb);
            double e = 0; for (float v : frame) e += v*v;
            e = std::sqrt(e / frame.size());

            // 按输入共振峰形状匹配最接近的元音，用元音表做基准
            static const float kVow[7][3] = {
                {270, 2290, 3010},  // i
                {460, 1990, 2530},  // e
                {747,  994, 2440},  // a
                {570,  840, 2410},  // o
                {300,  870, 2240},  // u
                {528, 1784, 2480},  // ɛ
                {500, 1500, 2500},  // ə
            };
            float tf[3];
            if (ff[0] > 100 && ff[1] > 100 && ff[2] > 100) {
                const float r2 = std::log(ff[1] / ff[0]);
                const float r3 = std::log(ff[2] / ff[1]);
                int best = 0; float bc = 1e9f;
                for (int v = 0; v < 7; ++v) {
                    const float c = std::fabs(r2 - std::log(kVow[v][1]/kVow[v][0])) +
                                    std::fabs(r3 - std::log(kVow[v][2]/kVow[v][1]));
                    if (c < bc) { bc = c; best = v; }
                }
                for (int k = 0; k < 3; ++k) {
                    // 基准取内置元音表，偏移量由输入共振峰相对其均值的比例决定
                    const float base = kVow[best][k];
                    const float gender = bF[k] / (k == 0 ? 500.f : (k == 1 ? 1500.f : 2500.f));
                    tf[k] = base * gender * ratio[k];
                }
            } else {
                for (int k = 0; k < 3; ++k) tf[k] = bF[k];
            }
            for (int k = 0; k < 3; ++k) {
                tf[k] = std::clamp(tf[k], k == 0 ? 220.f : (k == 1 ? 700.f : 1600.f),
                                   k == 0 ? 1100.f : (k == 1 ? 2900.f : 4000.f));
                smoothF[k] = smoothF[k] < 1 ? tf[k] : smoothF[k]*0.85f + tf[k]*0.15f;
            }
            const float av = std::clamp((float)e * 25.f, 0.f, 1.f);

            tts::synth_detail::ParamTracks tr; tr.n = 2;
            float f1[2], f2[2], f3[2], b1[2], b2[2], b3[2], avv[2], ah[2], af[2], nas[2], fnp[2], fnz[2], fric[2], acc2[2], f0a[2];
            uint8_t mj[2] = {0,0};
            for (int i = 0; i < 2; ++i) {
                f1[i] = smoothF[0]; f2[i] = smoothF[1]; f3[i] = smoothF[2];
                b1[i] = std::clamp(bb[0]*1.25f, 60.f, 260.f);
                b2[i] = std::clamp(bb[1]*1.25f, 80.f, 320.f);
                b3[i] = std::clamp(bb[2]*1.25f, 100.f, 400.f);
                avv[i] = av; ah[i] = av * 0.02f; af[i] = 0; nas[i] = 0;
                fnp[i] = 0; fnz[i] = 0; fric[i] = 0; acc2[i] = 0; f0a[i] = f0;
            }
            tr.f1=f1; tr.f2=f2; tr.f3=f3; tr.b1=b1; tr.b2=b2; tr.b3=b3;
            tr.av=avv; tr.af=af; tr.ah=ah; tr.nasal=nas; tr.fnp=fnp; tr.fnz=fnz;
            tr.fric_cf=fric; tr.accent=acc2; tr.f0=f0a; tr.major=mj;
            klatt.RenderFrame(tts::synth_detail::FrameAt(tr,0), tts::synth_detail::FrameAt(tr,1), kFrameN, buf);
            ++framesDone; pcmProduced += kFrameN;
            while (!outRing.push(buf, kFrameN)) std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
        std::fprintf(stderr, "[dbg] 合成帧 %zu 输出样本 %zu\n", framesDone, pcmProduced.load());
        synthDone.store(true);
    });

    // 写出：非阻塞轮询，避免与合成线程互锁
    {
        std::vector<float> block(kMs);
        while (true) {
            const size_t got = outRing.pop(block.data(), kMs, false);
            if (got > 0) { pcm.insert(pcm.end(), block.begin(), block.begin() + got); continue; }
            if (synthDone.load()) break;
            std::this_thread::sleep_for(std::chrono::microseconds(300));
        }
    }
    reader.join();
    outRing.finish();
    synth.join();

    float pk = 1e-6f; for (float v : pcm) pk = std::max(pk, std::fabs(v));
    for (float& v : pcm) v = std::clamp(v * (0.9f / pk), -0.95f, 0.95f);
    vx::writeWav16(argv[2], pcm, kSR);
    std::fprintf(stderr, "流式输出 %.2fs\n", pcm.size() / (double)kSR);
    return 0;
}
