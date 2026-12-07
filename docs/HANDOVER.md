# 交接文档：引擎现状与 GUI 接口

## 一、能用的东西

| 能力 | 入口 | 备注 |
|---|---|---|
| 中文/日文 G2P | `src/zhtext.h` `src/japanese.h` | 5.6 万音素零缺失 |
| 共振峰合成 | `tts::KlattSynth` | 10 级级联 + 次声门 |
| 音高曲线 | `vx::defaultPitchCurve()` | 引擎与界面共用 |
| 声线预设 | `src/voice.h` | 男声/童声/女声/中性 |
| 空间化 | `src/pan.h` | ILD + ITD + 前后遮掩 |
| DSL 渲染 | `kt_dsl` | 歌词 + F0 控制点 |
| Lua 控制 | `kt_lua` | `synth.voice/set/phrase/save` |
| 乐器 | `kt_sf2` | GM 128 音色，支持每音符时长 |
| 试听服务器 | `tools/py/audio_server.py` | 端口 8090，带 Git 归档 |

## 二、编译

```bash
# 引擎（无依赖）
g++ -O2 -std=c++17 -Isrc \
    -Ithird_party/klatt-tts/include \
    -Ithird_party/klatt-tts/include/tts \
    -Ithird_party/klatt-tts/include/g2p \
    -o kt_phrase tools/kt_phrase.cpp third_party/klatt-tts/src/*.cc

# 带 Lua
g++ -O2 -std=c++17 -Isrc -Ithird_party/tsf \
    -Ithird_party/klatt-tts/include -Ithird_party/klatt-tts/include/tts \
    -Ithird_party/klatt-tts/include/g2p -I/usr/include/luajit-2.1 \
    -o kt_lua tools/kt_lua.cpp third_party/klatt-tts/src/*.cc \
    -lluajit-5.1 -lm

# GUI（LVGL + FreeType，离屏验证）
g++ -O2 -std=c++17 -Isrc -Ithird_party/lvgl-9.2.2 \
    -I/usr/include/freetype2 -DVX_HAVE_EGL -DVX_HAVE_FREETYPE \
    -o kt_ui tools/kt_ui.cpp /tmp/libvlgl.a -lEGL -lGLESv2 -lfreetype -lz
```

## 三、GUI 需要接的东西

### 1. 音高线（必须与引擎一致）

```cpp
#include "pitch_curve.h"
std::vector<vx::PitchNote> notes;              // 起止秒 + Hz
auto curve = vx::defaultPitchCurve(notes, totalSec);   // 5ms/帧
```

**不要自己传帧长或改参数**，否则界面和声音会不一致。

### 2. 渲染

```cpp
tts::VoiceParams vp = tts::DefaultVoiceParams();
vx::applyVoice(vx::voiceByName("child"), vp);   // 声线
tts::KlattSynth synth(44100.0f, MakeKlattParams(vp));
```

### 3. 声线参数（`src/voice.h`）

| 字段 | 含义 | 男声 | 童声 |
|---|---|---|---|
| f0Scale | 音高倍数 | 0.58 | 1.00 |
| formantScale | 声道长度 | 1.06 | 1.24 |
| breath | 气声 | 0.04 | 0.10 |
| tiltDb | 频谱倾斜 | 0.5 | 7.0 |
| bwScale | 带宽缩放 | 1.10 | 1.28 |
| hfBoostDb | 高频提升 | 4.0 | 2.0 |
| f6Scale/f7Scale | 高频共振峰 | 1.0 | 1.0/1.04 |

**调音色优先改 formantScale 和 bwScale**，倾斜和 EQ 效果有限。

### 4. 空间化（`src/pan.h`）

```cpp
vx::Panner p; p.setSampleRate(44100);
vx::PanParams pp; pp.pan = -0.5f; pp.depth = 0.3f; pp.distance = 0.4f;
p.process(mono, L, R, pp);
```

## 四、踩过的坑

| 坑 | 结论 |
|---|---|
| `lf_rd > 0` 切 LF 声门会变暗 | 要亮度就用 Rosenberg（默认 -1） |
| Lua 的 tilt 默认 8 会覆盖声线预设 | 已修：只有显式 set 才覆盖 |
| 音高曲线覆盖 f0_scale 导致声线不改音高 | 已修：`f0[i] = curve[i] * vp.f0_scale` |
| shimmer 3.6% 会让声音“有嚼劲” | 已降到 1.2% |
| 梅尔域 AI 段是负收益 | 运行时保持纯 DSP |
| 100 分钟音频要分块渲染 | 每块 10 分钟，避免 1GB 内存 |

## 五、还没做的

| 项 | 说明 |
|---|---|
| GUI 交互 | 点击、拖拽、播放头（你自己来） |
| 女声 | 带宽思路已通，参数还没调好 |
| 和弦/多轨叠加 | 需要多音同时发声 |
| 模型/数据分支 | 已建好空分支，等填内容 |

## 六、关键文件

```
src/pitch_curve.h    音高曲线（defaultPitchCurve 是唯一入口）
src/voice.h          声线预设
src/pan.h            空间化
src/mel128.h         梅尔计算（与 librosa 对齐）
src/ipc.h            前后端通道（POSIX/Win32）
tools/kt_ui.cpp      LVGL 界面原型（SV Studio 风格）
third_party/lvgl-9.2.2  GUI 库
```
