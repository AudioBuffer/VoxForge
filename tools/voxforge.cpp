// voxforge —— VoxForgeSynth 终端工作台
//
// 0.1.0-beta：启动自检 → 工作台 → 格子编曲 → 渲染
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "selfcheck.h"
#include "term.h"
#include "version.h"
#include "vfs_format.h"
#include "wav.h"

#if !defined(_WIN32)
#include <termios.h>
#include <unistd.h>
#endif

namespace {

using vx::term::at;
using vx::term::fg;
using vx::term::reset;

struct RawMode {
    bool on = false;
#if !defined(_WIN32)
    termios old{};
#endif
    void enter() {
#if !defined(_WIN32)
        if (!vx::term::caps().ansi) return;
        tcgetattr(STDIN_FILENO, &old);
        termios t = old;
        t.c_lflag &= ~(ICANON | ECHO);
        t.c_cc[VMIN] = 1;
        t.c_cc[VTIME] = 0;
        tcsetattr(STDIN_FILENO, TCSANOW, &t);
        on = true;
#endif
    }
    void leave() {
#if !defined(_WIN32)
        if (!on) return;
        tcsetattr(STDIN_FILENO, TCSANOW, &old);
        on = false;
#endif
    }
};

enum class Key {
    None, Up, Down, Left, Right, Space, Enter, Esc, Tab, Backspace, Del, Char
};

struct Input {
    Key key = Key::None;
    char ch = 0;
};

Input readKey() {
    Input in;
    int c = std::getchar();
    if (c == EOF) { in.key = Key::Esc; return in; }   // 输入结束当作退出
    if (c == 27) {                       // ESC 序列
        int a = std::getchar();
        if (a == EOF) { in.key = Key::Esc; return in; }
        if (a != '[') { in.key = Key::Esc; return in; }
        int b = std::getchar();
        switch (b) {
            case 'A': in.key = Key::Up; break;
            case 'B': in.key = Key::Down; break;
            case 'C': in.key = Key::Right; break;
            case 'D': in.key = Key::Left; break;
            case '3': { int d = std::getchar(); (void)d; in.key = Key::Del; break; }
            default: in.key = Key::None; break;
        }
        return in;
    }
    switch (c) {
        case ' ': in.key = Key::Space; return in;
        case '\n': case '\r': in.key = Key::Enter; return in;
        case '\t': in.key = Key::Tab; return in;
        case 127: case 8: in.key = Key::Backspace; return in;
        default: in.key = Key::Char; in.ch = (char)c; return in;
    }
}

// ---------------- 应用状态 ----------------
struct App {
    vx::SelfCheck check;
    vx::VfsProject proj;
    int track = 0;
    int octave = 4;         // C4 起
    int stepMs = 125;
    int col = 0, row = 4;   // row: 0..11 within octave
    int colOff = 0, rowOff = 0;
    bool dirty = false;
    std::string status;
    std::string lang = "zh";
    float human = 0.0f;
    float drive = 0.0f;
};

constexpr int kRows = 12;
const char* kNoteNames[12] = {"C", "C#", "D", "D#", "E", "F",
                              "F#", "G", "G#", "A", "A#", "B"};

int noteMidi(const App& a) { return (a.octave + 1) * 12 + (11 - a.row); }

int findNote(const App& a, int col) {
    const int startMs = col * a.stepMs;
    for (size_t i = 0; i < a.proj.tracks[(size_t)a.track].notes.size(); ++i) {
        const auto& n = a.proj.tracks[(size_t)a.track].notes[i];
        if (std::abs((int)n.startMs - startMs) < a.stepMs / 2 &&
            std::abs(n.hz - 440.0 * std::pow(2.0, (noteMidi(a) - 69) / 12.0)) < 1.0)
            return (int)i;
    }
    return -1;
}

void drawHeader(const App& a) {
    vx::term::fg(96);
    at(0, 0);
    std::printf("%s %s", vx::kVoxName, vx::kVoxVersion);
    reset();
    vx::term::fg(90);
    std::printf("   轨道 %d/%zu  %s   八度 C%d   音符 %zu   上限 %d 轨",
                a.track + 1, a.proj.tracks.size(),
                a.proj.tracks.empty() ? "-" : a.proj.tracks[(size_t)a.track].name.c_str(),
                a.octave, a.proj.tracks.empty() ? 0 : a.proj.tracks[(size_t)a.track].notes.size(),
                a.check.maxTracks);
    if (!vx::term::caps().ansi) std::printf("\n");
    reset();
}

void drawStatus(const App& a, const char* hint) {
    const int y = vx::term::caps().rows - 2;
    at(0, y);
    vx::term::fg(90);
    std::printf("%s%s", vx::term::fit(a.status.empty() ? hint : a.status, vx::term::caps().cols),
                vx::term::caps().ansi ? "" : "\n");
    reset();
}

// ---------------- 编辑器 ----------------
void drawEditor(App& a) {
    vx::term::clear();
    drawHeader(a);
    const int cols = vx::term::caps().cols;
    const int rows = vx::term::caps().rows;
    const int gridLeft = 6;
    const int visibleCols = std::max(4, (cols - gridLeft) / 2);

    // 视口跟随光标
    if (a.col < a.colOff) a.colOff = a.col;
    if (a.col >= a.colOff + visibleCols) a.colOff = a.col - visibleCols + 1;
    if (a.row < a.rowOff) a.rowOff = a.row;
    if (a.row >= a.rowOff + kRows) a.rowOff = a.row - kRows + 1;

    for (int r = 0; r < kRows; ++r) {
        const int y = r + 2;
        if (y >= rows - 2) break;
        at(0, y);
        const int semi = 11 - r;
        const bool isC = (semi % 12) == 0;
        vx::term::fg(isC ? 96 : 90);
        if (isC) std::printf("%-2s%d ", kNoteNames[semi], a.octave);
        else std::printf("%-4s", kNoteNames[semi]);
        reset();
        for (int c = 0; c < visibleCols; ++c) {
            const int colIdx = a.colOff + c;
            const bool cur = (colIdx == a.col) && (r == a.row);
            const bool beat = (colIdx % 4) == 0;
            at(gridLeft + c * 2, y);
            if (cur) { vx::term::fg(46); std::printf("[]"); reset(); continue; }
            // 该格是否有音符
            const int startMs = colIdx * a.stepMs;
            bool has = false;
            char lyric = 0;
            for (const auto& n : a.proj.tracks[(size_t)a.track].notes) {
                if (std::abs((int)n.startMs - startMs) < a.stepMs / 2 &&
                    std::abs(n.hz - 440.0 * std::pow(2.0, ((a.octave + 1) * 12 + semi - 69) / 12.0)) < 1.0) {
                    has = true;
                    if (!n.lyric.empty()) lyric = n.lyric[0];
                    break;
                }
            }
            if (has) {
                vx::term::fg(45);
                if (lyric) std::printf("%c%c", lyric < 0 ? '#' : lyric, ' ');
                else std::printf("%s ", vx::term::blockChar());
                reset();
            } else {
                vx::term::fg(beat ? 34 : 30);
                std::printf("%s ", vx::term::dotChar());
                reset();
            }
        }
        if (!vx::term::caps().ansi) std::printf("\n");
    }
    drawStatus(a, "WASD 移动 · 空格 放置/编辑 · ↑↓ 八度 · Tab 切轨 · Esc 快捷键");
}

// 读取一行输入（临时恢复规范模式）
std::string promptLine(const std::string& label) {
    vx::term::caps().ansi ? vx::term::showCursor() : (void)0;
    const int y = vx::term::caps().rows - 1;
    at(0, y);
    vx::term::fg(96);
    std::printf("%s", label.c_str());
    reset();
    std::fflush(stdout);
#if !defined(_WIN32)
    // 简单行读取：不带行编辑
#endif
    std::string line;
    int c;
    while ((c = std::getchar()) != EOF) {
        if (c == '\n' || c == '\r') break;
        if (c == 127 || c == 8) { if (!line.empty()) line.pop_back(); continue; }
        if (c >= 32) line += (char)c;
        std::printf("%c", c);
        std::fflush(stdout);
    }
    vx::term::caps().ansi ? vx::term::hideCursor() : (void)0;
    return line;
}

void playPreview(App& a);
void doRender(App& a);

bool editor(App& a) {
    for (;;) {
        drawEditor(a);
        Input k = readKey();
        if (k.key == Key::Esc) return false;
        if (k.key == Key::Char) {
            switch (k.ch) {
                case 'w': case 'W': a.row = std::max(0, a.row - 1); a.status.clear(); break;
                case 's': case 'S': a.row = std::min(kRows - 1, a.row + 1); a.status.clear(); break;
                case 'a': case 'A': a.col = std::max(0, a.col - 1); a.status.clear(); break;
                case 'd': case 'D': a.col++; a.status.clear(); break;
                case '[': {
                    int idx = findNote(a, a.col);
                    if (idx >= 0) {
                        auto& n = a.proj.tracks[(size_t)a.track].notes[(size_t)idx];
                        n.durMs = std::max((float)a.stepMs, n.durMs - a.stepMs);
                        a.dirty = true;
                    }
                    break;
                }
                case ']': {
                    int idx = findNote(a, a.col);
                    if (idx >= 0) {
                        auto& n = a.proj.tracks[(size_t)a.track].notes[(size_t)idx];
                        n.durMs += a.stepMs;
                        a.dirty = true;
                    }
                    break;
                }
                case 'q': return false;
                default: break;
            }
        } else if (k.key == Key::Up) {
            a.octave = std::min(7, a.octave + 1);
        } else if (k.key == Key::Down) {
            a.octave = std::max(1, a.octave - 1);
        } else if (k.key == Key::Tab) {
            if (!a.proj.tracks.empty())
                a.track = (a.track + 1) % (int)a.proj.tracks.size();
        } else if (k.key == Key::Del) {
            int idx = findNote(a, a.col);
            if (idx >= 0) {
                a.proj.tracks[(size_t)a.track].notes.erase(
                    a.proj.tracks[(size_t)a.track].notes.begin() + idx);
                a.dirty = true;
                a.status = "已删除音符";
            }
        } else if (k.key == Key::Enter) {
            playPreview(a);
        } else if (k.key == Key::Space) {
            int idx = findNote(a, a.col);
            auto& notes = a.proj.tracks[(size_t)a.track].notes;
            if (idx < 0) {
                vx::VfsNote n;
                n.startMs = (float)(a.col * a.stepMs);
                n.durMs = (float)a.stepMs;
                n.hz = (float)(440.0 * std::pow(2.0, (noteMidi(a) - 69) / 12.0));
                notes.push_back(n);
                std::sort(notes.begin(), notes.end(),
                          [](const vx::VfsNote& x, const vx::VfsNote& y) { return x.startMs < y.startMs; });
                a.dirty = true;
                a.status = "已放置音符";
            } else {
                auto& n = notes[(size_t)idx];
                vx::term::caps().ansi ? (void)0 : (void)0;
                const std::string cur = n.lyric.empty() ? "" : n.lyric;
                const std::string in = promptLine("发音（中文/拼音/Jyutping/n/i）：");
                if (!in.empty()) {
                    n.lyric = in;
                    a.dirty = true;
                    a.status = "已设置发音：" + in;
                } else {
                    a.status = "未修改";
                }
            }
        }
    }
}

// ---------------- 渲染 ----------------
void playPreview(App& a) {
    auto r = vx::renderProject(a.proj, a.check.maxTracks);
    if (!r.ok) { a.status = r.error; return; }
    a.status = "预览：生成 " + std::to_string((int)(r.durationSec)) + " 秒音频";
}

void doRender(App& a) {
    vx::term::clear();
    at(0, 1);
    vx::term::fg(96);
    std::printf("正在渲染…");
    reset();
    std::fflush(stdout);

    auto r = vx::renderProject(a.proj, a.check.maxTracks);
    if (!r.ok) { a.status = r.error; return; }

    const std::string out = "voxforge.wav";
    FILE* f = std::fopen(out.c_str(), "wb");
    if (!f) { a.status = "无法写入 " + out; return; }
    const uint32_t n = (uint32_t)r.left.size();
    const uint32_t bytes = n * 4, riff = 36 + bytes, fmt = 16, br = r.sampleRate * 4;
    const uint16_t pcm = 1, ch = 2, al = 4, bits = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f);
    std::fwrite("WAVEfmt ", 1, 8, f); std::fwrite(&fmt, 4, 1, f);
    std::fwrite(&pcm, 2, 1, f); std::fwrite(&ch, 2, 1, f);
    uint32_t sr32 = (uint32_t)r.sampleRate;
    std::fwrite(&sr32, 4, 1, f); std::fwrite(&br, 4, 1, f);
    std::fwrite(&al, 2, 1, f); std::fwrite(&bits, 2, 1, f);
    std::fwrite("data", 1, 4, f); std::fwrite(&bytes, 4, 1, f);
    for (size_t i = 0; i < r.left.size(); ++i) {
        int16_t v[2] = {(int16_t)(r.left[i] * 32767), (int16_t)(r.right[i] * 32767)};
        std::fwrite(v, 2, 2, f);
    }
    std::fclose(f);
    a.status = "已生成 " + out + "（" + std::to_string((int)r.durationSec) + " 秒）";
}

// ---------------- 设置 / 关于 ----------------
void drawSettings(App& a, int sel) {
    vx::term::clear();
    drawHeader(a);
    const char* items[6] = {"语言", "采样率", "拟人化", "饱和驱动", "混音轨数上限", "自检缓存"};
    const std::string vals[6] = {
        a.lang,
        std::to_string(a.proj.sampleRate) + " Hz",
        std::to_string((int)(a.human * 100)) + "%",
        std::to_string((int)(a.drive * 100)) + "%",
        std::to_string(a.check.maxTracks) + " 轨",
        a.check.cached ? "有效" : "已刷新",
    };
    at(2, 3);
    vx::term::fg(96);
    std::printf("设置");
    reset();
    for (int i = 0; i < 6; ++i) {
        at(2, 4 + i);
        if (i == sel) { vx::term::fg(46); std::printf("> "); reset(); }
        else std::printf("  ");
        std::printf("%-14s %s", items[i], vals[i].c_str());
    }
    drawStatus(a, "↑↓ 选择   ←→ 调整   空格 确认   Esc 返回");
}

// 语言切换
const char* kLangs[5] = {"zh", "en", "ja", "ko", "th"};

bool settings(App& a) {
    int sel = 0;
    for (;;) {
        drawSettings(a, sel);
        Input k = readKey();
        if (k.key == Key::Esc) return false;
        if (k.key == Key::Up) sel = (sel + 5) % 6;
        else if (k.key == Key::Down) sel = (sel + 1) % 6;
        else if (k.key == Key::Left || k.key == Key::Right) {
            const int dir = (k.key == Key::Right) ? 1 : -1;
            switch (sel) {
                case 0: {
                    int idx = 0;
                    for (int i = 0; i < 5; ++i) if (a.lang == kLangs[i]) idx = i;
                    idx = (idx + dir + 5) % 5;
                    a.lang = kLangs[idx];
                    break;
                }
                case 1: a.proj.sampleRate = (a.proj.sampleRate == 44100) ? 48000 : 44100; break;
                case 2: a.human = std::max(0.0f, std::min(1.0f, a.human + dir * 0.1f)); break;
                case 3: a.drive = std::max(0.0f, std::min(1.0f, a.drive + dir * 0.1f)); break;
                case 4: break;   // 只读
                case 5: a.check.cached = false; break;
                default: break;
            }
        }
    }
}

void drawAbout(App& a) {
    vx::term::clear();
    drawHeader(a);
    const char* lines[] = {
        "引擎      10 级级联共振峰 + 次声门耦合",
        "音素      59 个（含粤语 ɵ y ɐ）",
        "语言包    内置 zh/en/ja/ko/th",
        "许可      前端 MIT · 后端 AGPL-3.0（进程隔离）",
        "字体      Noto Sans SC/JP、DejaVu Sans",
        "仓库      https://github.com/AudioBuffer/VoxForge",
    };
    at(2, 3);
    vx::term::fg(96);
    std::printf("%s", vx::kVoxName);
    reset();
    at(2, 4);
    std::printf("版本 %s   构建 %s   %s", vx::kVoxVersion, vx::kVoxBuildHash, vx::kVoxBuildDate);
    for (size_t i = 0; i < sizeof(lines) / sizeof(lines[0]); ++i) {
        at(2, 6 + (int)i);
        std::printf("%s", lines[i]);
    }
    drawStatus(a, "Esc 返回");
}

// ---------------- 主菜单 ----------------
void drawSplash(const vx::SelfCheck& sc, int step, const char* what) {
    vx::term::clear();
    const int c = vx::term::caps().cols;
    const int left = std::max(0, (c - 30) / 2);
    int y = 1;
    vx::term::fg(96);
    at(left, y); std::printf(" __     __"); reset();
    at(left, y + 1); std::printf(" \\ \\   / /");
    vx::term::fg(96);
    std::printf("   V O X F O R G E");
    reset();
    at(left, y + 2); std::printf("  \\ \\ / /");
    at(left, y + 3); std::printf("   \\ V /    S Y N T H   1 0 1");
    at(left, y + 4); std::printf("    \\_/");
    if (!vx::term::caps().ansi) std::printf("\n");
    at(left, y + 6);
    vx::term::fg(90);
    std::printf("%s %s", vx::kVoxName, vx::kVoxVersion);
    reset();
    at(0, y + 8);
    std::printf("正在初始化…（首次约需 5–10 分钟，之后秒开）\n");
    at(0, y + 10);
    static const char* kStepNames[4] = {
        "检查运行环境", "硬件性能评估", "合成引擎基准", "长音频压力评估"};
    for (int i = 1; i <= 4; ++i) {
        at(2, y + 9 + i);
        const char* mark = (i < step) ? "完成" : (i == step ? "进行中" : "");
        std::printf("  %s %-18s %s", i < step ? "[x]" : (i == step ? "[>]" : "[ ]"),
                    kStepNames[i - 1], mark);
    }
    (void)what;
    std::fflush(stdout);
}

}  // namespace

int main(int argc, char** argv) {
    // 命令行子命令：转换 / 版本
    if (argc >= 2) {
        const std::string cmd = argv[1];
        if (cmd == "vfs2vfsl" || cmd == "vfsl2vfs" || cmd == "convert") {
            std::string exe;
            char buf[4096];
            const ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
            if (n > 0) { buf[n] = 0; exe = buf; }
            const size_t slash = exe.find_last_of('/');
            const std::string dir = slash == std::string::npos ? "." : exe.substr(0, slash);
            std::string tool;
            for (const std::string cand : {dir + "/bin/vfscvt", dir + "/../bin/vfscvt",
                                           std::string("/root/workspace/VoxSynth/bin/vfscvt"),
                                           std::string("/usr/local/bin/vfscvt")}) {
                if (access(cand.c_str(), X_OK) == 0) { tool = cand; break; }
            }
            if (tool.empty()) {
                std::fprintf(stderr, "找不到 vfscvt（请把 bin/vfscvt 放到 PATH）\n");
                return 1;
            }
            std::string line = tool;
            if (cmd == "convert") {
                if (argc < 4) { std::fprintf(stderr, "用法: voxforge convert <in> <out.*> [-c|-v]\n"); return 2; }
                const std::string in = argv[2];
                line += " " + std::string(in.size() > 5 && in.substr(in.size() - 5) == ".vfsl" ? "vfsl2vfs " : "vfs2vfsl ");
                for (int i = 2; i < argc; ++i) line += " '" + std::string(argv[i]) + "'";
            } else {
                line += " " + cmd;
                for (int i = 2; i < argc; ++i) line += " '" + std::string(argv[i]) + "'";
            }
            return std::system(line.c_str()) == 0 ? 0 : 1;
        }
        if (cmd == "vc") {
            // voxforge vc <in> <out> [male|female|child|neutral] [秒数]
            if (argc < 4) {
                std::fprintf(stderr,
                             "用法: voxforge vc <in.wav> <out.wav> [voice] [seconds]\n"
                             "      voice: male/female/child/neutral（默认 male）\n"
                             "      速度约 2.2 倍实时，纯人声效果最好\n");
                return 2;
            }
            std::string exe; char buf[4096];
            const ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
            if (n > 0) { buf[n] = 0; exe = buf; }
            const size_t slash = exe.find_last_of('/');
            const std::string dir = slash == std::string::npos ? "." : exe.substr(0, slash);
            std::string tool;
            for (const std::string cand : {dir + "/vc_full.py", dir + "/tools/vc_full.py",
                                           std::string("/root/workspace/VoxSynth/tools/vc_full.py")}) {
                if (access(cand.c_str(), R_OK) == 0) { tool = cand; break; }
            }
            if (tool.empty()) { std::fprintf(stderr, "找不到 vc_full.py\n"); return 1; }
            std::string line = "python3 '" + tool + "'";
            for (int i = 2; i < argc; ++i) line += " '" + std::string(argv[i]) + "'";
            return std::system(line.c_str()) == 0 ? 0 : 1;
        }
        if (cmd == "version" || cmd == "--version") {
            std::printf("%s %s (%s, %s)\n", vx::kVoxName, vx::kVoxVersion,
                        vx::kVoxBuildHash, vx::kVoxBuildDate);
            return 0;
        }
    }
    vx::term::init();
    vx::term::hideCursor();

    vx::SelfCheck sc;
    if (!vx::loadCache(sc)) {
        drawSplash(sc, 0, "");
        sc = vx::runSelfCheck([&](int step, const char* what) {
            drawSplash(sc, step, what);
        });
        at(2, 16);
        vx::term::fg(92);
        std::printf("%d 轨混音已启用 · 按任意键继续", sc.maxTracks);
        reset();
        std::fflush(stdout);
        readKey();
    }

    App a;
    a.check = sc;
    a.proj.name = "未命名";
    a.proj.sampleRate = 44100;
    a.lang = "zh";
    {
        vx::VfsTrack t;
        t.name = "主唱";
        t.voice.voice = "child";
        t.voice.f0Scale = 1.0f;
        t.voice.formantScale = 1.24f;
        t.voice.bwsScale = 1.28f;
        t.voice.tiltDb = 7.0f;
        t.voice.breath = 0.10f;
        a.proj.tracks.push_back(t);
    }

    for (;;) {
        drawEditor(a);
        Input k = readKey();
        if (k.key == Key::Esc) break;
        if (k.key == Key::Char) {
            if (k.ch == 'q' || k.ch == 'Q') break;
            if (k.ch == 'h') { drawAbout(a); readKey(); continue; }
            if (k.ch == 's' || k.ch == 'S') { settings(a); continue; }
            if (k.ch == 'r' || k.ch == 'R') { doRender(a); readKey(); continue; }
            continue;
        }
        editor(a);
    }

    vx::term::showCursor();
    vx::term::clear();
    std::printf("%s 已退出。\n", vx::kVoxName);
    return 0;
}
