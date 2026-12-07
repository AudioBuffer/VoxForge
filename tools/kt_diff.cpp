// kt_diff - 潜空间扩散采样 + 声码器
//   用法: kt_diff <in.wav> <diff.bin> <nsf.onnx> <out.wav> [步数=25]
#include "compat.h"
#include "mel128.h"
#include "ort_session.h"
#include "wav.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

namespace {

struct DiffModel {
    int K = 0, H = 0, M = 0, T = 0;
    std::vector<float> mu, Vk, W1, b1, W2, b2;
    std::vector<float> beta, alpha, abar;

    bool load(const char* p) {
        FILE* f = std::fopen(p, "rb");
        if (!f) return false;
        char mg[4]; int32_t meta[5];
        if (std::fread(mg, 1, 4, f) != 4 || std::memcmp(mg, "VXDM", 4) != 0) { std::fclose(f); return false; }
        if (std::fread(meta, 4, 5, f) != 5) { std::fclose(f); return false; }
        K = meta[0]; H = meta[1]; M = meta[2]; T = meta[3];
        auto rd = [&](size_t n) {
            std::vector<float> v(n);
            if (std::fread(v.data(), 4, n, f) != n) v.clear();
            return v;
        };
        mu = rd((size_t)M);
        Vk = rd((size_t)K * M);
        W1 = rd((size_t)(K * 5 + K + 32) * (size_t)H);
        b1 = rd((size_t)H);
        W2 = rd((size_t)H * K);
        b2 = rd((size_t)K);
        std::fclose(f);
        if (b2.empty()) return false;
        beta.resize((size_t)T); alpha.resize((size_t)T); abar.resize((size_t)T);
        for (int t = 0; t < T; ++t) beta[(size_t)t] = 1e-4f + (0.02f - 1e-4f) * t / (T - 1);
        for (int t = 0; t < T; ++t) {
            alpha[(size_t)t] = 1 - beta[(size_t)t];
            abar[(size_t)t] = (t == 0) ? alpha[0] : abar[(size_t)(t - 1)] * alpha[(size_t)t];
        }
        return true;
    }

    // 预测 ε（带前后各 2 帧的时间上下文）
    void predict(const std::vector<std::vector<float>>& z, size_t idx,
                 const std::vector<float>& cond, int t, float* eps) const {
        const int WIN = 2, CTX = 2 * WIN + 1;
        const int IN = K * CTX + K + 32;
        std::vector<float> xx((size_t)IN), hh((size_t)H);
        for (int d = -WIN; d <= WIN; ++d) {
            const long src = std::clamp((long)idx + d, 0L, (long)z.size() - 1);
            for (int k = 0; k < K; ++k)
                xx[(size_t)((d + WIN) * K + k)] = z[(size_t)src][(size_t)k];
        }
        for (int k = 0; k < K; ++k) xx[(size_t)(CTX * K + k)] = cond[(size_t)k];
        for (int e = 0; e < 32; ++e) {
            const float f = std::pow(2.f, (float)e / 4.f);
            xx[(size_t)(CTX * K + K + e)] = std::sin((float)t / f);
        }
        for (int a = 0; a < H; ++a) {
            float s = b1[(size_t)a];
            for (int b = 0; b < IN; ++b) s += W1[(size_t)b * H + a] * xx[(size_t)b];
            hh[(size_t)a] = s > 0 ? s : 0.f;
        }
        for (int a = 0; a < K; ++a) {
            float s = b2[(size_t)a];
            for (int b = 0; b < H; ++b) s += W2[(size_t)b * K + a] * hh[(size_t)b];
            eps[a] = s;
        }
    }
};

std::vector<float> estimateF0(const std::vector<float>& x) {
    const int hop = vx::Mel128::kHop;
    const size_t n = x.size() / (size_t)hop;
    std::vector<float> f0(n, 0.f);
    const int W = 1024;
    for (size_t i = 0; i < n; ++i) {
        const size_t off = i * (size_t)hop;
        if (off + (size_t)W >= x.size()) break;
        double best = 0; int lag = 0;
        for (int L = 44100 / 800; L <= 44100 / 80; ++L) {
            double c = 0;
            for (int k = 0; k < W - L; k += 4) c += (double)x[off + (size_t)k] * x[off + (size_t)(k + L)];
            if (c > best) { best = c; lag = L; }
        }
        f0[i] = lag > 0 ? (float)(44100.0 / lag) : 0.f;
    }
    return f0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 5) {
        std::fprintf(stderr, "用法: kt_diff <in.wav> <diff.bin> <nsf.onnx> <out.wav> [步数]\n");
        return 2;
    }
    const int steps = (argc > 5) ? std::atoi(argv[5]) : 25;

    std::vector<float> x; int sr = 0;
    if (!vx::readWav16(argv[1], x, sr) || sr != 44100) { std::fprintf(stderr, "读取失败\n"); return 1; }

    DiffModel dm;
    if (!dm.load(argv[2])) { std::fprintf(stderr, "扩散模型加载失败\n"); return 1; }
    std::printf("扩散 K=%d H=%d M=%d T=%d 步数=%d\n", dm.K, dm.H, dm.M, dm.T, steps);

    vx::Mel128 mel;
    auto frames = mel.compute(x);
    const size_t Tf = frames.size();

    // 条件 latent
    std::vector<std::vector<float>> zo(Tf, std::vector<float>((size_t)dm.K, 0.f));
    for (size_t t = 0; t < Tf; ++t)
        for (int k = 0; k < dm.K; ++k) {
            double s = 0;
            const float* vk = &dm.Vk[(size_t)k * dm.M];
            for (int j = 0; j < dm.M; ++j) s += (frames[t][(size_t)j] - dm.mu[(size_t)j]) * vk[j];
            zo[t][(size_t)k] = (float)s;
        }

    // DDIM 采样
    std::mt19937 rng(123);
    std::normal_distribution<float> nz(0.f, 1.f);
    std::vector<std::vector<float>> z(Tf, std::vector<float>((size_t)dm.K));
    for (auto& v : z) for (auto& s : v) s = nz(rng);

    const int stride = std::max(1, dm.T / steps);
    std::vector<float> eps((size_t)dm.K);
    for (int ti = dm.T - 1; ti >= 0; ti -= stride) {
        const float ab = dm.abar[(size_t)ti];
        const float ab_prev = (ti - stride >= 0) ? dm.abar[(size_t)(ti - stride)] : 1.0f;
        for (size_t t = 0; t < Tf; ++t) {
            dm.predict(z, t, zo[t], ti, eps.data());
            for (int k = 0; k < dm.K; ++k) {
                const float z0 = (z[t][(size_t)k] - std::sqrt(1 - ab) * eps[(size_t)k]) / std::sqrt(ab);
                z[t][(size_t)k] = std::sqrt(ab_prev) * z0 + std::sqrt(1 - ab_prev) * eps[(size_t)k];
            }
        }
        std::printf("  步 %d/%d\r", (dm.T - 1 - ti) / stride + 1, steps);
        std::fflush(stdout);
    }
    std::printf("\n");

    // 时间平滑：抑制逐帧独立输出造成的抖动
    {
        std::vector<std::vector<float>> sm = z;
        const int W = 2;
        for (size_t t = 0; t < Tf; ++t) {
            for (int k = 0; k < dm.K; ++k) {
                double acc = 0.0; int cnt = 0;
                for (int d = -W; d <= W; ++d) {
                    const long tt = (long)t + d;
                    if (tt < 0 || tt >= (long)Tf) continue;
                    acc += z[(size_t)tt][(size_t)k];
                    ++cnt;
                }
                sm[t][(size_t)k] = (float)(acc / std::max(1, cnt));
            }
        }
        z.swap(sm);
    }

    // 反投影回梅尔
    std::vector<float> melFlat((size_t)Tf * vx::Mel128::kMels, 0.f);
    for (size_t t = 0; t < Tf; ++t)
        for (int j = 0; j < dm.M; ++j) {
            float acc = dm.mu[(size_t)j];
            for (int k = 0; k < dm.K; ++k) acc += z[t][(size_t)k] * dm.Vk[(size_t)k * dm.M + j];
            melFlat[t * (size_t)vx::Mel128::kMels + (size_t)j] = acc;
        }

    auto f0 = estimateF0(x);
    f0.resize(Tf, 0.f);

    vx::NsfSession sess;
    if (!sess.open(argv[3], 8)) { std::fprintf(stderr, "声码器失败: %s\n", sess.error().c_str()); return 1; }
    std::vector<float> out;
    std::vector<int64_t> ms{1, (int64_t)Tf, vx::Mel128::kMels};
    std::vector<int64_t> fs{1, (int64_t)Tf};
    if (!sess.run2(melFlat, ms, f0, fs, out)) { std::fprintf(stderr, "推理失败: %s\n", sess.error().c_str()); return 1; }

    float pk = 1e-6f;
    for (float v : out) pk = std::max(pk, std::fabs(v));
    for (float& v : out) v = std::max(-0.95f, std::min(0.95f, v * (0.85f / pk)));
    vx::writeWav16(argv[4], out, 44100);
    std::printf("%s  %.2fs\n", argv[4], out.size() / 44100.0);
    return 0;
}
