// .vsfg 语言扩展包（ZIP 换壳）
//
// 包内结构：
//   manifest.ini         id=zh  name=简体中文  version=1
//   lang/<id>.txt        每行 key=value
//   images/*             可选资源（本文件不解析，仅登记）
//
// 只读接口，不依赖外部进程。
#pragma once
#include <cstdint>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#if defined(__has_include)
#  if __has_include(<zlib.h>)
#    include <zlib.h>
#    define VX_HAVE_ZLIB 1
#  endif
#endif
#ifndef VX_HAVE_ZLIB
#define VX_HAVE_ZLIB 0
#endif

namespace vx {

struct LangPack {
    std::string id;
    std::string name;
    std::string version;
    std::map<std::string, std::string> strings;   // key -> 本地化文本
    std::vector<std::string> images;              // 包内图片文件名

    std::string tr(const std::string& key, const std::string& fallback = "") const {
        auto it = strings.find(key);
        return it != strings.end() ? it->second : fallback;
    }
};

namespace vsfg_detail {

inline uint16_t rd16(const unsigned char* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline uint32_t rd32(const unsigned char* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

// 解压一个 ZIP 条目（支持 store / deflate）
inline bool extract(const unsigned char* data, size_t n, std::string& out) {
    if (n < 30) return false;
    const uint16_t method = rd16(data + 8);
    uint32_t csize = rd32(data + 18);
    const uint32_t usize = rd32(data + 22);
    const uint16_t nameLen = rd16(data + 26);
    const uint16_t extraLen = rd16(data + 28);
    const size_t off = 30 + nameLen + extraLen;
    if (off > n) return false;
    if (csize == 0 || csize == 0xFFFFFFFFu) csize = (uint32_t)(n - off);
    if (method == 0) {
        out.assign((const char*)data + off, std::min<size_t>(csize, n - off));
        return true;
    }
#if !VX_HAVE_ZLIB
    if (method == 8) return false;   // 无 zlib 时只支持 store
    return false;
#else
    if (method != 8) return false;
    out.assign(usize, '\0');
    z_stream zs{};
    if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) return false;
    zs.next_in = (Bytef*)(data + off);
    zs.avail_in = (uInt)std::min<size_t>(csize, n - off);
    zs.next_out = (Bytef*)out.data();
    zs.avail_out = (uInt)out.size();
    const int rc = inflate(&zs, Z_FINISH);
    inflateEnd(&zs);
    return rc == Z_STREAM_END || rc == Z_OK;
#endif
}

inline void parseKv(const std::string& text, std::map<std::string, std::string>& out) {
    size_t i = 0;
    while (i < text.size()) {
        size_t e = text.find('\n', i);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(i, e - i);
        i = e + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        out[line.substr(0, eq)] = line.substr(eq + 1);
    }
}

}  // namespace vsfg_detail

// 读取 .vsfg 包
inline bool loadVsfg(const std::string& path, LangPack& pack) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::vector<unsigned char> buf;
    unsigned char tmp[65536];
    size_t n;
    while ((n = std::fread(tmp, 1, sizeof tmp, f)) > 0) buf.insert(buf.end(), tmp, tmp + n);
    std::fclose(f);
    if (buf.size() < 22) return false;

    // 从尾向头找 End of Central Directory
    long eocd = -1;
    for (long i = (long)buf.size() - 22; i >= 0 && i > (long)buf.size() - 70000; --i) {
        if (vsfg_detail::rd32(&buf[(size_t)i]) == 0x06054b50) { eocd = i; break; }
    }
    if (eocd < 0) return false;

    const uint16_t count = vsfg_detail::rd16(&buf[(size_t)eocd + 10]);
    const uint32_t cdOff = vsfg_detail::rd32(&buf[(size_t)eocd + 16]);

    size_t p = cdOff;
    for (uint16_t k = 0; k < count && p + 46 <= buf.size(); ++k) {
        if (vsfg_detail::rd32(&buf[p]) != 0x02014b50) break;
        const uint16_t nameLen = vsfg_detail::rd16(&buf[p + 28]);
        const uint16_t extraLen = vsfg_detail::rd16(&buf[p + 30]);
        const uint16_t cmtLen = vsfg_detail::rd16(&buf[p + 32]);
        const uint32_t localOff = vsfg_detail::rd32(&buf[p + 42]);
        const std::string name((const char*)&buf[p + 46], nameLen);
        p += 46 + nameLen + extraLen + cmtLen;

        if (name.empty() || name.back() == '/') continue;
        if (localOff + 30 > buf.size()) continue;

        std::string content;
        if (!vsfg_detail::extract(&buf[localOff], buf.size() - localOff, content)) continue;

        if (name == "manifest.ini") {
            std::map<std::string, std::string> kv;
            vsfg_detail::parseKv(content, kv);
            pack.id = kv["id"];
            pack.name = kv["name"];
            pack.version = kv["version"];
        } else if (name.rfind("lang/", 0) == 0 && name.size() > 5 &&
                   name.substr(name.size() - 4) == ".txt") {
            vsfg_detail::parseKv(content, pack.strings);
        } else if (name.rfind("images/", 0) == 0) {
            pack.images.push_back(name);
        }
    }
    return !pack.id.empty() || !pack.strings.empty();
}

}  // namespace vx
