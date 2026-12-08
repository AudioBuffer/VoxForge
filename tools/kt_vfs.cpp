// kt_vfs - 工程格式转换 / 检查
//   kt_vfs info <file.vfs|file.vfsl>
//   kt_vfs to-vfsl <in.vfs> <out.vfsl>
//   kt_vfs to-vfs  <in.vfsl> <out.vfs>
#include "vfs_format.h"
#include <cstdio>
#include <cstring>
int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "用法: kt_vfs info|to-vfsl|to-vfs <in> [out]\n");
        return 2;
    }
    const char* cmd = argv[1];
    vx::VfsProject p;
    const bool bin = [&] {
        std::string s = argv[2];
        return s.size() > 5 && s.substr(s.size() - 5) == ".vfsl";
    }();
    if (!(bin ? vx::loadVfsl(argv[2], p) : vx::loadVfsText(argv[2], p))) {
        std::fprintf(stderr, "读取失败\n");
        return 1;
    }
    if (!std::strcmp(cmd, "info")) {
        std::printf("工程 %s  声线 %s  %dHz  音符 %zu  控制点 %zu  时长 %.1fs\n",
                    p.name.c_str(), p.voice.c_str(), p.sampleRate,
                    p.notes.size(), p.f0.size(), p.durationMs() / 1000.0);
        for (size_t i = 0; i < p.notes.size() && i < 5; ++i)
            std::printf("  %-6s %7.1fms  %.0fms  %.1fHz\n",
                        p.notes[i].lyric.empty() ? "-" : p.notes[i].lyric.c_str(),
                        p.notes[i].startMs, p.notes[i].durMs, p.notes[i].hz);
        return 0;
    }
    if (argc < 4) { std::fprintf(stderr, "缺输出文件\n"); return 2; }
    const bool ok = !std::strcmp(cmd, "to-vfsl")
                        ? vx::saveVfsl(argv[3], p)
                        : vx::saveVfsText(argv[3], p);
    if (!ok) { std::fprintf(stderr, "写入失败\n"); return 1; }
    std::printf("%s -> %s\n", argv[2], argv[3]);
    return 0;
}
