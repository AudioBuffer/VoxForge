// F0Net ONNX 推理（C++，动态加载 onnxruntime）
#pragma once
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <dlfcn.h>

#include "ort/onnxruntime_c_api.h"

namespace vx {

// ---------------- 简易 radix-2 FFT ----------------
struct Fft {
    int n = 0;
    std::vector<float> cosT, sinT;
    std::vector<int> rev;
    void init(int N) {
        n = N;
        cosT.resize(N / 2); sinT.resize(N / 2); rev.resize(N);
        for (int i = 0; i < N / 2; ++i) {
            cosT[i] = std::cos(2 * M_PI * i / N);
            sinT[i] = -std::sin(2 * M_PI * i / N);
        }
        int bits = 0; while ((1 << bits) < N) ++bits;
        for (int i = 0; i < N; ++i) {
            int r = 0;
            for (int b = 0; b < bits; ++b) r |= ((i >> b) & 1) << (bits - 1 - b);
            rev[i] = r;
        }
    }
    void run(std::vector<float>& re, std::vector<float>& im) const {
        for (int i = 0; i < n; ++i) {
            int j = rev[i];
            if (j > i) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
        }
        for (int len = 2; len <= n; len <<= 1) {
            const int half = len / 2, step = n / len;
            for (int i = 0; i < n; i += len) {
                for (int k = 0; k < half; ++k) {
                    const float wr = cosT[k * step], wi = sinT[k * step];
                    const int a = i + k, b = a + half;
                    const float tr = re[b] * wr - im[b] * wi;
                    const float ti = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - tr; im[b] = im[a] - ti;
                    re[a] += tr; im[a] += ti;
                }
            }
        }
    }
};

// ---------------- F0Net ----------------
class F0Net {
public:
    static constexpr int kSR = 16000;
    static constexpr int kWin = 1024;
    static constexpr int kHop = 160;      // 10ms
    static constexpr int kMel = 64;
    static constexpr int kFreq = kWin / 2 + 1;
    static constexpr int kBins = 180;
    static constexpr int kCtx = 100;      // 1 秒上下文

    bool load(const std::string& modelPath, const std::string& libPath) {
        so_ = dlopen(libPath.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!so_) { std::fprintf(stderr, "ORT 加载失败: %s\n", dlerror()); return false; }
        auto getBase = reinterpret_cast<const OrtApiBase* (*)(void)>(dlsym(so_, "OrtGetApiBase"));
        if (!getBase) { std::fprintf(stderr, "OrtGetApiBase 缺失\n"); return false; }
        api_ = getBase()->GetApi(32);
        if (!api_) { std::fprintf(stderr, "GetApi(32) 失败\n"); return false; }
        api_->GetAllocatorWithDefaultOptions(&alloc_);
        api_->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "f0net", &env_);
        api_->CreateSessionOptions(&opts_);
        api_->SetIntraOpNumThreads(opts_, 4);
        api_->SetSessionGraphOptimizationLevel(opts_, ORT_ENABLE_ALL);
        api_->CreateSession(env_, modelPath.c_str(), opts_, &session_);
        size_t ni = 0, no = 0;
        api_->SessionGetInputCount(session_, &ni);
        api_->SessionGetOutputCount(session_, &no);
        api_->SessionGetInputName(session_, 0, alloc_, &inName_);
        for (size_t i = 0; i < no; ++i) {
            char* nm = nullptr;
            api_->SessionGetOutputName(session_, i, alloc_, &nm);
            if (std::strcmp(nm, "logits") == 0) { outName_ = nm; break; }
        }
        if (!outName_) outName_ = const_cast<char*>("logits");
        initMel();
        fft_.init(kWin);
        return true;
    }

    ~F0Net() {
        if (session_) api_->ReleaseSession(session_);
        if (opts_) api_->ReleaseSessionOptions(opts_);
        if (env_) api_->ReleaseEnv(env_);
        if (so_) dlclose(so_);
    }

    // 输入 16k 单声道样本（长度任意），输出每 10ms 一个 f0
    // 训练时每段独立归一化；实时用滚动统计近似
    void normalizeRolling(std::vector<float>& mel, size_t T) {
        double mean = 0, var = 0;
        for (size_t m = 0; m < (size_t)kMel; ++m)
            for (size_t t = 0; t < T; ++t) mean += mel[m * T + t];
        mean /= (double)kMel * T;
        for (size_t m = 0; m < (size_t)kMel; ++m)
            for (size_t t = 0; t < T; ++t) {
                const double d = mel[m * T + t] - mean;
                var += d * d;
            }
        var /= (double)kMel * T;
        const float sd = (float)std::sqrt(var) + 1e-5f;
        if (rollN_ == 0) { rollMean_ = (float)mean; rollVar_ = sd; }
        else {
            rollMean_ = rollMean_ * 0.98f + (float)mean * 0.02f;
            rollVar_ = rollVar_ * 0.98f + sd * 0.02f;
        }
        rollN_++;
        for (float& v : mel) v = (v - rollMean_) / rollVar_;
    }

    std::vector<float> run(const std::vector<float>& x16k) {
        std::vector<float> melFlat;
        const int T = (int)((x16k.size() - kWin) / kHop) + 1;
        if (T <= 0) return {};
        melFlat.resize((size_t)kMel * T);
        std::vector<float> re(kWin), im(kWin);
        for (int t = 0; t < T; ++t) {
            for (int i = 0; i < kWin; ++i) {
                re[i] = x16k[t * kHop + i] * (0.5f - 0.5f * std::cos(2 * M_PI * i / (kWin - 1)));
                im[i] = 0;
            }
            fft_.run(re, im);
            for (int m = 0; m < kMel; ++m) {
                float s = 0;
                for (int f = 0; f < kFreq; ++f) {
                    const float p = re[f] * re[f] + im[f] * im[f];
                    s += p * melMat_[(size_t)m * kFreq + f];
                }
                melFlat[(size_t)m * T + t] = std::log(std::max(1e-10f, s));
            }
        }
        normalizeRolling(melFlat, (size_t)T);

        std::vector<int64_t> shape{1, kMel, T};
        OrtMemoryInfo* mi = nullptr;
        api_->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &mi);
        OrtValue* in = nullptr;
        api_->CreateTensorWithDataAsOrtValue(mi, melFlat.data(), melFlat.size() * sizeof(float),
                                             shape.data(), shape.size(), ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &in);
        const char* inNames[] = {inName_};
        const char* outNames[] = {outName_};
        OrtValue* out = nullptr;
        api_->Run(session_, nullptr, inNames, (const OrtValue* const*)&in, 1, outNames, 1, &out);
        float* data = nullptr;
        api_->GetTensorMutableData(out, (void**)&data);
        // 输出 [1, T, 181]
        std::vector<float> f0(T, 0.f);
        for (int t = 0; t < T; ++t) {
            const float* row = data + (size_t)t * (kBins + 1);
            int best = 0; float bv = row[0];
            for (int b = 1; b < kBins; ++b) if (row[b] > bv) { bv = row[b]; best = b; }
            const float voiced = row[kBins];
            f0[t] = voiced > 0.f ? binHz_[best] : 0.f;
        }
        api_->ReleaseValue(out);
        api_->ReleaseValue(in);
        api_->ReleaseMemoryInfo(mi);
        return f0;
    }

private:
    static float hzToMel(float f) { return 2595.f * std::log10(1.f + f / 700.f); }
    static float melToHz(float m) { return 700.f * (std::pow(10.f, m / 2595.f) - 1.f); }

    void initMel() {
        melMat_.assign((size_t)kMel * kFreq, 0.f);
        // Slaney 风格三角滤波器
        std::vector<float> edges(kMel + 2);
        const float mlo = hzToMel(40.f), mhi = hzToMel(kSR / 2.f);
        for (int i = 0; i < kMel + 2; ++i)
            edges[i] = melToHz(mlo + (mhi - mlo) * i / (kMel + 1));
        for (int m = 0; m < kMel; ++m) {
            const float lo = edges[m], ce = edges[m + 1], hi = edges[m + 2];
            for (int f = 0; f < kFreq; ++f) {
                const float hz = (float)f * kSR / kWin;
                float w = 0;
                if (hz >= lo && hz <= ce && ce > lo) w = (hz - lo) / (ce - lo);
                else if (hz > ce && hz <= hi && hi > ce) w = (hi - hz) / (hi - ce);
                melMat_[(size_t)m * kFreq + f] = w;
            }
        }
        binHz_.resize(kBins);
        const float lo = 55.f, hi = 1200.f;
        const float a = std::log(lo), b = std::log(hi);
        for (int i = 0; i < kBins; ++i) {
            const float e0 = std::exp(a + (b - a) * i / kBins);
            const float e1 = std::exp(a + (b - a) * (i + 1) / kBins);
            binHz_[i] = std::sqrt(e0 * e1);
        }
    }

    void* so_ = nullptr;
    const OrtApi* api_ = nullptr;
    OrtEnv* env_ = nullptr;
    OrtSessionOptions* opts_ = nullptr;
    OrtSession* session_ = nullptr;
    OrtAllocator* alloc_ = nullptr;
    char* inName_ = nullptr;
    char* outName_ = nullptr;
    Fft fft_;
    std::vector<float> melMat_;
    float rollMean_ = 0.f, rollVar_ = 1.f;
    size_t rollN_ = 0;
    std::vector<float> binHz_;
};

}  // namespace vx
