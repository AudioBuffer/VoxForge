# 工程存档格式

| 扩展名 | 类型 | 用途 |
|---|---|---|
| `.vfs` | **UTF-8 纯文本** | 人可读写、git diff 友好、可手改 |
| `.vfsl` | **二进制** | 加载快、体积小、运行时/分发 |

两者表达同一个工程，可互转。

## .vfs 文本格式

```
vfs 1
name 小星星
voice child
sr 44100
tempo 120.00

# 音符：lyric<TAB>start_ms<TAB>dur_ms<TAB>hz
[notes] 7
一	0	500	523.25
闪	500	500	523.25
...

# 音高控制点：ms<TAB>hz
[f0] 3
0	523.25
2000	880.00
3800	783.99
```

规则：
- 首行必须是 `vfs <版本>`
- 头字段：`name` `voice` `sr` `tempo`
- `[notes] N` 后跟 N 行，字段用 **Tab** 分隔
- 无歌词用 `-` 占位
- `[f0] N` 后跟 N 行 `ms<TAB>hz`
- `#` 开头为注释

## .vfsl 二进制格式

```
偏移  类型      内容
0     char[4]   "VFSL"
4     u16       版本 = 1
6     u16       标志位
8     str       name        (u32 长度 + UTF-8 字节)
…     str       voice
…     i32       采样率
…     f32       速度
…     u32       音符数 N
…     N × { f32 startMs, f32 durMs, f32 hz, str lyric }
…     u32       F0 点数 M
…     M × { f32 ms, f32 hz }
```

所有整数小端；字符串长度上限 1MB；音符/控制点数上限 1600 万。

## 转换工具

```bash
kt_vfs info   demo.vfs          # 查看信息
kt_vfs to-vfsl demo.vfs d.vfsl  # 文本 → 二进制
kt_vfs to-vfs  d.vfsl demo.vfs  # 二进制 → 文本
```

## 体积对比（同一工程）

| 格式 | 大小 |
|---|---|
| .vfs | 321 字节 |
| .vfsl | **203 字节** |

音符多时二进制优势更明显（省掉 Tab 分隔与重复的文本格式）。

## 与 DSL 的关系

| 格式 | 角色 |
|---|---|
| `.vfs` / `.vfsl` | **工程存档**（编辑器读写） |
| DSL（`[synthesizer_start]`…） | **渲染输入**（引擎消费） |

存档转 DSL 由服务器/工具完成，不要求用户手写 DSL。
