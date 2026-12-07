// GUI OpenGL/GLES 渲染后端（EGL 离屏）
//
// 优先 GLES 3.0，失败回落 GLES 2.0；不可用时由调用方退回软件栅格化。
#pragma once
#include <cstdio>
#include <vector>

#include "gui_layout.h"
#include "gui_text.h"

#if defined(VX_HAVE_EGL)
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#endif

namespace vx {

class GlRenderer {
public:
    ~GlRenderer() { release(); }

    bool init(int w, int h) {
#if defined(VX_HAVE_EGL)
        w_ = w; h_ = h;
        static const EGLint cfgAttrs[] = {
            EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
            EGL_NONE};
        dpy_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (dpy_ == EGL_NO_DISPLAY) return false;
        if (!eglInitialize(dpy_, nullptr, nullptr)) {
            // 无窗口系统时用 surfaceless 平台重试
            setenv("EGL_PLATFORM", "surfaceless", 1);
            dpy_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
            if (dpy_ == EGL_NO_DISPLAY) return false;
            if (!eglInitialize(dpy_, nullptr, nullptr)) return false;
        }

        EGLConfig cfg;
        EGLint n = 0;
        if (!eglChooseConfig(dpy_, cfgAttrs, &cfg, 1, &n) || n < 1) return false;

        static const EGLint pbAttrs[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
        EGLint pw = w, ph = h;
        EGLint pb[5] = {EGL_WIDTH, pw, EGL_HEIGHT, ph, EGL_NONE};
        surf_ = eglCreatePbufferSurface(dpy_, cfg, pb);
        if (surf_ == EGL_NO_SURFACE) return false;

        static const EGLint ctxAttrs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
        ctx_ = eglCreateContext(dpy_, cfg, EGL_NO_CONTEXT, ctxAttrs);
        if (ctx_ == EGL_NO_CONTEXT) return false;
        if (!eglMakeCurrent(dpy_, surf_, surf_, ctx_)) return false;
        (void)pbAttrs;

        const char* ver = (const char*)glGetString(GL_VERSION);
        std::printf("GL: %s\n", ver ? ver : "unknown");

        prog_ = buildProgram();
        return prog_ != 0;
#else
        (void)w; (void)h;
        return false;
#endif
    }

    // 按布局执行绘制
    bool draw(const GuiLayout& g) {
#if defined(VX_HAVE_EGL)
        glViewport(0, 0, w_, h_);
        glClearColor(0.059f, 0.063f, 0.071f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        glUseProgram(prog_);
        const GLint locPos = glGetAttribLocation(prog_, "aPos");
        const GLint locCol = glGetUniformLocation(prog_, "uColor");
        const GLint locRes = glGetUniformLocation(prog_, "uRes");
        glUniform2f(locRes, (GLfloat)w_, (GLfloat)h_);

        for (const auto& wid : g.widgets) {
            const float x0 = wid.x / g.width * 2.0f - 1.0f;
            const float y0 = 1.0f - wid.y / g.height * 2.0f;
            const float x1 = (wid.x + wid.w) / g.width * 2.0f - 1.0f;
            const float y1 = 1.0f - (wid.y + wid.h) / g.height * 2.0f;
            const float verts[8] = {x0, y0, x1, y0, x0, y1, x1, y1};
            glUniform4f(locCol, wid.color[0], wid.color[1], wid.color[2], wid.color[3]);
            glEnableVertexAttribArray((GLuint)locPos);
            glVertexAttribPointer((GLuint)locPos, 2, GL_FLOAT, GL_FALSE, 0, verts);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        }
        glFinish();
        return true;
#else
        (void)g;
        return false;
#endif
    }

    // 在 (x,y) 处绘制一张灰度位图（文字）
    bool drawBitmap(const std::vector<unsigned char>& bmp, int bw, int bh,
                    int x, int y, float r, float g, float bl) {
#if defined(VX_HAVE_EGL)
        if (bmp.empty() || bw <= 0 || bh <= 0) return false;
        GLuint tex = 0;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, bw, bh, 0, GL_ALPHA,
                     GL_UNSIGNED_BYTE, bmp.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

        static const GLuint tp = buildTextProgram();
        glUseProgram(tp);
        const GLint aPos = glGetAttribLocation(tp, "aPos");
        const GLint aUV = glGetAttribLocation(tp, "aUV");
        glUniform2f(glGetUniformLocation(tp, "uRes"), (GLfloat)w_, (GLfloat)h_);
        glUniform3f(glGetUniformLocation(tp, "uColor"), r, g, bl);
        glUniform1i(glGetUniformLocation(tp, "uTex"), 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex);

        const float x0 = (float)x / w_ * 2.0f - 1.0f;
        const float y0 = 1.0f - (float)y / h_ * 2.0f;
        const float x1 = (float)(x + bw) / w_ * 2.0f - 1.0f;
        const float y1 = 1.0f - (float)(y + bh) / h_ * 2.0f;
        const float v[16] = {x0, y0, 0, 0, x1, y0, 1, 0, x0, y1, 0, 1, x1, y1, 1, 1};
        glEnableVertexAttribArray((GLuint)aPos);
        glVertexAttribPointer((GLuint)aPos, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), v);
        glEnableVertexAttribArray((GLuint)aUV);
        glVertexAttribPointer((GLuint)aUV, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), v + 2);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDeleteTextures(1, &tex);
        return true;
#else
        (void)bmp; (void)bw; (void)bh; (void)x; (void)y; (void)r; (void)g; (void)bl;
        return false;
#endif
    }

    // 读回像素（RGB）
    bool readback(std::vector<unsigned char>& rgb) {
#if defined(VX_HAVE_EGL)
        rgb.assign((size_t)w_ * h_ * 3, 0);
        std::vector<unsigned char> tmp((size_t)w_ * h_ * 4);
        glReadPixels(0, 0, w_, h_, GL_RGBA, GL_UNSIGNED_BYTE, tmp.data());
        for (int y = 0; y < h_; ++y)
            for (int x = 0; x < w_; ++x) {
                const size_t s = ((size_t)(h_ - 1 - y) * w_ + x) * 4;
                const size_t d = ((size_t)y * w_ + x) * 3;
                rgb[d] = tmp[s]; rgb[d + 1] = tmp[s + 1]; rgb[d + 2] = tmp[s + 2];
            }
        return true;
#else
        (void)rgb;
        return false;
#endif
    }

    void release() {
#if defined(VX_HAVE_EGL)
        if (dpy_ != EGL_NO_DISPLAY) {
            eglMakeCurrent(dpy_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            if (ctx_ != EGL_NO_CONTEXT) eglDestroyContext(dpy_, ctx_);
            if (surf_ != EGL_NO_SURFACE) eglDestroySurface(dpy_, surf_);
            eglTerminate(dpy_);
        }
        dpy_ = EGL_NO_DISPLAY; ctx_ = EGL_NO_CONTEXT; surf_ = EGL_NO_SURFACE;
#endif
    }

private:
#if defined(VX_HAVE_EGL)
    static GLuint compile(GLenum type, const char* src) {
        const GLuint s = glCreateShader(type);
        glShaderSource(s, 1, &src, nullptr);
        glCompileShader(s);
        GLint ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[512];
            glGetShaderInfoLog(s, sizeof log, nullptr, log);
            std::fprintf(stderr, "shader: %s\n", log);
            glDeleteShader(s);
            return 0;
        }
        return s;
    }

    static GLuint buildTextProgram() {
        static const char* vs =
            "attribute vec2 aPos; attribute vec2 aUV; varying vec2 vUV;\n"
            "void main(){ vUV = aUV; gl_Position = vec4(aPos, 0.0, 1.0); }\n";
        static const char* fs =
            "precision mediump float; varying vec2 vUV;\n"
            "uniform vec3 uColor; uniform sampler2D uTex;\n"
            "void main(){ float a = texture2D(uTex, vUV).a; gl_FragColor = vec4(uColor * a, a); }\n";
        const GLuint v = compile(GL_VERTEX_SHADER, vs);
        const GLuint f = compile(GL_FRAGMENT_SHADER, fs);
        if (!v || !f) return 0;
        const GLuint p = glCreateProgram();
        glAttachShader(p, v); glAttachShader(p, f);
        glBindAttribLocation(p, 0, "aPos");
        glLinkProgram(p);
        glDeleteShader(v); glDeleteShader(f);
        return p;
    }

    static GLuint buildProgram() {
        static const char* vs =
            "attribute vec2 aPos;\n"
            "uniform vec2 uRes;\n"
            "void main(){ gl_Position = vec4(aPos, 0.0, 1.0); }\n";
        static const char* fs =
            "precision mediump float;\n"
            "uniform vec4 uColor;\n"
            "void main(){ gl_FragColor = uColor; }\n";
        const GLuint v = compile(GL_VERTEX_SHADER, vs);
        const GLuint f = compile(GL_FRAGMENT_SHADER, fs);
        if (!v || !f) return 0;
        const GLuint p = glCreateProgram();
        glAttachShader(p, v);
        glAttachShader(p, f);
        glLinkProgram(p);
        glDeleteShader(v);
        glDeleteShader(f);
        return p;
    }

    EGLDisplay dpy_ = EGL_NO_DISPLAY;
    EGLSurface surf_ = EGL_NO_SURFACE;
    EGLContext ctx_ = EGL_NO_CONTEXT;
    GLuint prog_ = 0;
#endif
    int w_ = 0, h_ = 0;
};

}  // namespace vx
