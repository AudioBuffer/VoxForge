#!/data/data/com.termux/files/usr/bin/bash
# VoxForgeSynth 0.1.0-beta · Termux 安装
# 用法：bash install-voxforge.sh [源码目录]
set -e
echo "== VoxForgeSynth 安装 =="

BIN_SRC="$1/prebuilt/voxforge"
SRC_DIR="${1:-$(pwd)}"

if [ -f "$BIN_SRC" ] && "$BIN_SRC" --version >/dev/null 2>&1; then
  echo "使用预编译二进制"
  cp "$BIN_SRC" "$PREFIX/bin/voxforge"
else
  echo "从源码编译（需要 clang）"
  command -v clang++ >/dev/null || pkg install -y clang
  cd "$SRC_DIR"
  clang++ -O2 -std=c++17 -Isrc \
      -Ithird_party/klatt-tts/include \
      -Ithird_party/klatt-tts/include/tts \
      -Ithird_party/klatt-tts/include/g2p \
      -DVox_BUILD_HASH=termux \
      -o "$PREFIX/bin/voxforge" \
      tools/voxforge.cpp third_party/klatt-tts/src/*.cc
fi

chmod +x "$PREFIX/bin/voxforge"
mkdir -p "$PREFIX/share/voxforge"
cp -r data "$PREFIX/share/voxforge/" 2>/dev/null || true
echo "安装完成：voxforge"
echo "提示：若提示找不到拼音表，请从 $PREFIX/share/voxforge 运行或在工程目录内运行"
