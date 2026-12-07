// 16bit 单声道 WAV 写出（只依赖标准库）
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace vx {

inline bool writeWav16(const std::string& path, const std::vector<float>& pcm, int sr) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const uint32_t n = (uint32_t)pcm.size();
    const uint32_t dataSize = n * 2;
    auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto w16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); w32(36 + dataSize); std::fwrite("WAVE", 1, 4, f);
    std::fwrite("fmt ", 1, 4, f); w32(16); w16(1); w16(1);
    w32((uint32_t)sr); w32((uint32_t)sr * 2); w16(2); w16(16);
    std::fwrite("data", 1, 4, f); w32(dataSize);
    std::vector<int16_t> buf(n);
    for (uint32_t i = 0; i < n; ++i) {
        const float v = pcm[i] < -1.0f ? -1.0f : (pcm[i] > 1.0f ? 1.0f : pcm[i]);
        buf[i] = (int16_t)(v * 32767.0f);
    }
    std::fwrite(buf.data(), 2, n, f);
    std::fclose(f);
    return true;
}

}  // namespace vx

namespace vx {
// 读 16bit 单声道 WAV
inline bool readWav16(const std::string& path, std::vector<float>& out, int& sr) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    unsigned char h[44];
    if (std::fread(h, 1, 44, f) != 44) { std::fclose(f); return false; }
    sr = h[24] | (h[25] << 8) | (h[26] << 16) | (h[27] << 24);
    const int ch = h[22] | (h[23] << 8);
    std::vector<unsigned char> raw;
    unsigned char buf[8192];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) raw.insert(raw.end(), buf, buf + n);
    std::fclose(f);
    const size_t frames = raw.size() / (2 * (size_t)ch);
    out.assign(frames, 0.0f);
    for (size_t i = 0; i < frames; ++i) {
        float acc = 0.0f;
        for (int c = 0; c < ch; ++c) {
            int16_t s;
            std::memcpy(&s, &raw[(i * ch + c) * 2], 2);
            acc += s / 32768.0f;
        }
        out[i] = acc / ch;
    }
    return true;
}
}  // namespace vx
