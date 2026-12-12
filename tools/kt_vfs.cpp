// kt_vfs - 工程存档工具
//   info <f>                 查看工程
//   to-vfsl <in.vfs> <out>   文本 -> 二进制
//   to-vfs  <in.vfsl> <out>  二进制 -> 文本
#include "vfs_format.h"
#include <cstdio>
#include <cstring>
int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "kt_vfs info|to-vfsl|to-vfs <in> [out]\n"); return 2; }
    const char* cmd = argv[1];
    if (!std::strcmp(cmd, "export")) {
        if (argc < 5) { std::fprintf(stderr, "kt_vfs export debug|release <in> <out>\n"); return 2; }
        const std::string mode = argv[2];
        const std::string src = argv[3];
        const bool srcBin = src.size() > 5 && src.substr(src.size() - 5) == ".vfsl";
        vx::VfsProject pp;
        if (!(srcBin ? vx::loadVfsl(src, pp) : vx::loadVfsText(src, pp))) {
            std::fprintf(stderr, "读取失败: %s\n", src.c_str()); return 1;
        }
        const bool rel = (mode == "release" || mode == "r");
        const bool okk = rel ? vx::saveVfsl(argv[4], pp) : vx::saveVfsText(argv[4], pp);
        if (!okk) { std::fprintf(stderr, "写入失败\n"); return 1; }
        std::printf("%s -> %s (%s)\n", src.c_str(), argv[4],
                    rel ? "release 二进制" : "debug 文本");
        return 0;
    }
    const std::string in = argv[2];
    // 强加载：后缀不确定时按内容判断（magic 决定二进制/文本）
    bool bin = in.size() > 5 && in.substr(in.size() - 5) == ".vfsl";
    if (!bin) {
        FILE* probe = std::fopen(in.c_str(), "rb");
        if (probe) {
            char magic[4] = {0};
            if (std::fread(magic, 1, 4, probe) == 4 &&
                std::memcmp(magic, "VFSL", 4) == 0)
                bin = true;
            std::fclose(probe);
        }
    }
    vx::VfsProject p;
    if (!(bin ? vx::loadVfsl(in, p) : vx::loadVfsText(in, p))) {
        std::fprintf(stderr, "读取失败: %s\n", in.c_str());
        return 1;
    }
    if (!std::strcmp(cmd, "info")) {
        std::printf("工程「%s」  %g BPM  %s  %dHz  轨道 %zu  音符 %zu  时长 %.1fs\n",
                    p.name.c_str(), (double)p.tempo, p.timesig.c_str(), p.sampleRate,
                    p.tracks.size(), p.noteCount(), p.durationMs() / 1000.0);
        for (size_t i = 0; i < p.tracks.size(); ++i) {
            const auto& t = p.tracks[i];
            std::printf("  轨道%zu %-8s voice=%-6s f0=%.2f fmt=%.2f bw=%.2f tilt=%.1f "
                        "breath=%.2f hf=%.1f 音符%zu\n",
                        i, t.name.c_str(), t.voice.voice.c_str(), (double)t.voice.f0Scale,
                        (double)t.voice.formantScale, (double)t.voice.bwsScale,
                        (double)t.voice.tiltDb, (double)t.voice.breath,
                        (double)t.voice.hfBoostDb, t.notes.size());
        }
        return 0;
    }
    if (!std::strcmp(cmd, "dsl")) {
        // 把工程导出为可直接渲染的 DSL
        std::string out;
        for (size_t ti = 0; ti < p.tracks.size(); ++ti) {
            const auto& t = p.tracks[ti];
            out += "{\n[synthesizer_start]\n[歌词,歌词音素切分,发音时长,发音位置,特殊参数]\n";
            char line[512];
            for (const auto& n : t.notes) {
                std::snprintf(line, sizeof line, "[%s,-,%d,%d,NaN]\n",
                              n.lyric.empty() ? "-" : n.lyric.c_str(),
                              (int)(n.durMs + 0.5f), (int)(n.startMs + 0.5f));
                out += line;
            }
            out += "[synthesizer_end]\n}\n{\n[F0_start]\n";
            for (const auto& n : t.notes) {
                const int pos = (int)(n.startMs + 0.5f), dur = (int)(n.durMs + 0.5f);
                std::snprintf(line, sizeof line,
                              "[\"%d,%.3f\",\"%d,%.3f\",\"%.1f,%.3f\",NaN]\n",
                              pos, pos / 1000.0, dur, dur / 1000.0,
                              (double)n.hz, (double)n.hz / 1000.0);
                out += line;
            }
            out += "[F0_end]\n}\n";
        }
        if (argc > 3) {
            if (!vx::saveDslV1(argv[3], out)) { std::fprintf(stderr, "写入失败\n"); return 1; }
            std::printf("%s -> %s\n", in.c_str(), argv[3]);
        } else {
            std::fputs(out.c_str(), stdout);
        }
        return 0;
    }
    if (argc < 4) { std::fprintf(stderr, "缺输出文件\n"); return 2; }
    const bool ok = !std::strcmp(cmd, "to-vfsl") ? vx::saveVfsl(argv[3], p)
                                                 : vx::saveVfsText(argv[3], p);
    if (!ok) { std::fprintf(stderr, "写入失败\n"); return 1; }
    std::printf("%s -> %s\n", in.c_str(), argv[3]);
    return 0;
}
