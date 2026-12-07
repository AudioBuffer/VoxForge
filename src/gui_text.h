// GUI 文字渲染（FreeType -> GL 纹理）
#pragma once
#include <cstdint>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#if defined(VX_HAVE_FREETYPE)
#include <ft2build.h>
#include FT_FREETYPE_H
#endif

namespace vx {

class TextRenderer {
public:
    ~TextRenderer() { release(); }

    bool init(const char* fontPath = nullptr, int px = 32) {
#if defined(VX_HAVE_FREETYPE)
        if (FT_Init_FreeType(&lib_)) return false;
        const char* candidates[] = {
            fontPath,
            "/system/fonts/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        };
        for (const char* p : candidates) {
            if (!p) continue;
            if (FT_New_Face(lib_, p, 0, &face_) == 0) break;
        }
        if (!face_) return false;
        FT_Set_Pixel_Sizes(face_, 0, (FT_UInt)px);
        px_ = px;
        return true;
#else
        (void)fontPath; (void)px;
        return false;
#endif
    }

    // 把一个 UTF-8 字符串栅格化为 8 位灰度位图
    bool rasterize(const std::string& utf8, std::vector<unsigned char>& bitmap,
                   int& w, int& h) {
#if defined(VX_HAVE_FREETYPE)
        std::vector<uint32_t> cps = decodeUtf8(utf8);
        if (cps.empty()) { w = h = 0; return false; }

        int penX = 0, maxTop = 0, minBottom = 0;
        std::vector<int> adv;
        for (uint32_t cp : cps) {
            if (FT_Load_Char(face_, cp, FT_LOAD_RENDER) != 0) { adv.push_back(px_ / 2); continue; }
            const FT_GlyphSlot g = face_->glyph;
            adv.push_back((int)g->advance.x >> 6);
            maxTop = std::max(maxTop, (int)g->bitmap_top);
            minBottom = std::max(minBottom, (int)g->bitmap.rows - (int)g->bitmap_top);
            (void)penX;
        }
        h = maxTop + minBottom;
        for (int a : adv) penX += a;
        w = penX;
        if (w <= 0 || h <= 0) return false;
        bitmap.assign((size_t)w * h, 0);

        int x = 0;
        for (size_t i = 0; i < cps.size(); ++i) {
            if (FT_Load_Char(face_, cps[i], FT_LOAD_RENDER) != 0) { x += adv[i]; continue; }
            const FT_GlyphSlot g = face_->glyph;
            const int ox = x + g->bitmap_left;
            const int oy = maxTop - g->bitmap_top;
            for (unsigned r = 0; r < g->bitmap.rows; ++r) {
                for (unsigned c = 0; c < g->bitmap.width; ++c) {
                    const int px = ox + (int)c, py = oy + (int)r;
                    if (px < 0 || py < 0 || px >= w || py >= h) continue;
                    const unsigned char v = g->bitmap.buffer[r * g->bitmap.pitch + c];
                    unsigned char& dst = bitmap[(size_t)py * w + px];
                    dst = (unsigned char)std::max((int)dst, (int)v);
                }
            }
            x += adv[i];
        }
        return true;
#else
        (void)utf8; (void)bitmap; (void)w; (void)h;
        return false;
#endif
    }

    int pixelSize() const { return px_; }

    void release() {
#if defined(VX_HAVE_FREETYPE)
        if (face_) { FT_Done_Face(face_); face_ = nullptr; }
        if (lib_) { FT_Done_FreeType(lib_); lib_ = nullptr; }
#endif
    }

private:
    static std::vector<uint32_t> decodeUtf8(const std::string& s) {
        std::vector<uint32_t> out;
        size_t i = 0;
        while (i < s.size()) {
            const unsigned char c = (unsigned char)s[i];
            uint32_t cp = c; int n = 0;
            if (c < 0x80) { n = 0; }
            else if ((c >> 5) == 0x6) { cp = c & 0x1F; n = 1; }
            else if ((c >> 4) == 0xE) { cp = c & 0x0F; n = 2; }
            else if ((c >> 3) == 0x1E) { cp = c & 0x07; n = 3; }
            ++i;
            for (int k = 0; k < n && i < s.size(); ++k, ++i)
                cp = (cp << 6) | ((unsigned char)s[i] & 0x3F);
            out.push_back(cp);
        }
        return out;
    }

#if defined(VX_HAVE_FREETYPE)
    FT_Library lib_ = nullptr;
    FT_Face face_ = nullptr;
#endif
    int px_ = 32;
};

}  // namespace vx
