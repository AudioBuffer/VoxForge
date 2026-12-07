// kt_lang - 语言包检查/导入工具
//   用法: kt_lang <pack.vsfg> ...   列出包信息
#include "vsfg.h"
#include <cstdio>
int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "用法: kt_lang <pack.vsfg>...\n"); return 2; }
    int bad = 0;
    for (int i = 1; i < argc; ++i) {
        vx::LangPack p;
        if (!vx::loadVsfg(argv[i], p)) { std::printf("%s  读取失败\n", argv[i]); ++bad; continue; }
        std::printf("%s  id=%s  name=%s  v=%s  词条=%zu  图片=%zu\n",
                    argv[i], p.id.c_str(), p.name.c_str(), p.version.c_str(),
                    p.strings.size(), p.images.size());
        for (const auto& kv : p.strings)
            std::printf("   %s = %s\n", kv.first.c_str(), kv.second.c_str());
    }
    return bad ? 1 : 0;
}
