#!/bin/bash
# voxforge-vc：参数化变声（保持原调，只换声道）
# 用法: vc.sh <输入> <输出> [male|female|child|neutral|"F1 F2 F3"] [变调半音]
set -e
IN="$1"; OUT="$2"; VOICE="${3:-female}"; SEMI="${4:-0}"
case "$VOICE" in
  male)    ID=male;    T="500 1500 2500" ;;
  female)  ID=female;  T="620 1750 2900" ;;
  child)   ID=child;   T="700 2000 3200" ;;
  neutral) ID=neutral; T="550 1600 2700" ;;
  *)       ID=neutral; T="$VOICE" ;;
esac
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TMP="/tmp/vcparams.$$.txt"
python3 "$ROOT/tools/params_export.py" "$IN" "$TMP" >/dev/null
PSCALE=$(python3 -c "print(2**($SEMI/12))")
"$ROOT/bin/kt_vc2" "$TMP" "$OUT" "$ID" $T "$PSCALE"
rm -f "$TMP"
