// GUI 布局：JSON -> 控件列表 + 校验
//
// 布局文件 (ui.json) 结构：
// {
//   "version": 1,
//   "size": [1080, 2301],
//   "widgets": [
//     {"id": "panel_track", "type": "panel", "rect": [0,0,360,800], "color": [0.12,0.13,0.15]},
//     {"id": "btn_play",   "type": "button","rect": [20,20,120,60],  "text": "btn_play",
//      "color": [0.2,0.5,0.9], "action": "play"}
//   ]
// }
#pragma once
#include <string>
#include <vector>

#include "i18n.h"
#include "json.h"

namespace vx {

struct Widget {
    std::string id;
    std::string type;        // panel / button / label / slider / canvas
    float x = 0, y = 0, w = 0, h = 0;
    float color[4] = {0.13f, 0.14f, 0.16f, 1.0f};
    std::string textKey;     // i18n key
    std::string text;        // 解析后的文本
    std::string action;      // 点击动作
};

struct GuiLayout {
    int version = 1;
    float width = 1080, height = 2301;
    std::vector<Widget> widgets;
    bool valid = false;
    std::string error;       // 解析/校验失败原因
};

// 固定文案（写死，不走 i18n）
inline const char* kGuiConfigErrorZh = "GUI 客户端GUI配置文件错误";
inline const char* kGuiConfigErrorEn = "GUI client: layout config error";

inline bool loadGuiLayout(const std::string& path, GuiLayout& out) {
    out = GuiLayout{};
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) { out.error = "无法打开布局文件"; return false; }
    std::string text;
    char buf[8192];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
    std::fclose(f);

    Json root;
    std::string err;
    if (!Json::parse(text, root, err)) { out.error = "JSON 语法错误: " + err; return false; }
    if (root.type != Json::kObj) { out.error = "根节点必须是对象"; return false; }

    out.version = (int)root.num("version", 1);
    if (const Json* sz = root.get("size")) {
        if (sz->type != Json::kArr || sz->arr.size() < 2) { out.error = "size 必须是 [宽,高]"; return false; }
        out.width = (float)sz->arr[0].n;
        out.height = (float)sz->arr[1].n;
    }

    const Json* ws = root.get("widgets");
    if (!ws || ws->type != Json::kArr) { out.error = "缺少 widgets 数组"; return false; }

    for (size_t i = 0; i < ws->arr.size(); ++i) {
        const Json& item = ws->arr[i];
        if (item.type != Json::kObj) { out.error = "widgets 元素必须是对象"; return false; }
        Widget w;
        w.id = item.str("id");
        w.type = item.str("type", "panel");
        if (w.id.empty()) { out.error = "widget 缺少 id（第 " + std::to_string(i + 1) + " 个）"; return false; }
        const Json* r = item.get("rect");
        if (!r || r->type != Json::kArr || r->arr.size() < 4) {
            out.error = "控件 " + w.id + " 的 rect 必须是 [x,y,w,h]";
            return false;
        }
        w.x = (float)r->arr[0].n; w.y = (float)r->arr[1].n;
        w.w = (float)r->arr[2].n; w.h = (float)r->arr[3].n;
        if (w.w <= 0 || w.h <= 0) { out.error = "控件 " + w.id + " 的尺寸必须为正"; return false; }

        if (const Json* c = item.get("color")) {
            if (c->type == Json::kArr && c->arr.size() >= 3) {
                w.color[0] = (float)c->arr[0].n;
                w.color[1] = (float)c->arr[1].n;
                w.color[2] = (float)c->arr[2].n;
                if (c->arr.size() >= 4) w.color[3] = (float)c->arr[3].n;
            }
        }
        w.textKey = item.str("text");
        w.action = item.str("action");
        if (!w.textKey.empty()) {
            const LangPack& pk = builtinFor("zh");
            auto it = pk.strings.find(w.textKey);
            w.text = (it != pk.strings.end()) ? it->second : w.textKey;
        }
        out.widgets.push_back(std::move(w));
    }

    if (out.widgets.empty()) { out.error = "widgets 为空"; return false; }
    out.valid = true;
    return true;
}

}  // namespace vx
