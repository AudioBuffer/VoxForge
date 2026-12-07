// kt_lang - 语言包检查 / 完整性校验
//   用法: kt_lang <pack.vsfg>... [--strict]
//   缺失词条会被列出；--strict 下缺失即返回非零
#include "compat.h"
#include "i18n.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {
struct ZipW {
    std::vector<unsigned char> cd;   // central directory
    FILE* f;
    int n = 0;

    static void w16(std::vector<unsigned char>& v, uint16_t x) { v.push_back(x & 0xFF); v.push_back(x >> 8); }
    static void w32(std::vector<unsigned char>& v, uint32_t x) {
        for (int i = 0; i < 4; ++i) v.push_back((x >> (8 * i)) & 0xFF);
    }

    void add(const std::string& name, const std::string& data) {
        const long off = std::ftell(f);
        std::vector<unsigned char> h;
        h.push_back('P'); h.push_back('K'); h.push_back(3); h.push_back(4);
        w16(h, 20); w16(h, 0); w16(h, 0);      // store
        w16(h, 0); w16(h, 0);
        w32(h, (uint32_t)0);                     // crc 占位（stored 也能读）
        w32(h, (uint32_t)data.size()); w32(h, (uint32_t)data.size());
        w16(h, (uint16_t)name.size()); w16(h, 0);
        std::fwrite(h.data(), 1, h.size(), f);
        std::fwrite(name.data(), 1, name.size(), f);
        std::fwrite(data.data(), 1, data.size(), f);

        w32(cd, 0x02014b50); w16(cd, 20); w16(cd, 20); w16(cd, 0); w16(cd, 0);
        w16(cd, 0); w16(cd, 0); w32(cd, 0);
        w32(cd, (uint32_t)data.size()); w32(cd, (uint32_t)data.size());
        w16(cd, (uint16_t)name.size()); w16(cd, 0); w16(cd, 0);
        w16(cd, 0); w16(cd, 0); w32(cd, 0);
        w32(cd, (uint32_t)off);
        for (char c : name) cd.push_back((unsigned char)c);
        ++n;
    }

    void finish() {
        const long cdOff = std::ftell(f);
        std::fwrite(cd.data(), 1, cd.size(), f);
        const long end = std::ftell(f);
        std::vector<unsigned char> e;
        w32(e, 0x06054b50); w16(e, 0); w16(e, 0);
        w16(e, (uint16_t)n); w16(e, (uint16_t)n);
        w32(e, (uint32_t)cd.size()); w32(e, (uint32_t)cdOff);
        w16(e, 0);
        std::fwrite(e.data(), 1, e.size(), f);
        (void)end;
    }
};
}  // namespace
int main(int argc, char** argv) {
    bool strict = false;
    std::vector<std::string> files;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--strict") == 0) strict = true;
        else files.push_back(argv[i]);
    }
    // --export <id> <out.vsfg>：把内置表导出成完整语言包
    if (files.size() == 3 && files[0] == "--export") {
        const std::string id = files[1];
        const vx::LangPack t = vx::builtinFor(id);
        FILE* f = std::fopen(files[2].c_str(), "wb");
        if (!f) { std::fprintf(stderr, "写文件失败\n"); return 1; }
        ZipW z; z.f = f;
        z.add("manifest.ini", "id=" + id + "\nname=" + id + "\nversion=1\n");
        std::string txt;
        for (const auto& kv : t.strings) txt += kv.first + "=" + kv.second + "\n";
        z.add("lang/" + id + ".txt", txt);
        z.finish();
        std::fclose(f);
        std::printf("导出 %s（%zu 条）\n", files[2].c_str(), t.strings.size());
        return 0;
    }
    if (files.empty()) { std::fprintf(stderr, "用法: kt_lang <pack.vsfg>... [--strict] [--export id out]\n"); return 2; }
    int bad = 0;
    for (const auto& f : files) {
        vx::LangPack p;
        if (!vx::loadVsfg(f, p)) { std::printf("%s  读取失败\n", f.c_str()); ++bad; continue; }
        const auto miss = vx::missingKeys(p.strings);
        const int total = (int)vx::i18nKeys().size();
        std::printf("%s  id=%s  name=%s  覆盖 %d/%d  缺 %d\n",
                    f.c_str(), p.id.c_str(), p.name.c_str(),
                    total - (int)miss.size(), total, (int)miss.size());
        if (!miss.empty()) {
            std::printf("  缺失: ");
            for (size_t i = 0; i < miss.size(); ++i)
                std::printf("%s%s", i ? ", " : "", miss[i].c_str());
            std::printf("\n");
            if (strict) ++bad;
        }
    }
    return bad ? 1 : 0;
}
