// kt_ui - LVGL 界面原型（Flex/Grid 布局，不写坐标）
//   用法: kt_ui <out.ppm>
#include "lvgl.h"
#include <cstdio>
#include <vector>

static std::vector<uint32_t> fb;
static int W = 1080, H = 600;

static void flush_cb(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
    const int w = a->x2 - a->x1 + 1;
    for (int y = a->y1; y <= a->y2; ++y) {
        const uint32_t* src = (const uint32_t*)(px + (y - a->y1) * w * 4);
        for (int x = a->x1; x <= a->x2; ++x)
            if (x >= 0 && x < W && y >= 0 && y < H)
                fb[(size_t)y * W + x] = src[x - a->x1];
    }
    lv_display_flush_ready(d);
}

int main(int argc, char** argv) {
    const char* out = (argc > 1) ? argv[1] : "/tmp/ui.ppm";
    lv_init();
    fb.assign((size_t)W * H, 0xFF000000u);

    lv_display_t* disp = lv_display_create(W, H);
    static uint32_t buf[(1080 * 120)];
    lv_display_set_buffers(disp, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flush_cb);

    /* 深色底 */
    /* 全局字体 */
    lv_obj_t* scr = lv_screen_active();
#if LV_USE_FREETYPE
    lv_freetype_init(0);
    lv_font_t* cjk = lv_freetype_font_create("resources/fonts/Noto-SC.otf",
        LV_FREETYPE_FONT_RENDER_MODE_BITMAP, 18, LV_FREETYPE_FONT_STYLE_NORMAL);
    if (cjk) lv_obj_set_style_text_font(scr, cjk, 0);
    else lv_obj_set_style_text_font(scr, &lv_font_simsun_16_cjk, 0);
#else
    lv_obj_set_style_text_font(scr, &lv_font_simsun_16_cjk, 0);
#endif
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0D1017), 0);
    lv_obj_set_style_pad_all(scr, 16, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(scr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_gap(scr, 12, 0);

    /* 左栏：轨道列表（纵向 flex） */
    lv_obj_t* left = lv_obj_create(scr);
    lv_obj_set_width(left, 300);
    lv_obj_set_height(left, lv_pct(100));
    lv_obj_set_flex_flow(left, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_bg_color(left, lv_color_hex(0x151A24), 0);
    lv_obj_set_style_border_width(left, 0, 0);
    lv_obj_set_style_radius(left, 0, 0);
    lv_obj_set_style_pad_gap(left, 10, 0);

    lv_obj_t* t = lv_label_create(left);
    lv_label_set_text(t, "轨道");
    lv_obj_set_style_text_color(t, lv_color_hex(0x7887A8), 0);

    const char* names[] = {"主唱", "和声", "伴唱", "效果"};
    for (int i = 0; i < 4; ++i) {
        lv_obj_t* row = lv_obj_create(left);
        lv_obj_set_width(row, lv_pct(100));
        lv_obj_set_height(row, 52);
        lv_obj_set_style_bg_color(row, lv_color_hex(i == 0 ? 0x1A212F : 0x151A24), 0);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, lv_color_hex(0x28304A), 0);
        lv_obj_set_style_radius(row, 0, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_gap(row, 8, 0);

        lv_obj_t* dot = lv_obj_create(row);
        lv_obj_set_size(dot, i == 0 ? 3 : 0, 32);
        lv_obj_set_style_bg_color(dot, lv_color_hex(0x22D3EE), 0);
        lv_obj_set_style_radius(dot, 0, 0);
        lv_obj_set_style_border_width(dot, 0, 0);

        lv_obj_t* lb = lv_label_create(row);
        lv_label_set_text(lb, names[i]);
        lv_obj_set_style_text_color(lb, lv_color_hex(0xDBE4F5), 0);
    }

    /* 右区：Flex 列 */
    lv_obj_t* right = lv_obj_create(scr);
    lv_obj_set_flex_grow(right, 1);
    lv_obj_set_height(right, lv_pct(100));
    lv_obj_set_flex_flow(right, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_bg_color(right, lv_color_hex(0x0D1017), 0);
    lv_obj_set_style_border_width(right, 0, 0);
    lv_obj_set_style_radius(right, 0, 0);
    lv_obj_set_style_pad_gap(right, 8, 0);

    /* 工具条 */
    lv_obj_t* tb = lv_obj_create(right);
    lv_obj_set_width(tb, lv_pct(100));
    lv_obj_set_height(tb, 44);
    lv_obj_set_style_bg_color(tb, lv_color_hex(0x151A24), 0);
    lv_obj_set_style_radius(tb, 0, 0);
    lv_obj_set_style_border_width(tb, 0, 0);
    lv_obj_set_flex_flow(tb, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(tb, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(tb, 6, 0);

    const char* tbTxt[] = {"撤销", "重做", "删除", "添加", "应用", "重置"};
    for (int i = 0; i < 6; ++i) {
        lv_obj_t* b = lv_button_create(tb);
        lv_obj_set_size(b, 72, 32);
        lv_obj_set_style_radius(b, 0, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x1A212F), 0);
        lv_obj_set_style_border_width(b, 1, 0);
        lv_obj_set_style_border_color(b, lv_color_hex(0x28304A), 0);
        lv_obj_t* l = lv_label_create(b);
        lv_label_set_text(l, tbTxt[i]);
        lv_obj_center(l);
        lv_obj_set_style_text_color(l, lv_color_hex(0xDBE4F5), 0);
    }

    /* 歌词条 */
    lv_obj_t* ly = lv_obj_create(right);
    lv_obj_set_width(ly, lv_pct(100));
    lv_obj_set_height(ly, 40);
    lv_obj_set_style_bg_color(ly, lv_color_hex(0x1A212F), 0);
    lv_obj_set_style_radius(ly, 0, 0);
    lv_obj_set_style_border_width(ly, 0, 0);
    lv_obj_set_flex_flow(ly, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_gap(ly, 4, 0);

    const char* lyric[] = {"一", "闪", "一", "闪", "亮", "晶", "晶"};
    for (int i = 0; i < 7; ++i) {
        lv_obj_t* c = lv_obj_create(ly);
        lv_obj_set_size(c, 52, 28);
        lv_obj_set_style_bg_color(c, lv_color_hex(0x151A24), 0);
        lv_obj_set_style_radius(c, 0, 0);
        lv_obj_set_style_border_width(c, 1, 0);
        lv_obj_set_style_border_color(c, lv_color_hex(0x28304A), 0);
        lv_obj_t* l = lv_label_create(c);
        lv_label_set_text(l, lyric[i]);
        lv_obj_center(l);
        lv_obj_set_style_text_color(l, lv_color_hex(0xDBE4F5), 0);
    }

    /* 卷帘区（占满剩余） */
    lv_obj_t* roll = lv_obj_create(right);
    lv_obj_set_width(roll, lv_pct(100));
    lv_obj_set_flex_grow(roll, 1);
    lv_obj_set_style_bg_color(roll, lv_color_hex(0x0A0E17), 0);
    lv_obj_set_style_radius(roll, 0, 0);
    lv_obj_set_style_border_width(roll, 1, 0);
    lv_obj_set_style_border_color(roll, lv_color_hex(0x28304A), 0);
    lv_obj_t* rl = lv_label_create(roll);
    lv_label_set_text(rl, "钢琴卷帘 · 照耀 朦胧 龘靐齉");
    lv_obj_set_style_text_color(rl, lv_color_hex(0x7887A8), 0);

    lv_timer_handler();

    FILE* f = fopen(out, "wb");
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const uint32_t p = fb[(size_t)y * W + x];
            unsigned char rgb[3] = {(unsigned char)(p >> 16), (unsigned char)(p >> 8), (unsigned char)p};
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
    printf("%s  %dx%d\n", out, W, H);
    return 0;
}
