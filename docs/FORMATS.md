# 工程存档格式

| 格式 | 扩展名 | 类型 | 定位 |
|---|---|---|---|
| **Debug** | `.vfs` | 结构化 UTF-8 文本 | **主推**：多轨、每轨完整参数、可读可 diff |
| **Release** | `.vfsl` | 二进制（带魔数与 CRC） | **主推**：加载快、分发用 |
| 兼容 | `.vfs` | 纯 DSL | V1 遗留，仍可读 |

导出时二选一：

```bash
kt_vfs export debug   song.vfsl  song.vfs    # 文本（debug）
kt_vfs export release song.vfs   song.vfsl   # 二进制（release）
```

## V1：DSL 即文件

```
{
[synthesizer_start]
[歌词,歌词音素切分,发音时长,发音位置,特殊参数]
[一,-,500,0,NaN]
[闪,-,500,500,NaN]
[synthesizer_end]
}
{
[F0_start]
["0,0.000","500,0.500","523.2,0.523",NaN]
["500,0.500","500,0.500","523.2,0.523",NaN]
[F0_end]
}
```

- 音素写 `-` 由引擎 G2P 补
- 特殊参数 `TS/FP/FI/GI/VI/BZCG` 互斥，无则 `NaN`
- 双单位 `"毫秒,秒"` 不一致时以毫秒为准并自动修正

导出命令：

```bash
kt_vfs dsl demo.vfsl demo.vfs     # V2 二进制 -> V1 DSL
```

## 文件头 `[head]`

```
[head]
version 2
name 小星星
author VoxForge
tempo 120.00
timesig 4/4
sr 44100
tracks 2
```

## 轨道块（每人声合成器一条）

```
[track 0]
name 主唱                轨道名
voice child              预设名
f0scale 1.0000           音高倍数
formant 1.2400           声道长度
bw 1.2800                共振峰带宽
tilt 7.00                频谱倾斜
breath 0.100             气声量
f0start 240.0            起始音高
hfboost 0.00             高频增益
f6 1.000 / f7 1.040      高频共振峰缩放
lfrd 0.00                声门形状（0=Rosenberg）
jitter 0.00220           周期抖动
shimmer 0.01200          幅度抖动
open 0.400               开商
hftrack 1.000            F7-F10 跟随 F3/F4
gain 1.000 / pan 0.000   混音
mute 0
{ ... }                  歌词块（DSL 语法，见下）
{ ... }                  F0 控制点块（DSL 语法）
```

## 歌词块与 F0 块（DSL 语法，人可手写）

```
{
[synthesizer_start]
[歌词,歌词音素切分,发音时长,发音位置,特殊参数]
[一,-,500,0,NaN]
[闪,-,500,500,NaN]
[synthesizer_end]
}
{
[F0_start]
["0,0.000","500,0.500","523.2,0.523",NaN]
["500,0.500","500,0.500","523.2,0.523",NaN]
[F0_end]
}
```

- 音素字段写 `-` 时由引擎 G2P 自动补
- 特殊参数支持 `TS/FP/FI/GI/VI/BZCG`，无则填 `NaN`
- 双单位字段 `"毫秒,秒"`，不一致时以毫秒为准并自动修正

## 二进制 .vfsl（v3，带强文件头）

```
偏移 内容
0    8 字节魔数  56 46 53 4c 1a 0d 0a 00   ("VFSL" + \x1a\x0d\x0a\x00)
8    u16 版本 = 3
10   u16 标志
12   u32 头长度 = 28
16   u32 负载长度
20   u32 负载 CRC32
24   u16 字节序标记 0x1234
26   u16 保留
28   负载...
```

魔数里含 `\x1a\x0d\x0a`：
- Linux/Unix 的 `file` 与编辑器会立刻判定为二进制
- 文本模式传输（FTP/邮件）遇到 `\x1a` 会截断，能及早暴露问题
- 字节序标记让大端机器拒绝加载而不是读出错数据

### 兼容

读取时先看魔数第 5 字节：
- `0x1a` → v3 头
- 否则按 v2（4 字节魔数 + ver/flags）解析

### 旧版负载布局

```
"VFSL" u16=2 u16=flags
str name | str author | f32 tempo | str timesig | i32 sr | u32 tracks
每轨：
  str name | str voice
  14 × f32   (f0scale…hftrack)
  f32 gain | f32 pan | u8 mute
  u32 nNotes + {f32 start, f32 dur, f32 hz, str lyric} × N
  u32 nF0    + {f32 ms, f32 hz} × M
```

## 工具

```bash
kt_vfs info   demo.vfs
kt_vfs to-vfsl demo.vfs demo.vfsl
kt_vfs to-vfs  demo.vfsl demo.vfs
```

## 体积

| 工程 | .vfs | .vfsl |
|---|---|---|
| 2 轨 9 音符 | 814 B | **446 B** |

## 与 DSL 的分工

| 格式 | 角色 |
|---|---|
| `.vfs` / `.vfsl` | 工程存档（编辑器读写） |
| DSL | 渲染输入（引擎消费，由存档自动生成） |
