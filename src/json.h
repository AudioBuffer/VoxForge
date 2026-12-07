// 极简 JSON 解析（只支持布局需要的子集）
#pragma once
#include <cctype>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace vx {

struct Json {
    enum Type { kNull, kBool, kNum, kStr, kArr, kObj } type = kNull;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Json> arr;
    std::map<std::string, Json> obj;

    const Json* get(const std::string& k) const {
        if (type != kObj) return nullptr;
        auto it = obj.find(k);
        return it == obj.end() ? nullptr : &it->second;
    }
    double num(const std::string& k, double def = 0) const {
        const Json* v = get(k);
        return (v && v->type == kNum) ? v->n : def;
    }
    std::string str(const std::string& k, const std::string& def = "") const {
        const Json* v = get(k);
        return (v && v->type == kStr) ? v->s : def;
    }
    bool boolean(const std::string& k, bool def = false) const {
        const Json* v = get(k);
        return (v && v->type == kBool) ? v->b : def;
    }

    static bool parse(const std::string& text, Json& out, std::string& err) {
        size_t i = 0;
        return parseValue(text, i, out, err) && (skipWs(text, i), true);
    }

private:
    static void skipWs(const std::string& t, size_t& i) {
        while (i < t.size() && (t[i] == ' ' || t[i] == '\t' || t[i] == '\n' || t[i] == '\r')) ++i;
    }
    static bool parseValue(const std::string& t, size_t& i, Json& j, std::string& err) {
        skipWs(t, i);
        if (i >= t.size()) { err = "意外结束"; return false; }
        const char c = t[i];
        if (c == '{') return parseObj(t, i, j, err);
        if (c == '[') return parseArr(t, i, j, err);
        if (c == '"') { j.type = Json::kStr; return parseStr(t, i, j.s, err); }
        if (c == 't' || c == 'f') {
            if (t.compare(i, 4, "true") == 0) { j.type = Json::kBool; j.b = true; i += 4; return true; }
            if (t.compare(i, 5, "false") == 0) { j.type = Json::kBool; j.b = false; i += 5; return true; }
            err = "非法字面量"; return false;
        }
        if (c == 'n') {
            if (t.compare(i, 4, "null") == 0) { j.type = Json::kNull; i += 4; return true; }
            err = "非法字面量"; return false;
        }
        return parseNum(t, i, j, err);
    }
    static bool parseNum(const std::string& t, size_t& i, Json& j, std::string& err) {
        const size_t st = i;
        while (i < t.size() && (std::isdigit((unsigned char)t[i]) || t[i] == '-' || t[i] == '+' ||
                                t[i] == '.' || t[i] == 'e' || t[i] == 'E')) ++i;
        if (st == i) { err = "非法数字"; return false; }
        j.type = Json::kNum;
        j.n = std::atof(t.substr(st, i - st).c_str());
        return true;
    }
    static bool parseStr(const std::string& t, size_t& i, std::string& out, std::string& err) {
        ++i;   // 跳过引号
        out.clear();
        while (i < t.size() && t[i] != '"') {
            if (t[i] == '\\' && i + 1 < t.size()) {
                ++i;
                switch (t[i]) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    default: out += t[i]; break;
                }
                ++i;
                continue;
            }
            out += t[i++];
        }
        if (i >= t.size()) { err = "字符串未闭合"; return false; }
        ++i;
        return true;
    }
    static bool parseArr(const std::string& t, size_t& i, Json& j, std::string& err) {
        ++i; j.type = Json::kArr;
        skipWs(t, i);
        if (i < t.size() && t[i] == ']') { ++i; return true; }
        while (i < t.size()) {
            Json v;
            if (!parseValue(t, i, v, err)) return false;
            j.arr.push_back(std::move(v));
            skipWs(t, i);
            if (i < t.size() && t[i] == ',') { ++i; continue; }
            if (i < t.size() && t[i] == ']') { ++i; return true; }
            err = "数组缺少逗号或右括号"; return false;
        }
        err = "数组未闭合"; return false;
    }
    static bool parseObj(const std::string& t, size_t& i, Json& j, std::string& err) {
        ++i; j.type = Json::kObj;
        skipWs(t, i);
        if (i < t.size() && t[i] == '}') { ++i; return true; }
        while (i < t.size()) {
            skipWs(t, i);
            if (i >= t.size() || t[i] != '"') { err = "对象键必须是字符串"; return false; }
            std::string key;
            if (!parseStr(t, i, key, err)) return false;
            skipWs(t, i);
            if (i >= t.size() || t[i] != ':') { err = "对象缺少冒号"; return false; }
            ++i;
            Json v;
            if (!parseValue(t, i, v, err)) return false;
            j.obj[key] = std::move(v);
            skipWs(t, i);
            if (i < t.size() && t[i] == ',') { ++i; continue; }
            if (i < t.size() && t[i] == '}') { ++i; return true; }
            err = "对象缺少逗号或右括号"; return false;
        }
        err = "对象未闭合"; return false;
    }
};

}  // namespace vx
