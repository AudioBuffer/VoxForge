// 128 维对数梅尔（与 librosa slaney + center=True 对齐）
//
// 参数固定为 NSF-HiFiGAN 声码器要求的：
//   sr 44100, n_fft 2048, hop 512, 128 mels, fmin 40, fmax 16000,
//   win=periodic hann, power=2.0, log(max(x,1e-5))
#pragma once
#include "compat.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace vx {

class Mel128 {
public:
    static constexpr int kSR = 44100;
    static constexpr int kNfft = 2048;
    static constexpr int kHop = 512;
    static constexpr int kMels = 128;
    static constexpr double kFmin = 40.0;
    static constexpr double kFmax = 16000.0;

    Mel128() { buildBank(); }

    // 波形 -> [帧数][128] 的对数梅尔
    std::vector<std::vector<float>> compute(const std::vector<float>& x) const {
        const int half = kNfft / 2;
        std::vector<float> win(kNfft);
        for (int i = 0; i < kNfft; ++i)
            win[(size_t)i] = (float)(0.5 - 0.5 * std::cos(2 * M_PI * i / kNfft));   // periodic

        // center=True：两端各反射 pad kNfft/2
        const int pad = kNfft / 2;
        std::vector<float> p((size_t)x.size() + 2 * (size_t)pad);
        for (int i = 0; i < pad; ++i) {
            const size_t src = std::min(x.size() - 1, (size_t)(pad - i));
            p[(size_t)i] = x[src];
        }
        std::copy(x.begin(), x.end(), p.begin() + pad);
        for (int i = 0; i < pad; ++i) {
            const long src = (long)x.size() - 2 - i;
            p[(size_t)(pad + x.size() + (size_t)i)] = x[(size_t)std::max(0L, src)];
        }

        const size_t frames = (p.size() >= (size_t)kNfft) ? (p.size() - kNfft) / kHop + 1 : 0;
        std::vector<std::vector<float>> out(frames, std::vector<float>((size_t)kMels, 0.0f));

        std::vector<std::complex<float>> buf((size_t)kNfft);
        for (size_t t = 0; t < frames; ++t) {
            const size_t off = t * kHop;
            for (int i = 0; i < kNfft; ++i) buf[(size_t)i] = p[off + (size_t)i] * win[(size_t)i];
            fft(buf);

            std::vector<float> power((size_t)half + 1);
            for (int k = 0; k <= half; ++k) power[(size_t)k] = std::norm(buf[(size_t)k]);

            for (int m = 0; m < kMels; ++m) {
                double e = 0.0;
                for (int k = 0; k <= half; ++k) e += (double)bank_[(size_t)m][(size_t)k] * power[(size_t)k];
                out[t][(size_t)m] = (float)std::log(std::max(1e-5, e));
            }
        }
        return out;
    }

private:
    void buildBank() {
        auto hz2mel = [](double f) {
            // slaney
            const double f_sp = 200.0 / 3.0;
            const double min_log_hz = 1000.0;
            const double min_log_mel = min_log_hz / f_sp;
            const double logstep = std::log(6.4) / 27.0;
            return f < min_log_hz ? f / f_sp : min_log_mel + std::log(f / min_log_hz) / logstep;
        };
        auto mel2hz = [](double m) {
            const double f_sp = 200.0 / 3.0;
            const double min_log_hz = 1000.0;
            const double min_log_mel = min_log_hz / f_sp;
            const double logstep = std::log(6.4) / 27.0;
            return m < min_log_mel ? m * f_sp : min_log_hz * std::exp(logstep * (m - min_log_mel));
        };

        const double lo = hz2mel(kFmin), hi = hz2mel(kFmax);
        std::vector<double> c((size_t)kMels + 2);
        for (int i = 0; i < kMels + 2; ++i)
            c[(size_t)i] = mel2hz(lo + (hi - lo) * i / (kMels + 1));

        const int half = kNfft / 2;
        bank_.assign((size_t)kMels, std::vector<float>((size_t)half + 1, 0.0f));
        for (int m = 0; m < kMels; ++m) {
            const double a = c[(size_t)m], b = c[(size_t)m + 1], d = c[(size_t)m + 2];
            for (int k = 0; k <= half; ++k) {
                const double f = (double)k * kSR / kNfft;
                double w = 0.0;
                if (f >= a && f <= b && b > a) w = (f - a) / (b - a);
                else if (f > b && f <= d && d > b) w = (d - f) / (d - b);
                bank_[(size_t)m][(size_t)k] = (float)w;
            }
            // Slaney 面积归一化（librosa 默认 norm='slaney'）
            const double enorm = 2.0 / (c[(size_t)m + 2] - c[(size_t)m]);
            for (int k = 0; k <= half; ++k) bank_[(size_t)m][(size_t)k] *= (float)enorm;
        }
    }

    static void fft(std::vector<std::complex<float>>& a) {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i) {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap(a[i], a[j]);
        }
        for (size_t len = 2; len <= n; len <<= 1) {
            const double ang = -2 * M_PI / (double)len;
            const std::complex<float> w((float)std::cos(ang), (float)std::sin(ang));
            for (size_t i = 0; i < n; i += len) {
                std::complex<float> wk(1);
                for (size_t j = 0; j < len / 2; ++j) {
                    const auto u = a[i + j];
                    const auto v = a[i + j + len / 2] * wk;
                    a[i + j] = u + v;
                    a[i + j + len / 2] = u - v;
                    wk *= w;
                }
            }
        }
    }

    std::vector<std::vector<float>> bank_;
};

}  // namespace vx
