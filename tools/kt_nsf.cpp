// kt_nsf - 声码器推理：波形 -> 梅尔+f0 -> NSF-HiFiGAN -> 波形
//   用法: kt_nsf <in.wav> <out.wav> <model.onnx>
#include "compat.h"
#include "mel128.h"
#include "ort_session.h"
#include "wav.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

// 逐帧自相关估 F0（与声码器帧率一致：hop 512）
std::vector<float> estimateF0(const std::vector<float>& x) {
    const int hop = vx::Mel128::kHop;
    const size_t n = x.size() / (size_t)hop;
    std::vector<float> f0(n, 0.0f);
    const int W = 1024;
    for (size_t i = 0; i < n; ++i) {
        const size_t off = i * (size_t)hop;
        if (off + (size_t)W >= x.size()) break;
        double best = 0.0;
        int bestLag = 0;
        for (int lag = 44100 / 800; lag <= 44100 / 80; ++lag) {
            double c = 0.0;
            for (int k = 0; k < W - lag; k += 4)
                c += (double)x[off + (size_t)k] * x[off + (size_t)(k + lag)];
            if (c > best) { best = c; bestLag = lag; }
        }
        f0[i] = bestLag > 0 ? (float)(44100.0 / bestLag) : 0.0f;
    }
    return f0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "用法: kt_nsf <in.wav> <out.wav> <model.onnx>\n");
        return 2;
    }
    std::vector<float> x;
    int sr = 0;
    if (!vx::readWav16(argv[1], x, sr)) { std::fprintf(stderr, "读取失败\n"); return 1; }
    if (sr != vx::Mel128::kSR) {
        std::fprintf(stderr, "需要 44.1kHz，实际 %d\n", sr);
        return 1;
    }

    vx::Mel128 mel;
    auto frames = mel.compute(x);
    const size_t T = frames.size();
    std::printf("帧 %zu\n", T);

    std::vector<float> melFlat((size_t)T * vx::Mel128::kMels);
    for (size_t t = 0; t < T; ++t)
        std::copy(frames[t].begin(), frames[t].end(),
                  melFlat.begin() + (long)(t * vx::Mel128::kMels));

    // 优先用引擎导出的 <in.wav>.f0（精确），否则自相关估算
    std::vector<float> f0;
    {
        const std::string f0p = std::string(argv[1]) + ".f0";
        if (FILE* ff = std::fopen(f0p.c_str(), "rb")) {
            float v;
            while (std::fread(&v, sizeof v, 1, ff) == 1) f0.push_back(v);
            std::fclose(ff);
            std::printf("使用外部 F0: %zu 帧（5ms 帧 → 重采样到 %zu 帧）\n", f0.size(), T);
            std::vector<float> mapped(T, 0.0f);
            for (size_t i = 0; i < T; ++i) {
                const size_t idx = (size_t)(i * vx::Mel128::kHop * 1000.0 / 44100.0 / 5.0);
                mapped[i] = idx < f0.size() ? f0[idx] : 0.0f;
            }
            f0.swap(mapped);
        } else {
            f0 = estimateF0(x);
        }
    }
    f0.resize(T, 0.0f);
    // 清浊判定：自相关峰太低的帧强制 f0=0（辅音/静音）
    {
        const int W = 1024;
        int zeroed = 0;
        for (size_t i = 0; i < T; ++i) {
            const size_t off = i * (size_t)vx::Mel128::kHop;
            if (off + (size_t)W >= x.size()) { f0[i] = 0.0f; continue; }
            double e0 = 0.0;
            for (int k = 0; k < W; k += 2) e0 += (double)x[off + (size_t)k] * x[off + (size_t)k];
            if (e0 < 1e-6) { f0[i] = 0.0f; ++zeroed; continue; }
            const int lag = (f0[i] > 20.0f) ? (int)(44100.0 / f0[i]) : 0;
            if (lag <= 0 || lag >= W) { f0[i] = 0.0f; ++zeroed; continue; }
            double c = 0.0;
            for (int k = 0; k < W - lag; k += 2) c += (double)x[off + (size_t)k] * x[off + (size_t)(k + lag)];
            const double r = c / std::max(1e-9, e0 * 0.5);
            if (r < 0.30) { f0[i] = 0.0f; ++zeroed; }
        }
        std::printf("清音帧 %d / %zu\n", zeroed, T);
    }

    vx::NsfSession sess;
    if (!sess.open(argv[3], 8)) {
        std::fprintf(stderr, "模型加载失败: %s\n", sess.error().c_str());
        return 1;
    }
    std::vector<float> out;
    std::vector<int64_t> melShape{1, (int64_t)T, vx::Mel128::kMels};
    std::vector<int64_t> f0Shape{1, (int64_t)T};
    if (!sess.run2(melFlat, melShape, f0, f0Shape, out)) {
        std::fprintf(stderr, "推理失败: %s\n", sess.error().c_str());
        return 1;
    }
    std::printf("输出样本 %zu (%.2fs)\n", out.size(), out.size() / 44100.0);

    float pk = 1e-6f;
    for (float v : out) pk = std::max(pk, std::fabs(v));
    for (float& v : out) v = std::max(-0.95f, std::min(0.95f, v * (0.85f / pk)));

    vx::writeWav16(argv[2], out, 44100);
    std::printf("%s\n", argv[2]);
    return 0;
}
