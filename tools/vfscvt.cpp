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

enum class Lang { zh, en };

Lang detectLang() {
    const char* v = std::getenv("LC_ALL");
    if (!v || !*v) v = std::getenv("LC_CTYPE");
    if (!v || !*v) v = std::getenv("LANG");
    if (!v || !*v) v = std::getenv("VOXFORGE_LANG");
    if (!v || !*v) return Lang::en;              // 没有语言设置就用英文
    return std::strncmp(v, "zh", 2) == 0 ? Lang::zh : Lang::en;
}

const char* T(Lang l, const char* zh, const char* en) { return l == Lang::zh ? zh : en; }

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
    const Lang L = detectLang();
    if (argc < 4) {
        std::fprintf(stderr,
                     "%s\n  vfscvt vfs2vfsl <in.vfs>  <out.*> [-c|-v]\n"
                     "  vfscvt vfsl2vfs <in.vfsl> <out.*> [-c|-v]\n  %s\n",
                     T(L, "用法:", "Usage:"),
                     T(L, "-c 隐藏进度   -v 显示进度（默认）",
                        "-c hide progress   -v show progress (default)"));
        return 2;
    }
    const std::string cmd = argv[1];
    const bool toBin = (cmd == "vfs2vfsl");
    if (!toBin && cmd != "vfsl2vfs") {
        std::fprintf(stderr, "%s %s\n", T(L, "未知命令", "Unknown command"), cmd.c_str());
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
    // 先静默校验，校验通过才出进度条
    if (!(inBin ? vx::loadVfsl(in, p) : vx::loadVfsText(in, p))) {
        std::fprintf(stderr, "%s: %s\n", T(L, "读取失败", "Read failed"), in.c_str());
        return 1;
    }
    if (p.tracks.empty()) {
        std::fprintf(stderr, "%s: %s\n", T(L, "工程为空", "Empty project"), in.c_str());
        return 1;
    }
    if (!show) {
        const bool ok = toBin ? vx::saveVfsl(out, p) : vx::saveVfsText(out, p);
        if (!ok) { std::fprintf(stderr, "%s: %s\n", T(L, "写入失败", "Write failed"), out.c_str()); return 1; }
    } else {
        progress(0, true);
        const bool ok = toBin ? vx::saveVfsl(out, p) : vx::saveVfsText(out, p);
        progress(100, true);
        std::printf("\n");
        if (!ok) { std::fprintf(stderr, "%s: %s\n", T(L, "写入失败", "Write failed"), out.c_str()); return 1; }
    }
    std::printf("%s -> %s  (%zu %s / %zu %s / %.1fs)\n", in.c_str(), out.c_str(),
                p.tracks.size(), T(L, "轨", "tracks"),
                p.noteCount(), T(L, "音符", "notes"), p.durationMs() / 1000.0);
    return 0;
}
