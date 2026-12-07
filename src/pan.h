// 声像与深度（不做 HRTF）
//
// 左右：强度差 (ILD) + 时间差 (ITD，最大 ~0.63ms)
// 前后：高频遮掩（距离越远，高频衰减越多）
// 距离：整体强度
#pragma once
#include <cmath>
#include <vector>

namespace vx {

struct PanParams {
    float pan = 0.0f;        // -1 左 .. +1 右
    float depth = 0.0f;      // -1 前 .. +1 后
    float distance = 0.0f;   // 0 近 .. 1 远
    float width = 0.0f;      // 声场宽度（ITD 系数）
};

class Panner {
public:
    void setSampleRate(double sr) { sr_ = sr; }

    // 处理立体声（原地写 L/R）
    void process(const std::vector<float>& in, std::vector<float>& L,
                 std::vector<float>& R, const PanParams& p) {
        const size_t n = in.size();
        L.assign(n, 0.0f); R.assign(n, 0.0f);

        // 1) 强度差（等功率）
        const float a = (p.pan + 1.0f) * 0.5f;              // 0..1
        const float gL = std::cos(a * 1.5707963f);
        const float gR = std::sin(a * 1.5707963f);

        // 2) 时间差：左偏时右耳滞后
        const float itdSec = 0.00063f * p.pan * (1.0f + p.width);
        const int delay = (int)std::lround(itdSec * sr_);
        const int dL = delay > 0 ? delay : 0;               // 右声道延迟量
        const int dR = delay < 0 ? -delay : 0;              // 左声道延迟量

        // 3) 距离衰减 + 高频遮掩（单极点低通，越远越暗）
        const float distGain = 1.0f / (1.0f + 1.6f * p.distance);
        const float back = (p.depth + 1.0f) * 0.5f;         // 0 前 .. 1 后
        const float cutHz = 20000.0f * std::pow(0.22f, back); // 后方切到约 4.4k
        const float alpha = 1.0f - std::exp(-2.0f * 3.14159265f * cutHz / (float)sr_);

        float lpL = 0.0f, lpR = 0.0f;
        for (size_t i = 0; i < n; ++i) {
            const float x = in[i] * distGain;
            lpL += alpha * (x - lpL);
            lpR += alpha * (x - lpR);
            const float sL = (i >= (size_t)dL) ? in[i - dL] * distGain : 0.0f;
            const float sR = (i >= (size_t)dR) ? in[i - dR] * distGain : 0.0f;
            // 高频遮掩叠加在延迟信号上
            // 前后：低通（后方高频被遮掩）
            L[i] = lpL * gL;
            R[i] = lpR * gR;
        }
        return;
    }

private:
    double sr_ = 44100.0;
};

}  // namespace vx
