// 粤语（Jyutping）→ 音素序列
// 用法: cantonese::toPhones("gwong") -> {"k","u","ɔ","ŋ"}
#pragma once
#include <cctype>
#include <string>
#include <vector>

namespace vx {
namespace cantonese {

// 声母
inline std::vector<std::string> initial(const std::string& s, size_t& used) {
    static const struct { const char* jy; std::vector<const char*> ph; } kInit[] = {
        {"gw", {"k", "u"}}, {"kw", {"k\u02B0", "u"}},
        {"ng", {"\u014B"}}, {"b", {"p"}}, {"p", {"p\u02B0"}},
        {"d", {"t"}}, {"t", {"t\u02B0"}}, {"g", {"k"}}, {"k", {"k\u02B0"}},
        {"z", {"ts"}}, {"c", {"ts\u02B0"}}, {"s", {"s"}}, {"j", {"j"}},
        {"m", {"m"}}, {"n", {"n"}}, {"l", {"l"}}, {"w", {"w"}},
        {"h", {"h"}}, {"f", {"f"}},
    };
    for (const auto& e : kInit) {
        const std::string j = e.jy;
        if (s.size() >= j.size() && s.compare(0, j.size(), j) == 0) {
            used = j.size();
            return std::vector<std::string>(e.ph.begin(), e.ph.end());
        }
    }
    used = 0;
    return {};
}

// 韵母
inline std::vector<std::string> finalPhones(const std::string& f) {
    static const struct { const char* jy; std::vector<const char*> ph; } kFin[] = {
        {"aai", {"\u0251", "i"}}, {"aau", {"\u0251", "u"}},
        {"aam", {"\u0251", "m"}}, {"aan", {"\u0251", "n"}}, {"aang", {"\u0251", "\u014B"}},
        {"aap", {"\u0251", "p"}}, {"aat", {"\u0251", "t"}}, {"aak", {"\u0251", "k"}},
        {"aa",  {"\u0251"}},
        {"ai",  {"\u0250", "i"}}, {"au", {"\u0250", "u"}}, {"am", {"\u0250", "m"}},
        {"an",  {"\u0250", "n"}}, {"ang", {"\u0250", "\u014B"}},
        {"ap",  {"\u0250", "p"}}, {"at", {"\u0250", "t"}}, {"ak", {"\u0250", "k"}},
        {"ei",  {"e", "i"}}, {"eng", {"\u025B", "\u014B"}}, {"ek", {"\u025B", "k"}},
        {"e",   {"\u025B"}},
        {"iu",  {"i", "u"}}, {"im", {"i", "m"}}, {"in", {"i", "n"}},
        {"ing", {"\u026A", "\u014B"}}, {"ip", {"i", "p"}}, {"it", {"i", "t"}},
        {"ik",  {"\u026A", "k"}}, {"i", {"i"}},
        {"oi",  {"\u0254", "i"}}, {"ou", {"o", "u"}}, {"on", {"\u0254", "n"}},
        {"ong", {"\u0254", "\u014B"}}, {"ot", {"\u0254", "t"}}, {"ok", {"\u0254", "k"}},
        {"o",   {"\u0254"}},
        {"ui",  {"u", "i"}}, {"un", {"u", "n"}}, {"ung", {"\u028A", "\u014B"}},
        {"ut",  {"u", "t"}}, {"uk", {"\u028A", "k"}}, {"u", {"u"}},
        {"oeng", {"\u0275", "\u014B"}}, {"oet", {"\u0275", "t"}}, {"oek", {"\u0275", "k"}},
        {"oe",  {"\u0275"}}, {"eoi", {"\u0275", "i"}}, {"eon", {"\u0275", "n"}},
        {"eot", {"\u0275", "t"}}, {"eo", {"\u0275"}},
        {"yun", {"y", "n"}}, {"yut", {"y", "t"}}, {"yu", {"y"}},
        {"m",   {"m"}}, {"ng", {"\u014B"}},
    };
    for (const auto& e : kFin) {
        if (f == e.jy) return std::vector<std::string>(e.ph.begin(), e.ph.end());
    }
    return {};
}

// Jyutping 音节 → 音素序列；无法解析返回空
inline std::vector<std::string> toPhones(const std::string& syl) {
    std::string s;
    for (char c : syl) s += (char)std::tolower((unsigned char)c);
    if (s == "m") return {"m"};          // 唔
    if (s == "ng") return {"\u014B"};     // 五
    size_t used = 0;
    auto ini = initial(s, used);
    const std::string fin = s.substr(used);
    auto finPh = finalPhones(fin);
    if (finPh.empty()) return {};
    std::vector<std::string> out = ini;
    out.insert(out.end(), finPh.begin(), finPh.end());
    return out;
}

}  // namespace cantonese
}  // namespace vx
