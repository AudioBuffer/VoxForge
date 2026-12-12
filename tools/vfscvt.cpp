// vfscvt —— 工程格式转换
//   vfscvt vfs2vfsl <in.vfs> <out.*> [-c|-v]
//   vfscvt vfsl2vfs <in.vfsl> <out.*> [-c|-v]
// out 以 ".*" 结尾时自动补全扩展名
#include <cstdio>
#include <cstring>
#include <string>

#include "term.h"
#include "vfs_format.h"

namespace {

std::string resolveOut(const std::string& out, const char* ext) {
    std::string s = out;
    const size_t star = s.find_last_of('*');
    if (star != std::string::npos) {
        std::string base = s.substr(0, star);
        if (!base.empty() && base.back() == '.') base.pop_back();
        return base + ext;
    }
    const size_t slash = s.find_last_of('/');
    const size_t dot = s.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
        return s + ext;
    return s;
}

void progress(int pct, bool show) {
    if (!show) return;
    const int w = 30;
    const int fill = pct * w / 100;
    std::printf("\r[");
    for (int i = 0; i < w; ++i) std::fputc(i < fill ? '#' : (i == fill ? '>' : ' '), stdout);
    std::printf("] %3d%%", pct);
    std::fflush(stdout);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr,
                     "用法:\n"
                     "  vfscvt vfs2vfsl <in.vfs>  <out.*> [-c|-v]\n"
                     "  vfscvt vfsl2vfs <in.vfsl> <out.*> [-c|-v]\n"
                     "  -c 隐藏进度   -v 显示进度（默认）\n");
        return 2;
    }
    const std::string cmd = argv[1];
    const bool toBin = (cmd == "vfs2vfsl");
    if (!toBin && cmd != "vfsl2vfs") {
        std::fprintf(stderr, "未知命令 %s\n", cmd.c_str());
        return 2;
    }
    bool show = true;
    for (int i = 4; i < argc; ++i) {
        if (!std::strcmp(argv[i], "-c")) show = false;
        if (!std::strcmp(argv[i], "-v")) show = true;
    }
    const std::string in = argv[2];
    const std::string out = resolveOut(argv[3], toBin ? ".vfsl" : ".vfs");

    vx::VfsProject p;
    const bool inBin = in.size() > 5 && in.substr(in.size() - 5) == ".vfsl";
    progress(10, show);
    const bool okRead = inBin ? vx::loadVfsl(in, p) : vx::loadVfsText(in, p);
    if (!okRead) {
        if (show) std::printf("\n");
        std::fprintf(stderr, "读取失败: %s\n", in.c_str());
        return 1;
    }
    progress(60, show);
    const bool okWrite = toBin ? vx::saveVfsl(out, p) : vx::saveVfsText(out, p);
    progress(100, show);
    if (show) std::printf("\n");
    if (!okWrite) {
        std::fprintf(stderr, "写入失败: %s\n", out.c_str());
        return 1;
    }
    std::printf("%s -> %s  (%zu 轨 / %zu 音符 / %.1fs)\n", in.c_str(), out.c_str(),
                p.tracks.size(), p.noteCount(), p.durationMs() / 1000.0);
    return 0;
}
