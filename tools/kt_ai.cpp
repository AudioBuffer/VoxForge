// kt_ai - 残差修正 + 声码器：DSP 波形 -> 梅尔 -> 残差修正 -> 波形
//
// 用法: kt_ai <in.wav> <residual.bin> <nsf.onnx> <out.wav>
#include "compat.h"
#include "mel128.h"
#include "ort_session.h"
#include "wav.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

struct ResidualModel {
    int K = 0, H = 0, M = 0;
    std::vector<float> mu, Vk, W1, b1, W2, b2;

    bool load(const char* path) {
        FILE* f = std::fopen(path, "rb");
        if (!f) return false;
        char magic[4];
        int32_t meta[4];
        if (std::fread(magic, 1, 4, f) != 4 || std::memcmp(magic, "VXRS", 4) != 0) { std::fclose(f); return false; }
        if (std::fread(meta, 4, 4, f) != 4) { std::fclose(f); return false; }
        K = meta[0]; H = meta[1]; M = meta[2];
        auto rd = [&](size_t n) {
            std::vector<float> v(n);
            if (std::fread(v.data(), 4, n, f) != n) v.clear();
            return v;
        };
        mu = rd((size_t)M);
        Vk = rd((size_t)K * M);
        W1 = rd((size_t)K * H);
        b1 = rd((size_t)H);
        W2 = rd((size_t)H * K);
        b2 = rd((size_t)K);
        std::fclose(f);
        return !b2.empty();
    }

    // mel[m] -> mel + Vk^T * mlp(Vk * (mel-mu))
    void apply(std::vector<float>& mel) const {
        std::vector<float> z((size_t)K, 0.f), h((size_t)H, 0.f), o((size_t)K, 0.f);
        for (int k = 0; k < K; ++k) {
            double s = 0.0;
            for (int j = 0; j < M; ++j)
                s += (mel[(size_t)j] - mu[(size_t)j]) * Vk[(size_t)k * M + j];
            z[(size_t)k] = (float)s;
        }
        for (int a = 0; a < H; ++a) {
            float s = b1[(size_t)a];
            for (int k = 0; k < K; ++k) s += W1[(size_t)k * H + a] * z[(size_t)k];
            h[(size_t)a] = s > 0 ? s : 0.f;
        }
        for (int k = 0; k < K; ++k) {
            float s = b2[(size_t)k];
            for (int a = 0; a < H; ++a) s += W2[(size_t)a * K + k] * h[(size_t)a];
            o[(size_t)k] = s;
        }
        for (int j = 0; j < M; ++j) {
            float acc = mel[(size_t)j];
            for (int k = 0; k < K; ++k) acc += o[(size_t)k] * Vk[(size_t)k * M + j];
            mel[(size_t)j] = acc;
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
        double best = 0.0; int lag = 0;
        for (int L = 44100 / 800; L <= 44100 / 80; ++L) {
            double c = 0.0;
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
        std::fprintf(stderr, "用法: kt_ai <in.wav> <residual.bin> <nsf.onnx> <out.wav>\n");
        return 2;
    }
    std::vector<float> x;
    int sr = 0;
    if (!vx::readWav16(argv[1], x, sr) || sr != 44100) {
        std::fprintf(stderr, "读取失败或非 44.1kHz\n");
        return 1;
    }

    ResidualModel rm;
    if (!rm.load(argv[2])) { std::fprintf(stderr, "残差模型加载失败\n"); return 1; }
    std::printf("残差模型 K=%d H=%d M=%d\n", rm.K, rm.H, rm.M);

    vx::Mel128 mel;
    auto frames = mel.compute(x);
    const size_t T = frames.size();

    // 逐帧残差修正（先算，再做时间平滑）
    for (size_t t = 0; t < T; ++t) rm.apply(frames[t]);
    {
        const int W = 2;
        auto sm = frames;
        for (size_t t = 0; t < T; ++t)
            for (int j = 0; j < (int)frames[0].size(); ++j) {
                double acc = 0.0; int cnt = 0;
                for (int d = -W; d <= W; ++d) {
                    const long tt = (long)t + d;
                    if (tt < 0 || tt >= (long)T) continue;
                    acc += frames[(size_t)tt][(size_t)j];
                    ++cnt;
                }
                sm[t][(size_t)j] = (float)(acc / std::max(1, cnt));
            }
        frames.swap(sm);
    }
    std::printf("修正 %zu 帧（已平滑）\n", T);

    std::vector<float> melFlat((size_t)T * vx::Mel128::kMels);
    for (size_t t = 0; t < T; ++t)
        std::copy(frames[t].begin(), frames[t].end(),
                  melFlat.begin() + (long)(t * vx::Mel128::kMels));

    auto f0 = estimateF0(x);
    f0.resize(T, 0.f);

    vx::NsfSession sess;
    if (!sess.open(argv[3], 8)) {
        std::fprintf(stderr, "声码器加载失败: %s\n", sess.error().c_str());
        return 1;
    }
    std::vector<float> out;
    std::vector<int64_t> ms{1, (int64_t)T, vx::Mel128::kMels};
    std::vector<int64_t> fs{1, (int64_t)T};
    if (!sess.run2(melFlat, ms, f0, fs, out)) {
        std::fprintf(stderr, "推理失败: %s\n", sess.error().c_str());
        return 1;
    }

    float pk = 1e-6f;
    for (float v : out) pk = std::max(pk, std::fabs(v));
    for (float& v : out) v = std::max(-0.95f, std::min(0.95f, v * (0.85f / pk)));
    vx::writeWav16(argv[4], out, 44100);
    std::printf("%s  %.2fs\n", argv[4], out.size() / 44100.0);
    return 0;
}
