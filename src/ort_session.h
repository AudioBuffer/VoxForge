// 极简 ONNX Runtime 封装：dlopen 动态加载，不静态链接
#pragma once
#include <cstdio>
#include <cstring>
#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#include <string>
#include <vector>

#include "onnxruntime_c_api.h"

namespace vx {

class NsfSession {
public:
    bool open(const std::string& modelPath, int threads = 4) {
        api_ = loadApi();
        if (!api_) return false;

        OrtStatus* st = nullptr;
        if (!env_) st = api_->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "voxforge", &env_);
        if (st) { msg_ = api_->GetErrorMessage(st); return false; }
        OrtSessionOptions* so = nullptr;
        st = api_->CreateSessionOptions(&so);
        if (st) { msg_ = api_->GetErrorMessage(st); return false; }
        api_->SetIntraOpNumThreads(so, threads);
        api_->SetSessionGraphOptimizationLevel(so, ORT_ENABLE_ALL);

        st = api_->CreateSession(env_, modelPath.c_str(), so, &sess_);
        api_->ReleaseSessionOptions(so);
        if (st) { msg_ = api_->GetErrorMessage(st); return false; }
        return true;
    }

    // 两个 float 输入（mel[1,T,128], f0[1,T]）→ 一个 float 输出
    bool run2(const std::vector<float>& melA, const std::vector<int64_t>& melShape,
              const std::vector<float>& f0A, const std::vector<int64_t>& f0Shape,
              std::vector<float>& out) {
        OrtMemoryInfo* mem = nullptr;
        if (api_->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &mem)) return false;

        const char* inNames[] = {"mel", "f0"};
        const char* outNames[] = {"waveform"};
        OrtValue* in[2] = {nullptr, nullptr};
        OrtValue* ov = nullptr;
        OrtStatus* st = nullptr;

        st = api_->CreateTensorWithDataAsOrtValue(mem, (void*)melA.data(),
                                                  melA.size() * sizeof(float),
                                                  melShape.data(), melShape.size(),
                                                  ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &in[0]);
        if (!st)
            st = api_->CreateTensorWithDataAsOrtValue(mem, (void*)f0A.data(),
                                                      f0A.size() * sizeof(float),
                                                      f0Shape.data(), f0Shape.size(),
                                                      ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &in[1]);
        if (st) { msg_ = api_->GetErrorMessage(st); api_->ReleaseMemoryInfo(mem); return false; }

        st = api_->Run(sess_, nullptr, inNames, (const OrtValue* const*)in, 2, outNames, 1, &ov);
        for (int i = 0; i < 2; ++i) api_->ReleaseValue(in[i]);
        if (st) { msg_ = api_->GetErrorMessage(st); api_->ReleaseMemoryInfo(mem); return false; }

        OrtTensorTypeAndShapeInfo* info = nullptr;
        api_->GetTensorTypeAndShape(ov, &info);
        size_t n = 0;
        api_->GetTensorShapeElementCount(info, &n);
        float* p = nullptr;
        api_->GetTensorMutableData(ov, (void**)&p);
        out.assign(p, p + n);
        api_->ReleaseTensorTypeAndShapeInfo(info);
        api_->ReleaseValue(ov);
        api_->ReleaseMemoryInfo(mem);
        return true;
    }

    const std::string& error() const { return msg_; }

private:
    static const OrtApi* loadApi() {
#if defined(_WIN32)
        HMODULE h = LoadLibraryA("onnxruntime.dll");
        if (!h) return nullptr;
        using GetBaseFn = const OrtApiBase* (*)();
        auto getBase = (GetBaseFn)(void*)GetProcAddress(h, "OrtGetApiBase");
#else
        void* h = dlopen("libonnxruntime.so", RTLD_NOW | RTLD_LOCAL);
        if (!h) h = dlopen("libonnxruntime.so.1.32.0", RTLD_NOW | RTLD_LOCAL);
        if (!h) h = dlopen("third_party/ort/libonnxruntime.so.1.32.0", RTLD_NOW | RTLD_LOCAL);
        if (!h) h = dlopen("/opt/python/lib/python3.12/site-packages/onnxruntime/capi/libonnxruntime.so.1.32.0",
                           RTLD_NOW | RTLD_LOCAL);
        if (!h) return nullptr;
        using GetBaseFn = const OrtApiBase* (*)();
        auto getBase = (GetBaseFn)dlsym(h, "OrtGetApiBase");
#endif
        if (!getBase) return nullptr;
        const OrtApiBase* base = getBase();
        // 逐级降版本请求，兼容不同运行时
        for (int v = ORT_API_VERSION; v >= 15; --v) {
            const OrtApi* a = base->GetApi((uint32_t)v);
            if (a) return a;
        }
        return nullptr;
    }

    const OrtApi* api_ = nullptr;
    OrtEnv* env_ = nullptr;
    OrtSession* sess_ = nullptr;
    std::string msg_;
};

}  // namespace vx
