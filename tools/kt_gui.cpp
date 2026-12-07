// kt_gui - GUI 布局检查 / 离屏渲染验证
//   用法: kt_gui --layout <ui.json> [--check] [--ppm out.ppm]
#include "compat.h"
#include "gui_layout.h"
#include "gui_gl.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
int main(int argc, char** argv) {
    std::string layoutPath = "resources/ui.json", ppmPath;
    bool checkOnly = false;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--layout") && i + 1 < argc) layoutPath = argv[++i];
        else if (!std::strcmp(argv[i], "--ppm") && i + 1 < argc) ppmPath = argv[++i];
        else if (!std::strcmp(argv[i], "--check")) checkOnly = true;
    }
    vx::GuiLayout g;
    if (!vx::loadGuiLayout(layoutPath, g)) {
        // 写死文案
        std::printf("%s\n%s\n配置: %s\n原因: %s\n",
                    vx::kGuiConfigErrorZh, vx::kGuiConfigErrorEn,
                    layoutPath.c_str(), g.error.c_str());
        return 1;
    }
    std::printf("布局 OK: %zu 个控件  %0.fx%0.f\n", g.widgets.size(), g.width, g.height);
    for (const auto& w : g.widgets)
        std::printf("  %-16s %-7s [%4.0f,%4.0f %4.0fx%-4.0f] %s\n",
                    w.id.c_str(), w.type.c_str(), w.x, w.y, w.w, w.h,
                    w.text.empty() ? "" : w.text.c_str());
    if (checkOnly || ppmPath.empty()) return 0;

    // 优先走 OpenGL；不可用则退软件栅格化
    {
        vx::GlRenderer gl;
        const int gw = (int)g.width / 4, gh = (int)g.height / 4;
        if (gl.init(gw, gh) && gl.draw(g)) {
            // 画文字
            vx::TextRenderer tr;
            if (tr.init(nullptr, 14)) {
                for (const auto& wd : g.widgets) {
                    if (wd.text.empty()) continue;
                    std::vector<unsigned char> bmp; int bw = 0, bh = 0;
                    if (!tr.rasterize(wd.text, bmp, bw, bh)) continue;
                    gl.drawBitmap(bmp, bw, bh,
                                  (int)(wd.x / 4) + 4, (int)(wd.y / 4) + 2,
                                  0.85f, 0.89f, 0.96f);
                }
            }
            std::vector<unsigned char> rgb;
            if (gl.readback(rgb)) {
                FILE* gf = std::fopen(ppmPath.c_str(), "wb");
                if (gf) {
                    std::fprintf(gf, "P6\n%d %d\n255\n", gw, gh);
                    std::fwrite(rgb.data(), 1, rgb.size(), gf);
                    std::fclose(gf);
                    std::printf("GL 渲染 -> %s (%dx%d)\n", ppmPath.c_str(), gw, gh);
                    return 0;
                }
            }
        }
        std::printf("GL 不可用，回退软件栅格化\n");
    }

    // 离屏栅格化（不依赖 GL，用于布局验证）
    const int W = (int)g.width / 4, H = (int)g.height / 4;
    std::vector<unsigned char> img((size_t)W * H * 3, 24);
    for (const auto& w : g.widgets) {
        const int x0 = (int)(w.x / 4), y0 = (int)(w.y / 4);
        const int x1 = (int)((w.x + w.w) / 4), y1 = (int)((w.y + w.h) / 4);
        for (int y = y0; y < y1 && y < H; ++y)
            for (int x = x0; x < x1 && x < W; ++x) {
                if (x < 0 || y < 0) continue;
                unsigned char* p = &img[((size_t)y * W + x) * 3];
                p[0] = (unsigned char)(w.color[0] * 255);
                p[1] = (unsigned char)(w.color[1] * 255);
                p[2] = (unsigned char)(w.color[2] * 255);
            }
    }
    FILE* f = std::fopen(ppmPath.c_str(), "wb");
    if (!f) { std::fprintf(stderr, "写 PPM 失败\n"); return 1; }
    std::fprintf(f, "P6\n%d %d\n255\n", W, H);
    std::fwrite(img.data(), 1, img.size(), f);
    std::fclose(f);
    std::printf("预览 -> %s (%dx%d)\n", ppmPath.c_str(), W, H);
    return 0;
}
