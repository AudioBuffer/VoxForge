// vox_diff - 潜空间扩散训练器（C++，无框架）
//   数据: VXD1 (mel_in, real)  -> PCA 到 K 维潜空间
//   模型: ε 预测器，条件 = 我们的梅尔 latent
//   输出: VXDM 模型
// 用法: vox_diff train <dataset.bin> <out.bin> [K=64] [H=256] [epochs=60]
#include "compat.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <random>
#include <vector>

namespace {

constexpr int T_STEPS = 200;

struct Data { int n = 0, m = 0; std::vector<float> ours, real; };

bool load(const char* p, Data& d) {
    FILE* f = std::fopen(p, "rb");
    if (!f) return false;
    char mg[4]; int32_t h[2];
    if (std::fread(mg, 1, 4, f) != 4 || std::memcmp(mg, "VXD1", 4) != 0) { std::fclose(f); return false; }
    if (std::fread(h, 4, 2, f) != 2) { std::fclose(f); return false; }
    d.n = h[0]; d.m = h[1];
    d.ours.resize((size_t)d.n * d.m);
    d.real.resize((size_t)d.n * d.m);
    size_t got = std::fread(d.ours.data(), 4, d.ours.size(), f);
    got += std::fread(d.real.data(), 4, d.real.size(), f);
    std::fclose(f);
    return got == d.ours.size() + d.real.size();
}

// 幂迭代求前 K 个特征向量
void topEigen(const std::vector<double>& C, int m, int K,
              std::vector<double>& vecs, std::vector<double>& vals) {
    vecs.assign((size_t)K * m, 0.0);
    vals.assign((size_t)K, 0.0);
    std::vector<double> W = C, v((size_t)m), w((size_t)m);
    std::mt19937 rng(7);
    std::normal_distribution<double> nd(0.0, 1.0);
    for (int k = 0; k < K; ++k) {
        for (int i = 0; i < m; ++i) v[(size_t)i] = nd(rng);
        double lam = 0;
        for (int it = 0; it < 150; ++it) {
            for (int i = 0; i < m; ++i) {
                double s = 0;
                const double* row = &W[(size_t)i * m];
                for (int j = 0; j < m; ++j) s += row[j] * v[(size_t)j];
                w[(size_t)i] = s;
            }
            double nrm = 0;
            for (int i = 0; i < m; ++i) nrm += w[(size_t)i] * w[(size_t)i];
            nrm = std::sqrt(std::max(1e-30, nrm));
            for (int i = 0; i < m; ++i) w[(size_t)i] /= nrm;
            v.swap(w);
            lam = nrm;
        }
        vals[(size_t)k] = lam;
        for (int i = 0; i < m; ++i) vecs[(size_t)k * m + i] = v[(size_t)i];
        for (int i = 0; i < m; ++i)
            for (int j = 0; j < m; ++j)
                W[(size_t)i * m + j] -= lam * v[(size_t)i] * v[(size_t)j];
    }
}

struct Adam {
    std::vector<float> w, m, v; float lr; int t = 0;
    Adam(size_t n, float l) : w(n), m(n, 0), v(n, 0), lr(l) {}
    void step(const std::vector<float>& g) {
        ++t;
        const float b1 = 0.9f, b2 = 0.999f, eps = 1e-8f;
        const float c1 = 1 - std::pow(b1, (float)t), c2 = 1 - std::pow(b2, (float)t);
        for (size_t i = 0; i < w.size(); ++i) {
            m[i] = b1 * m[i] + (1 - b1) * g[i];
            v[i] = b2 * v[i] + (1 - b2) * g[i] * g[i];
            w[i] -= lr * (m[i] / c1) / (std::sqrt(v[i] / c2) + eps);
        }
    }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "用法: vox_diff train <ds.bin> <out.bin> [K] [H] [epochs]\n");
        return 2;
    }
    const int K = (argc > 4) ? std::atoi(argv[4]) : 64;
    const int H = (argc > 5) ? std::atoi(argv[5]) : 256;
    const int EPOCHS = (argc > 6) ? std::atoi(argv[6]) : 60;
    const int B = 128;
    const float LR = 1e-3f;

    Data d;
    if (!load(argv[2], d)) { std::fprintf(stderr, "数据读取失败\n"); return 1; }
    const int n = d.n, m = d.m;
    std::printf("数据 %d 帧 x %d 维\n", n, m);

    // 均值 + 协方差（用真实梅尔）
    std::vector<double> mu((size_t)m, 0.0);
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < m; ++j) mu[(size_t)j] += d.real[(size_t)i * m + j];
    for (int j = 0; j < m; ++j) mu[(size_t)j] /= n;

    std::vector<double> C((size_t)m * m, 0.0), buf((size_t)m);
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < m; ++j) buf[(size_t)j] = d.real[(size_t)i * m + j] - mu[(size_t)j];
        for (int a = 0; a < m; ++a) {
            const double va = buf[(size_t)a];
            double* row = &C[(size_t)a * m];
            for (int b = 0; b < m; ++b) row[b] += va * buf[(size_t)b];
        }
    }
    for (auto& c : C) c /= n;

    std::vector<double> vecs, vals;
    topEigen(C, m, K, vecs, vals);
    double tot = 0, kept = 0;
    for (int j = 0; j < m; ++j) tot += C[(size_t)j * m + j];
    for (int k = 0; k < K; ++k) kept += vals[(size_t)k];
    std::printf("潜空间 %d 维，解释方差 %.1f%%\n", K, 100 * kept / std::max(1e-9, tot));

    // 投影到潜空间
    std::vector<float> Zo((size_t)n * K), Zr((size_t)n * K);
    for (int i = 0; i < n; ++i)
        for (int k = 0; k < K; ++k) {
            double so = 0, sr = 0;
            const double* vk = &vecs[(size_t)k * m];
            for (int j = 0; j < m; ++j) {
                so += (d.ours[(size_t)i * m + j] - mu[(size_t)j]) * vk[j];
                sr += (d.real[(size_t)i * m + j] - mu[(size_t)j]) * vk[j];
            }
            Zo[(size_t)i * K + k] = (float)so;
            Zr[(size_t)i * K + k] = (float)sr;
        }

    // DDPM 调度
    std::vector<float> beta(T_STEPS), alpha(T_STEPS), abar(T_STEPS);
    for (int t = 0; t < T_STEPS; ++t)
        beta[(size_t)t] = 1e-4f + (0.02f - 1e-4f) * t / (T_STEPS - 1);
    for (int t = 0; t < T_STEPS; ++t) {
        alpha[(size_t)t] = 1 - beta[(size_t)t];
        abar[(size_t)t] = (t == 0) ? alpha[0] : abar[(size_t)(t - 1)] * alpha[(size_t)t];
    }

    // 网络：输入 [z_t(K), cond(K), t_emb(32)] -> H -> K
    const int WIN = 2;                    // 前后各 2 帧
    const int CTX = WIN * 2 + 1;
    const int IN = K * CTX + K + 32;      // 上下文 + 条件 + 时间嵌入
    std::mt19937 rng(11);
    std::normal_distribution<float> nd(0.f, 0.1f);
    std::vector<float> W1((size_t)IN * H), b1((size_t)H, 0.f);
    std::vector<float> W2((size_t)H * K), b2((size_t)K, 0.f);
    for (auto& w : W1) w = nd(rng);
    for (auto& w : W2) w = nd(rng);
    Adam a1(W1.size(), LR), ab1(b1.size(), LR), a2(W2.size(), LR), ab2(b2.size(), LR);

    std::vector<float> x((size_t)B * IN), h((size_t)B * H), o((size_t)B * K), y((size_t)B * K);
    std::vector<float> gW1(W1.size()), gb1(b1.size()), gW2(W2.size()), gb2(b2.size());
    std::normal_distribution<float> nz(0.f, 1.f);
    std::uniform_int_distribution<int> ut(0, T_STEPS - 1);

    const int split = (int)(n * 0.9);
    std::vector<int> order(n);
    for (int i = 0; i < n; ++i) order[(size_t)i] = i;

    for (int ep = 0; ep < EPOCHS; ++ep) {
        std::shuffle(order.begin(), order.end(), rng);
        double totloss = 0; int cnt = 0;
        for (int s = 0; s + B <= split; s += B) {
            for (int i = 0; i < B; ++i) {
                const int idx = order[(size_t)(s + i)];
                const int t = ut(rng);
                const float ab = abar[(size_t)t];
                float* xi = &x[(size_t)i * IN];
                for (int k = 0; k < K; ++k) {
                    const float eps = nz(rng);
                    const float z0 = Zr[(size_t)idx * K + k];
                    const float zt = std::sqrt(ab) * z0 + std::sqrt(1 - ab) * eps;
                    // 上下文窗：中心是当前帧，两侧用邻近帧的干净 latent 近似
                    for (int d = -WIN; d <= WIN; ++d) {
                        const int src = std::clamp(idx + d, 0, n - 1);
                        xi[(size_t)((d + WIN) * K + k)] = (d == 0) ? zt : Zr[(size_t)src * K + k];
                    }
                    xi[(size_t)(CTX * K + k)] = Zo[(size_t)idx * K + k];
                    y[(size_t)i * K + k] = eps;
                }
                // 时间嵌入
                for (int e = 0; e < 32; ++e) {
                    const float f = std::pow(2.f, (float)e / 4.f);
                    xi[CTX * K + K + e] = std::sin((float)t / f);
                }
            }
            std::fill(gW1.begin(), gW1.end(), 0.f); std::fill(gb1.begin(), gb1.end(), 0.f);
            std::fill(gW2.begin(), gW2.end(), 0.f); std::fill(gb2.begin(), gb2.end(), 0.f);
            double loss = 0;
            for (int i = 0; i < B; ++i) {
                const float* xi = &x[(size_t)i * IN];
                float* hi = &h[(size_t)i * H];
                for (int a = 0; a < H; ++a) {
                    float s2 = b1[(size_t)a];
                    for (int b = 0; b < IN; ++b) s2 += W1[(size_t)b * H + a] * xi[b];
                    hi[a] = s2 > 0 ? s2 : 0.f;
                }
                float* oi = &o[(size_t)i * K];
                for (int a = 0; a < K; ++a) {
                    float s2 = b2[(size_t)a];
                    for (int b = 0; b < H; ++b) s2 += W2[(size_t)b * K + a] * hi[b];
                    oi[a] = s2;
                }
                const float* yi = &y[(size_t)i * K];
                for (int a = 0; a < K; ++a) {
                    const float e = oi[a] - yi[a];
                    loss += (double)e * e;
                    gb2[(size_t)a] += 2 * e / (B * K);
                    for (int b = 0; b < H; ++b) gW2[(size_t)b * K + a] += 2 * e * hi[b] / (B * K);
                }
                for (int a = 0; a < H; ++a) {
                    float s2 = 0;
                    for (int b = 0; b < K; ++b) {
                        const float e = oi[b] - yi[b];
                        s2 += (2 * e / (B * K)) * W2[(size_t)a * K + b];
                    }
                    const float dh = (hi[a] > 0) ? s2 : 0.f;
                    gb1[(size_t)a] += dh;
                    for (int b = 0; b < IN; ++b) gW1[(size_t)b * H + a] += dh * xi[b];
                }
            }
            totloss += loss / (B * K); ++cnt;
            a1.step(gW1); ab1.step(gb1); a2.step(gW2); ab2.step(gb2);
            std::copy(a1.w.begin(), a1.w.end(), W1.begin());
            std::copy(ab1.w.begin(), ab1.w.end(), b1.begin());
            std::copy(a2.w.begin(), a2.w.end(), W2.begin());
            std::copy(ab2.w.begin(), ab2.w.end(), b2.begin());
        }
        // 验证：固定噪声，比较预测与真噪声
        double vl = 0; int vc = 0;
        for (int i = split; i < n; i += 7) {
            const int t = T_STEPS / 2;
            const float ab = abar[(size_t)t];
            std::vector<float> xx((size_t)IN), hh((size_t)H), oo((size_t)K), yy((size_t)K);
            for (int k = 0; k < K; ++k) {
                const float eps = nz(rng);
                const float zt = std::sqrt(ab) * Zr[(size_t)i * K + k] + std::sqrt(1 - ab) * eps;
                for (int d = -WIN; d <= WIN; ++d) {
                    const int src = std::clamp(i + d, 0, n - 1);
                    xx[(size_t)((d + WIN) * K + k)] = (d == 0) ? zt : Zr[(size_t)src * K + k];
                }
                xx[(size_t)(CTX * K + k)] = Zo[(size_t)i * K + k];
                yy[(size_t)k] = eps;
            }
            for (int e = 0; e < 32; ++e) {
                const float f = std::pow(2.f, (float)e / 4.f);
                xx[(size_t)(CTX * K + K + e)] = std::sin((float)t / f);
            }
            for (int a = 0; a < H; ++a) {
                float s2 = b1[(size_t)a];
                for (int b = 0; b < IN; ++b) s2 += W1[(size_t)b * H + a] * xx[(size_t)b];
                hh[(size_t)a] = s2 > 0 ? s2 : 0.f;
            }
            for (int a = 0; a < K; ++a) {
                float s2 = b2[(size_t)a];
                for (int b = 0; b < H; ++b) s2 += W2[(size_t)b * K + a] * hh[(size_t)b];
                oo[(size_t)a] = s2;
                const float e = s2 - yy[(size_t)a];
                vl += (double)e * e;
            }
            vc += K;
        }
        std::printf("epoch %3d/%d  train %.5f  val %.5f\n", ep + 1, EPOCHS,
                    totloss / std::max(1, cnt), vl / std::max(1, vc));
        std::fflush(stdout);
    }

    // 导出 VXDM
    FILE* f = std::fopen(argv[3], "wb");
    if (!f) { std::fprintf(stderr, "写模型失败\n"); return 1; }
    std::fwrite("VXDM", 1, 4, f);
    int32_t meta[5] = {K, H, m, T_STEPS, 0};
    std::fwrite(meta, 4, 5, f);
    std::vector<float> muF((size_t)m);
    for (int j = 0; j < m; ++j) muF[(size_t)j] = (float)mu[(size_t)j];
    std::fwrite(muF.data(), 4, muF.size(), f);
    std::vector<float> Vk((size_t)K * m);
    for (int k = 0; k < K; ++k)
        for (int j = 0; j < m; ++j) Vk[(size_t)k * m + j] = (float)vecs[(size_t)k * m + j];
    std::fwrite(Vk.data(), 4, Vk.size(), f);
    std::fwrite(W1.data(), 4, W1.size(), f);
    std::fwrite(b1.data(), 4, b1.size(), f);
    std::fwrite(W2.data(), 4, W2.size(), f);
    std::fwrite(b2.data(), 4, b2.size(), f);
    std::fclose(f);
    std::printf("模型 -> %s\n", argv[3]);
    return 0;
}
