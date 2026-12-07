// vox_train - 残差模型训练器（纯 C++，无 Python 依赖）
//
// 读 VXD1 二进制数据集，做：
//   1. 线性插值对齐（无 DTW 时兜底）
//   2. PCA 潜空间（幂迭代 + 去膨胀）
//   3. MLP + Adam 训练
//   4. 导出引擎可加载的 VXRS 模型
//
// 用法: vox_train <dataset.bin> <out.bin> [latent=64] [hidden=128] [epochs=40]
#include "compat.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <random>
#include <string>
#include <vector>

namespace {

struct Dataset {
    int n = 0, m = 0;
    std::vector<float> ours, real;
};

bool loadDataset(const char* path, Dataset& ds) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    char magic[4];
    if (std::fread(magic, 1, 4, f) != 4 || std::memcmp(magic, "VXD1", 4) != 0) {
        std::fclose(f);
        return false;
    }
    int32_t hdr[2];
    if (std::fread(hdr, 4, 2, f) != 2) { std::fclose(f); return false; }
    ds.n = hdr[0];
    ds.m = hdr[1];
    ds.ours.resize((size_t)ds.n * ds.m);
    ds.real.resize((size_t)ds.n * ds.m);
    size_t got = std::fread(ds.ours.data(), 4, ds.ours.size(), f);
    got += std::fread(ds.real.data(), 4, ds.real.size(), f);
    std::fclose(f);
    return got == ds.ours.size() + ds.real.size();
}

// 幂迭代求对称矩阵前 K 个特征向量（去膨胀）
void topEigen(const std::vector<double>& C, int m, int K,
              std::vector<double>& vecs, std::vector<double>& vals) {
    vecs.assign((size_t)K * m, 0.0);
    vals.assign((size_t)K, 0.0);
    std::mt19937 rng(1234);
    std::normal_distribution<double> nd(0.0, 1.0);

    std::vector<double> work = C;   // 会被去膨胀修改
    std::vector<double> v((size_t)m), w((size_t)m);
    for (int k = 0; k < K; ++k) {
        for (int i = 0; i < m; ++i) v[(size_t)i] = nd(rng);
        double lambda = 0.0;
        for (int it = 0; it < 200; ++it) {
            // w = work * v
            for (int i = 0; i < m; ++i) {
                double s = 0.0;
                const double* row = &work[(size_t)i * m];
                for (int j = 0; j < m; ++j) s += row[j] * v[(size_t)j];
                w[(size_t)i] = s;
            }
            double nrm = 0.0;
            for (int i = 0; i < m; ++i) nrm += w[(size_t)i] * w[(size_t)i];
            nrm = std::sqrt(std::max(1e-30, nrm));
            double dot = 0.0;
            for (int i = 0; i < m; ++i) { w[(size_t)i] /= nrm; dot += w[(size_t)i] * v[(size_t)i]; }
            v.swap(w);
            lambda = nrm;
            if (std::fabs(std::fabs(dot) - 1.0) < 1e-10) break;
        }
        vals[(size_t)k] = lambda;
        for (int i = 0; i < m; ++i) vecs[(size_t)k * m + i] = v[(size_t)i];
        // 去膨胀：work -= lambda * v v^T
        for (int i = 0; i < m; ++i)
            for (int j = 0; j < m; ++j)
                work[(size_t)i * m + j] -= lambda * v[(size_t)i] * v[(size_t)j];
    }
}

struct Adam {
    std::vector<float> w, m, v;
    float lr;
    int t = 0;
    Adam(size_t n, float lr_) : w(n), m(n, 0.0f), v(n, 0.0f), lr(lr_) {}
    void step(const std::vector<float>& g) {
        ++t;
        const float b1 = 0.9f, b2 = 0.999f, eps = 1e-8f;
        const float c1 = 1.0f - std::pow(b1, (float)t);
        const float c2 = 1.0f - std::pow(b2, (float)t);
        for (size_t i = 0; i < w.size(); ++i) {
            m[i] = b1 * m[i] + (1 - b1) * g[i];
            v[i] = b2 * v[i] + (1 - b2) * g[i] * g[i];
            w[i] -= lr * (m[i] / c1) / (std::sqrt(v[i] / c2) + eps);
        }
    }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "用法: vox_train <dataset.bin> <out.bin> [latent] [hidden] [epochs]\n");
        return 2;
    }
    const int K = (argc > 3) ? std::atoi(argv[3]) : 64;
    const int H = (argc > 4) ? std::atoi(argv[4]) : 128;
    const int EPOCHS = (argc > 5) ? std::atoi(argv[5]) : 40;
    const int B = 256;
    const float LR = 2e-3f;

    Dataset ds;
    if (!loadDataset(argv[1], ds)) {
        std::fprintf(stderr, "读取数据集失败\n");
        return 1;
    }
    const int n = ds.n, m = ds.m;
    std::printf("数据: %d 帧 x %d 维\n", n, m);

    // 残差与均值
    std::vector<double> mu((size_t)m, 0.0);
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < m; ++j) mu[(size_t)j] += ds.real[(size_t)i * m + j];
    for (int j = 0; j < m; ++j) mu[(size_t)j] /= n;

    std::vector<double> C((size_t)m * m, 0.0);
    std::vector<double> buf((size_t)m);
    double residVar = 0.0;
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < m; ++j) buf[(size_t)j] = ds.real[(size_t)i * m + j] - mu[(size_t)j];
        for (int a = 0; a < m; ++a) {
            const double va = buf[(size_t)a];
            double* row = &C[(size_t)a * m];
            for (int b = 0; b < m; ++b) row[b] += va * buf[(size_t)b];
        }
        double d = 0.0;
        for (int j = 0; j < m; ++j) {
            const double e = ds.real[(size_t)i * m + j] - ds.ours[(size_t)i * m + j];
            d += e * e;
        }
        residVar += d / m;
    }
    for (auto& c : C) c /= n;
    std::printf("残差方差 %.3f\n", residVar / n);

    std::vector<double> vecs, vals;
    topEigen(C, m, K, vecs, vals);
    double total = 0.0;
    for (int j = 0; j < m; ++j) total += C[(size_t)j * m + j];
    double kept = 0.0;
    for (int k = 0; k < K; ++k) kept += vals[(size_t)k];
    std::printf("潜空间 %d 维，解释方差 %.1f%%\n", K, 100.0 * kept / std::max(1e-9, total));

    // 投影
    std::vector<float> Zo((size_t)n * K), Yz((size_t)n * K);
    for (int i = 0; i < n; ++i) {
        for (int k = 0; k < K; ++k) {
            double so = 0.0, sr = 0.0;
            const double* vk = &vecs[(size_t)k * m];
            for (int j = 0; j < m; ++j) {
                so += (ds.ours[(size_t)i * m + j] - mu[(size_t)j]) * vk[j];
                sr += (ds.real[(size_t)i * m + j] - mu[(size_t)j]) * vk[j];
            }
            Zo[(size_t)i * K + k] = (float)so;
            Yz[(size_t)i * K + k] = (float)(sr - so);
        }
    }

    // 训练
    std::mt19937 rng(0);
    std::normal_distribution<float> nd(0.0f, 0.2f);
    std::vector<float> W1((size_t)K * H), b1((size_t)H, 0.0f);
    std::vector<float> W2((size_t)H * K), b2((size_t)K, 0.0f);
    for (auto& w : W1) w = nd(rng);
    for (auto& w : W2) w = nd(rng);
    Adam aW1(W1.size(), LR), ab1(b1.size(), LR), aW2(W2.size(), LR), ab2(b2.size(), LR);

    std::vector<int> order(n);
    for (int i = 0; i < n; ++i) order[(size_t)i] = i;
    std::shuffle(order.begin(), order.end(), rng);
    const int split = (int)(n * 0.9);

    std::vector<float> h((size_t)B * H), out((size_t)B * K), dh((size_t)B * H);
    std::vector<float> gW1(W1.size()), gb1(b1.size()), gW2(W2.size()), gb2(b2.size());
    std::vector<float> x((size_t)B * K), y((size_t)B * K);

    for (int ep = 0; ep < EPOCHS; ++ep) {
        double tot = 0.0;
        int cnt = 0;
        for (int s = 0; s + B <= split; s += B) {
            for (int i = 0; i < B; ++i) {
                const int idx = order[(size_t)(s + i)];
                std::memcpy(&x[(size_t)i * K], &Zo[(size_t)idx * K], K * sizeof(float));
                std::memcpy(&y[(size_t)i * K], &Yz[(size_t)idx * K], K * sizeof(float));
            }
            // 前向
            std::fill(gW1.begin(), gW1.end(), 0.0f);
            std::fill(gb1.begin(), gb1.end(), 0.0f);
            std::fill(gW2.begin(), gW2.end(), 0.0f);
            std::fill(gb2.begin(), gb2.end(), 0.0f);
            double loss = 0.0;
            for (int i = 0; i < B; ++i) {
                const float* xi = &x[(size_t)i * K];
                float* hi = &h[(size_t)i * H];
                for (int a = 0; a < H; ++a) {
                    float s2 = b1[(size_t)a];
                    for (int b = 0; b < K; ++b) s2 += W1[(size_t)b * H + a] * xi[b];
                    hi[a] = s2 > 0 ? s2 : 0.0f;
                }
                float* oi = &out[(size_t)i * K];
                for (int a = 0; a < K; ++a) {
                    float s2 = b2[(size_t)a];
                    for (int b = 0; b < H; ++b) s2 += W2[(size_t)b * K + a] * hi[b];
                    oi[a] = s2;
                }
                const float* yi = &y[(size_t)i * K];
                for (int a = 0; a < K; ++a) {
                    const float e = oi[a] - yi[a];
                    loss += (double)e * e;
                    gb2[(size_t)a] += 2 * e / B;
                    for (int b = 0; b < H; ++b) gW2[(size_t)b * K + a] += 2 * e * hi[b] / B;
                }
                // 反向到隐藏层
                for (int a = 0; a < H; ++a) {
                    float s2 = 0.0f;
                    for (int b = 0; b < K; ++b) {
                        const float e = oi[b] - yi[b];
                        s2 += (2 * e / B) * W2[(size_t)a * K + b];
                    }
                    dh[(size_t)a] = (hi[a] > 0) ? s2 : 0.0f;
                    gb1[(size_t)a] += dh[(size_t)a];
                    for (int b = 0; b < K; ++b) gW1[(size_t)b * H + a] += dh[(size_t)a] * xi[b];
                }
            }
            tot += loss / (B * K);
            ++cnt;
            aW1.step(gW1); ab1.step(gb1); aW2.step(gW2); ab2.step(gb2);
            // 把 Adam 更新后的权重写回（Adam 持有自己的副本）
            std::copy(aW1.w.begin(), aW1.w.end(), W1.begin());
            std::copy(ab1.w.begin(), ab1.w.end(), b1.begin());
            std::copy(aW2.w.begin(), aW2.w.end(), W2.begin());
            std::copy(ab2.w.begin(), ab2.w.end(), b2.begin());
        }
        // 验证
        double vloss = 0.0, base = 0.0;
        int vc = 0;
        for (int i = split; i < n; ++i) {
            const float* xi = &Zo[(size_t)i * K];
            const float* yi = &Yz[(size_t)i * K];
            std::vector<float> hv((size_t)H);
            for (int a = 0; a < H; ++a) {
                float s2 = b1[(size_t)a];
                for (int b = 0; b < K; ++b) s2 += W1[(size_t)b * H + a] * xi[b];
                hv[(size_t)a] = s2 > 0 ? s2 : 0.0f;
            }
            for (int a = 0; a < K; ++a) {
                float o = b2[(size_t)a];
                for (int b = 0; b < H; ++b) o += W2[(size_t)b * K + a] * hv[(size_t)b];
                const float e = o - yi[a];
                vloss += (double)e * e;
                base += (double)yi[a] * yi[a];
            }
            ++vc;
        }
        vloss /= std::max(1, vc * K);
        base /= std::max(1, vc * K);
        std::printf("epoch %3d/%d  train %.4f  val %.4f  零基线 %.4f\n",
                    ep + 1, EPOCHS, tot / std::max(1, cnt), vloss, base);
        std::fflush(stdout);
    }

    // 导出 VXRS
    FILE* f = std::fopen(argv[2], "wb");
    if (!f) { std::fprintf(stderr, "写模型失败\n"); return 1; }
    char magic[4] = {'V', 'X', 'R', 'S'};
    std::fwrite(magic, 1, 4, f);
    int32_t meta[4] = {K, H, m, 0};
    std::fwrite(meta, 4, 4, f);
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
    std::printf("模型 -> %s\n", argv[2]);
    return 0;
}
