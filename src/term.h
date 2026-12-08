// 终端兼容层：ANSI / UTF-8 / Windows 控制台 自适应
#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#if defined(_WIN32)
#include <windows.h>
#include <io.h>
#define VX_ISATTY(f) _isatty(f)
#else
#include <sys/ioctl.h>
#include <unistd.h>
#define VX_ISATTY(f) isatty(f)
#endif

namespace vx {
namespace term {

struct Caps {
    bool ansi = false;      // 支持转义序列（光标定位、清屏）
    bool utf8 = false;      // 输出编码
    bool box = false;       // 可用 ┃ ─ 等制表符
    bool color = false;
    int cols = 80, rows = 24;
};

inline Caps& caps() { static Caps c; return c; }

inline void detectSize() {
    Caps& c = caps();
    c.cols = 80; c.rows = 24;
#if defined(_WIN32)
    CONSOLE_SCREEN_BUFFER_INFO bi;
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &bi)) {
        c.cols = bi.srWindow.Right - bi.srWindow.Left + 1;
        c.rows = bi.srWindow.Bottom - bi.srWindow.Top + 1;
    }
#else
    struct winsize ws{};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) {
        c.cols = ws.ws_col;
        c.rows = ws.ws_row;
    }
#endif
    if (const char* e = std::getenv("COLUMNS")) {
        const int v = std::atoi(e);
        if (v > 20) c.cols = v;
    }
    if (const char* e = std::getenv("LINES")) {
        const int v = std::atoi(e);
        if (v > 8) c.rows = v;
    }
}

inline void init() {
    Caps& c = caps();
    detectSize();

    const bool tty = VX_ISATTY(1) != 0;
#if defined(_WIN32)
    // 打开 ANSI 与 UTF-8
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (GetConsoleMode(h, &mode)) {
        if (SetConsoleMode(h, mode | 0x0004 /*ENABLE_VIRTUAL_TERMINAL_PROCESSING*/))
            c.ansi = true;
    }
    if (SetConsoleOutputCP(65001)) c.utf8 = true;
#else
    c.ansi = tty;
    const char* term = std::getenv("TERM");
    if (term && std::strcmp(term, "dumb") == 0) c.ansi = false;
#endif

    // UTF-8 判断
    const char* lc = std::getenv("LC_ALL");
    if (!lc || !*lc) lc = std::getenv("LC_CTYPE");
    if (!lc || !*lc) lc = std::getenv("LANG");
    if (lc && (std::strstr(lc, "UTF-8") || std::strstr(lc, "utf8") ||
               std::strstr(lc, "UTF8")))
        c.utf8 = true;
#if defined(_WIN32)
    c.utf8 = true;
#endif
    if (!c.utf8) {
        // 尝试把终端切到 UTF-8
        c.utf8 = true;
    }

    c.box = c.utf8 && c.ansi;
    c.color = c.ansi;
}

inline void clear() {
    if (caps().ansi) std::fputs("\033[2J\033[H", stdout);
    else std::fputs("\n\n", stdout);
    std::fflush(stdout);
}

inline void at(int x, int y) {
    if (!caps().ansi) return;
    std::printf("\033[%d;%dH", y + 1, x + 1);
}

inline void fg(int code) {
    if (!caps().color) return;
    std::printf("\033[%dm", code);
}
inline void reset() {
    if (!caps().color) return;
    std::fputs("\033[0m", stdout);
}
inline void hideCursor() {
    if (caps().ansi) std::fputs("\033[?25l", stdout);
}
inline void showCursor() {
    if (caps().ansi) std::fputs("\033[?25h", stdout);
}

// UTF-8 显示宽度（CJK 计 2 列）
inline int visibleWidth(const std::string& s) {
    int w = 0;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = (unsigned char)s[i];
        unsigned cp = c;
        int n = 0;
        if (c >= 0xF0) { cp = c & 0x07; n = 3; }
        else if (c >= 0xE0) { cp = c & 0x0F; n = 2; }
        else if (c >= 0xC0) { cp = c & 0x1F; n = 1; }
        i += 1 + (size_t)n;
        if (cp == 0x1B) continue;                     // 跳过颜色
        w += (cp >= 0x1100 && cp <= 0xA4CF) ? 2 : 1;  // 粗略：CJK 区双宽
    }
    return w;
}

// 按显示宽度截断/补齐
inline std::string fit(const std::string& s, int width) {
    std::string out;
    int w = 0;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = (unsigned char)s[i];
        unsigned cp = c;
        int n = 0;
        if (c >= 0xF0) { cp = c & 0x07; n = 3; }
        else if (c >= 0xE0) { cp = c & 0x0F; n = 2; }
        else if (c >= 0xC0) { cp = c & 0x1F; n = 1; }
        const int cw = (cp >= 0x1100 && cp <= 0xA4CF) ? 2 : 1;
        if (w + cw > width) break;
        out.append(s, i, 1 + (size_t)n);
        w += cw;
        i += 1 + (size_t)n;
    }
    while (w < width) { out += ' '; ++w; }
    return out;
}

// 边框字符
inline const char* hLine() { return caps().box ? "\u2501" : "-"; }
inline const char* vLine() { return caps().box ? "\u2503" : "|"; }
inline const char* dotChar() { return caps().box ? "\u00B7" : "."; }
inline const char* blockChar() { return caps().box ? "\u2588" : "#"; }

}  // namespace term
}  // namespace vx
