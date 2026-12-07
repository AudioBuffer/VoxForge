// kt_ui - SV Studio 风格界面原型
#include "lvgl.h"
#include "pitch_curve.h"
#include <cstdio>
#include <string>
#include <vector>

static std::vector<uint32_t> fb;
static lv_font_t* F = nullptr;
static lv_font_t* FS = nullptr;
static int W = 1280, H = 720;

static void flush_cb(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
    const int w = a->x2 - a->x1 + 1;
    for (int y = a->y1; y <= a->y2; ++y) {
        const uint32_t* s = (const uint32_t*)(px + (y - a->y1) * w * 4);
        for (int x = a->x1; x <= a->x2; ++x)
            if (x >= 0 && x < W && y >= 0 && y < H) fb[(size_t)y * W + x] = s[x - a->x1];
    }
    lv_display_flush_ready(d);
}

static lv_obj_t* box(lv_obj_t* p, int w, int h, uint32_t bg, int border, uint32_t bc) {
    lv_obj_t* o = lv_obj_create(p);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0);
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_set_style_border_width(o, border, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(bc), 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static lv_obj_t* txt(lv_obj_t* p, const char* s, uint32_t c, const lv_font_t* f) {
    lv_obj_t* l = lv_label_create(p);
    lv_label_set_text(l, s);
    lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
    if (f) lv_obj_set_style_text_font(l, f, 0);
    return l;
}

static lv_obj_t* btn(lv_obj_t* p, const char* s, int w, int h) {
    lv_obj_t* b = lv_button_create(p);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, 0, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x232830), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(0x323844), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, s);
    lv_obj_center(l);
    lv_obj_set_style_text_color(l, lv_color_hex(0xC8D0DE), 0);
    if (FS) lv_obj_set_style_text_font(l, FS, 0);
    return b;
}

int main(int argc, char** argv) {
    const char* out = (argc > 1) ? argv[1] : "/tmp/ui.ppm";
    lv_init();
    fb.assign((size_t)W * H, 0xFF1B1E24u);

    lv_display_t* d = lv_display_create(W, H);
    static uint32_t buf[1280 * 100];
    lv_display_set_buffers(d, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush_cb);

#if LV_USE_FREETYPE
    lv_freetype_init(256 * 1024);
    F = lv_freetype_font_create("resources/fonts/Noto-SC.otf", LV_FREETYPE_FONT_RENDER_MODE_BITMAP, 14, LV_FREETYPE_FONT_STYLE_NORMAL);
    FS = lv_freetype_font_create("resources/fonts/Noto-SC.otf", LV_FREETYPE_FONT_RENDER_MODE_BITMAP, 12, LV_FREETYPE_FONT_STYLE_NORMAL);
#endif

    const uint32_t C_BG = 0x1B1E24, C_PANEL = 0x22262E, C_LINE = 0x2E343F,
                   C_TXT = 0xC8D0DE, C_DIM = 0x7A8394, C_ACC = 0x4E9CF5;

    lv_obj_t* scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(C_BG), 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);

    /* ===== 顶栏 ===== */
    lv_obj_t* top = box(scr, W, 36, C_PANEL, 0, C_LINE);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(top, 8, 0);
    lv_obj_set_style_pad_left(top, 10, 0);

    txt(top, "VoxForge Studio", C_TXT, F);
    for (const char* m : {"文件", "编辑", "视图", "轨道", "渲染", "帮助"}) txt(top, m, C_DIM, FS);

    lv_obj_t* spacer = box(top, 1, 1, C_PANEL, 0, C_LINE);
    lv_obj_set_flex_grow(spacer, 1);

    btn(top, "▶", 30, 26); btn(top, "■", 30, 26); btn(top, "●", 30, 26);
    txt(top, "00:00:00.000", C_ACC, F);
    txt(top, "120", C_TXT, FS);
    txt(top, "4/4", C_DIM, FS);
    btn(top, "保存", 48, 26);

    /* ===== 工具条 ===== */
    lv_obj_t* tb = box(scr, W, 32, 0x1F232A, 3, C_LINE);
    lv_obj_set_flex_flow(tb, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(tb, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(tb, 6, 0);
    lv_obj_set_style_pad_left(tb, 10, 0);
    for (const char* t : {"选择", "画笔", "橡皮", "剪刀", "音符", "歌词"}) {
        lv_obj_t* b = btn(tb, t, 56, 24);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x1F232A), 0);
    }
    txt(tb, "|", C_LINE, FS);
    for (const char* t : {"1/4", "1/8", "1/16", "吸附"}) txt(tb, t, C_DIM, FS);

    /* ===== 主体 ===== */
    lv_obj_t* body = box(scr, W, 600, C_BG, 0, C_LINE);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_gap(body, 1, 0);

    /* 左轨道栏 */
    lv_obj_t* left = box(body, 240, 600, C_PANEL, 0, C_LINE);
    lv_obj_set_flex_flow(left, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_gap(left, 1, 0);

    const char* tracks[] = {"主唱", "和声 L", "和声 R", "伴唱"};
    for (int i = 0; i < 4; ++i) {
        lv_obj_t* r = box(left, 240, 64, i == 0 ? 0x2A3140 : C_PANEL, 0, C_LINE);
        lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_gap(r, 6, 0);
        lv_obj_set_style_pad_left(r, 8, 0);

        lv_obj_t* bar = box(r, 3, 40, i == 0 ? C_ACC : 0x3A4150, 0, C_LINE);
        (void)bar;
        txt(r, tracks[i], C_TXT, F);
        lv_obj_t* sp = box(r, 1, 1, 0, 0, 0); lv_obj_set_flex_grow(sp, 1);
        txt(r, "M", C_DIM, FS); txt(r, "S", C_DIM, FS);
    }


    /* 中央卷帘 */
    lv_obj_t* mid = box(body, 800, 600, 0x191C22, 0, C_LINE);
    lv_obj_set_flex_flow(mid, LV_FLEX_FLOW_COLUMN);

    lv_obj_t* ruler = box(mid, 800, 22, 0x1F232A, 0, C_LINE);
    lv_obj_set_flex_flow(ruler, LV_FLEX_FLOW_ROW);
    for (int i = 0; i < 16; ++i) {
        lv_obj_t* c = box(ruler, 50, 22, 0x1F232A, 0, C_LINE);
        if (i % 4 == 0) txt(c, std::to_string(i / 4 + 1).c_str(), C_DIM, FS);
    }

    /* 网格区 */
    lv_obj_t* grid = box(mid, 800, 300, 0x14171C, 0, C_LINE);
    for (int i = 0; i < 16; ++i) {
        lv_obj_t* v = box(grid, 1, 300, i % 4 == 0 ? 0x3A4150 : 0x232830, 0, C_LINE);
        lv_obj_set_pos(v, i * 50, 0);
    }
    for (int i = 0; i < 12; ++i) {
        lv_obj_t* h = box(grid, 800, 1, 0x232830, 0, C_LINE);
        lv_obj_set_pos(h, 0, i * 25);
    }
    /* 音符块 */
    const int notes[][4] = {{50, 100, 100, 22}, {150, 75, 100, 22}, {250, 125, 50, 22},
                            {300, 50, 150, 22}, {450, 100, 100, 22}, {550, 75, 200, 22}};
    const char* noteLy[] = {"一", "闪", "一", "闪", "亮", "晶"};
    for (int k = 0; k < 6; ++k) {
        auto& n = notes[k];
        lv_obj_t* nt = box(grid, n[2], n[3], k == 3 ? 0x6EB4FF : 0x4E9CF5, 0, 0);
        lv_obj_set_pos(nt, n[0], n[1]);
        lv_obj_set_style_radius(nt, 2, 0);
        lv_obj_t* l = txt(nt, noteLy[k], 0x101319, FS);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 4, 0);
    }

    /* 音高线：与后端 autoPitchCurve 同步 */
    static lv_point_precise_t pts[82];
    {
        // 由音符块反推音符（时间/音高），与后端同源
        const int noteStart[6] = {50, 150, 250, 300, 450, 550};
        const int noteLen[6]   = {100, 100, 50, 150, 100, 200};
        const float hz[6]      = {392.0f, 392.0f, 440.0f, 349.2f, 392.0f, 329.6f};
        std::vector<vx::PitchNote> notes;
        for (int i = 0; i < 6; ++i) {
            vx::PitchNote n;
            n.startSec = noteStart[i] / 200.0;      // 200px = 1s
            n.durSec = noteLen[i] / 200.0;
            n.hz = hz[i];
            notes.push_back(n);
        }
        const double total = 800.0 / 200.0;
        std::vector<float> curve = vx::defaultPitchCurve(notes, total);   // 与后端同一个入口
        const int N = (int)curve.size();
        const int NPT = 82;
        const int step = std::max(1, N / NPT);
        int used = 0;
        for (int i = 0; i < N && used < NPT; i += step, ++used) {
            const float f = curve[(size_t)i];
            // 频率 -> 纵向位置（对数映射，C4~261.6 附近为中线）
            const float semis = 12.0f * std::log2(f / 261.63f);
            pts[used].x = total * 200.0f * (float)i / (float)(N - 1) + 10.0f;
            pts[used].y = 150.0f - semis * 12.0f;
        }
        lv_obj_t* line = lv_line_create(grid);
        lv_line_set_points_mutable(line, pts, (uint32_t)used);
        lv_obj_set_style_line_color(line, lv_color_hex(0xF2C14E), 0);
        lv_obj_set_style_line_width(line, 2, 0);
        lv_obj_set_pos(line, 0, 0);
    }
    if (0) {
    static lv_point_precise_t dummy[8];
    for (int i = 0; i < 8; ++i) { dummy[i].x = 0; dummy[i].y = 0; }
    lv_obj_t* line = lv_line_create(grid);
    lv_line_set_points_mutable(line, pts, 8);
    lv_obj_set_style_line_color(line, lv_color_hex(0xF2C14E), 0);
    lv_obj_set_style_line_width(line, 2, 0);
    (void)dummy;
    }

    /* 参数曲线区 */
    lv_obj_t* par = box(mid, 800, 278, 0x171A20, 0, C_LINE);
    txt(par, "音高 / 颤音", C_DIM, FS);
    for (int i = 0; i < 6; ++i) {
        lv_obj_t* h = box(par, 800, 1, 0x232830, 0, C_LINE);
        lv_obj_set_pos(h, 0, 20 + i * 40);
    }

    /* 右侧属性 */
    lv_obj_t* right = box(body, 238, 600, C_PANEL, 0, C_LINE);
    lv_obj_set_flex_flow(right, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(right, 10, 0);
    lv_obj_set_style_pad_gap(right, 8, 0);

    txt(right, "音符属性", C_TXT, F);
    const char* props[][2] = {{"歌词", "闪"}, {"音高", "G4"}, {"时长", "0.50s"},
                              {"颤音", "25 音分"}, {"力速", "100"}, {"音色", "清亮"}};
    for (auto& p : props) {
        lv_obj_t* row = box(right, 218, 28, 0x1B1E24, 0, C_LINE);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        txt(row, p[0], C_DIM, FS);
        txt(row, p[1], C_TXT, FS);
    }

    lv_timer_handler();

    FILE* f = fopen(out, "wb");
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const uint32_t p = fb[(size_t)y * W + x];
            unsigned char c[3] = {(unsigned char)(p >> 16), (unsigned char)(p >> 8), (unsigned char)p};
            fwrite(c, 1, 3, f);
        }
    fclose(f);
    printf("%s\n", out);
    return 0;
}
