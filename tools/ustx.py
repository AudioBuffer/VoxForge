#!/usr/bin/env python3
"""OpenUtau .ustx 读写 + 格式嗅探

ustx 是 YAML：notes 的 position/duration 单位是 tick（480/四分音符），
tone 是 MIDI 音高，lyric 是歌词。
"""
import sys, pathlib, yaml

TICKS_PER_BEAT = 480
DEFAULT_TEMPO = 120.0


def read_ustx(path):
    doc = yaml.safe_load(pathlib.Path(path).read_text(encoding="utf-8"))
    tempo = float(doc.get("tempo", DEFAULT_TEMPO))
    ms_per_beat = 60000.0 / tempo
    notes = []
    for part in doc.get("voice_parts", []):
        offset = float(part.get("position", 0))
        for n in part.get("notes", []):
            pos = (float(n.get("position", 0)) + offset) / TICKS_PER_BEAT * ms_per_beat
            dur = float(n.get("duration", 480)) / TICKS_PER_BEAT * ms_per_beat
            lyric = str(n.get("lyric", "a"))
            if lyric in ("R", "r", ""):
                continue
            notes.append({"startMsec": pos, "durMsec": dur,
                          "midi": int(n.get("tone", 60)), "lyric": lyric})
    notes.sort(key=lambda x: x["startMsec"])
    return {"tempo": tempo, "notes": notes, "name": doc.get("name", "untitled")}


def write_ustx(path, project, tempo=DEFAULT_TEMPO, name="voxforge"):
    ms_per_beat = 60000.0 / tempo
    notes = []
    for n in project["notes"]:
        notes.append({
            "position": round(n["startMsec"] / ms_per_beat * TICKS_PER_BEAT),
            "duration": max(1, round(n["durMsec"] / ms_per_beat * TICKS_PER_BEAT)),
            "tone": int(n["midi"]),
            "lyric": n["lyric"],
        })
    doc = {
        "ustxVersion": 0.6,
        "name": name,
        "comment": "",
        "output_dir": "Vocal",
        "cache_dir": "UCache",
        "cache_format": "ustx",
        "tbpm": tempo,
        "tempo": tempo,
        "beat_per_bar": 4,
        "beat_unit": 4,
        "resolution": TICKS_PER_BEAT,
        "tracks": [{"singer": "voxforge", "phonemizer": "voxforge"}],
        "voice_parts": [{
            "name": "main",
            "track_no": 0,
            "position": 0,
            "comment": "",
            "notes": notes,
        }],
    }
    pathlib.Path(path).write_text(
        yaml.safe_dump(doc, allow_unicode=True, sort_keys=False), encoding="utf-8")


def sniff(path):
    """判断一个文本文件实际是什么格式"""
    p = pathlib.Path(path)
    if p.suffix.lower() in (".ustx",):
        return "ustx"
    if p.suffix.lower() in (".ust",):
        return "ust"
    if p.suffix.lower() in (".vfs",):
        return "vfs"
    try:
        head = p.read_text(encoding="utf-8", errors="ignore")[:2000]
    except Exception:
        return "unknown"
    if "ustxVersion" in head or "voice_parts" in head:
        return "ustx"
    if "[#VERSION]" in head or "[#SETTING]" in head:
        return "ust"
    if head.lstrip().startswith("[head]") or head.lstrip().startswith("vfs "):
        return "vfs"
    return "unknown"


def main():
    if len(sys.argv) < 3:
        print("用法: ustx.py <in.ustx|in.ust|in.vfs|in.txt> <out.dsl> [tempo]")
        return
    src, dst = sys.argv[1], sys.argv[2]
    kind = sniff(src)
    if kind == "ustx":
        p = read_ustx(src)
    elif kind == "ust":
        sys.path.insert(0, str(pathlib.Path(__file__).parent))
        import ust
        p = ust.read_ust(src)
    elif kind == "vfs":
        print("输入本身就是本项目工程，直接用 kt_vfs / 引擎打开")
        return
    else:
        print("无法识别的格式")
        return
    lines = ["{", "[synthesizer_start]",
             "[歌词,歌词音素切分,发音时长,发音位置,特殊参数]"]
    for n in p["notes"]:
        lines.append(f"[{n['lyric']},-,{int(n['durMsec'])},{int(n['startMsec'])},NaN]")
    lines += ["[synthesizer_end]", "}"]
    pathlib.Path(dst).write_text("\n".join(lines), encoding="utf-8")
    print(f"{kind}: {len(p['notes'])} 音符  速度 {p['tempo']:.0f} -> {dst}")


if __name__ == "__main__":
    main()
