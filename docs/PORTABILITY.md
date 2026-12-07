# 单源码多平台构建：阻碍点审计

审计范围：`src/`、`tools/`、`third_party/klatt-tts/`、`third_party/tsf/`
目标平台：Windows (MSVC) / Linux / macOS / Android (NDK)

## 结论速览

| 分类 | 数量 | 影响 | 处理难度 |
|---|---|---|---|
| 平台相关系统调用 | 2 文件 | Windows 无法编译 | 中（需抽象） |
| 动态库加载 (dlopen) | 1 文件 | Windows 用 LoadLibrary | 小 |
| 中文路径/硬编码 | 3 处 | 仅示例，非阻塞 | 小 |
| 外部依赖 | 2 个 | zlib / LuaJIT | 小 |
| MSVC 兼容宏 | 8 文件 | `M_PI` / `ssize_t` | 小 |
| 第三方库 | 2 个 | 均为纯 C/C++ | 无 |

## 1. 系统调用（唯一硬阻塞）

| 文件 | 用到 | Windows 替代 |
|---|---|---|
| `src/frontend/main.cpp` | `fork` `pipe` `shm_open` `mmap` | CreateProcess + 命名管道 + CreateFileMapping |
| `src/backend/main.cpp` | `shm_open` `mmap` `ftruncate` | CreateFileMapping / MapViewOfFile |

**处理**：抽 `src/ipc/` 接口（`IpcChannel`），提供 `ipc_posix.cpp` 和 `ipc_win32.cpp`。

## 2. 动态库加载

| 文件 | 现状 |
|---|---|
| `src/ort_session.h` | `dlopen("libonnxruntime.so")` |

**处理**：`#ifdef _WIN32` 用 `LoadLibraryA` + `GetProcAddress`，约 20 行。

## 3. 外部依赖

| 依赖 | 用途 | 平台支持 |
|---|---|---|
| zlib | .vsfg 解压 | 全平台（有预编译） |
| LuaJIT | 脚本层 | 全平台；Windows 需自己编 |
| ONNX Runtime | 声码器（可选） | 全平台都有官方包 |

**处理**：CMake 里 `find_package` 加 fallback，缺失时关闭对应功能（`KT_NO_LUA` / `KT_NO_ORT`）。

## 4. MSVC 兼容

| 问题 | 出现文件 | 修法 |
|---|---|---|
| `M_PI` 未定义 | 8 个头文件 | `#ifndef M_PI #define M_PI 3.14159...` |
| `ssize_t` | 部分 | 用 `std::ptrdiff_t` 或 typedef |
| `__attribute__` | 需确认 | 包一层宏 |

## 5. 硬编码路径

| 位置 | 内容 | 影响 |
|---|---|---|
| 示例脚本 | `/storage/emulated/0/...` | 用户数据，非代码 |
| `tools/py/*` | `/root/workspace/...` | 仅 Python 工具 |

**处理**：C++ 侧无硬编码；Python 侧用 `Path(__file__).parent` 相对化。

## 6. 已确认可移植

| 模块 | 说明 |
|---|---|
| `src/json.h` | 纯标准库 |
| `src/gui_layout.h` | 纯标准库 + i18n |
| `src/mel128.h` | 纯标准库 + 自带 FFT |
| `src/vsfg.h` | zlib（全平台） |
| Klatt 核心 | 纯 C++，无系统调用 |
| TinySoundFont | 单头文件，纯 C |

## 建议的改造顺序

1. **MSVC 宏兼容**（8 个头文件，最便宜）
2. **ipc 抽象层**（唯一硬阻塞）
3. **dlopen 抽象**（ORT 可选）
4. **CMake 依赖探测 + 功能开关**
5. **CI：三平台编译验证**

## 改造进度

| 步骤 | 状态 | 说明 |
|---|---|---|
| 1. MSVC 宏兼容 | ✅ | `src/compat.h`（M_PI / ssize_t / restrict / export） |
| 2. IPC 抽象 | ✅ | `src/ipc.h` + `ipc_posix.cpp` + `ipc_win32.cpp` |
| 3. dlopen 抽象 | ⏳ | Windows 需 LoadLibrary 分支 |
| 4. CMake 依赖探测 | ✅ | 已加 vfipc 目标，LuaJIT 缺失自动跳过 |
| 5. 三平台 CI | ✅ | `.github/workflows/build.yml` |

### 仍需人工处理

- `src/frontend/main.cpp` / `src/backend/main.cpp` 仍直接调用 fork/shm，
  应改用 `vx::createIpcChannel()`；Windows 启动入口（CreateProcess）尚未实现。
