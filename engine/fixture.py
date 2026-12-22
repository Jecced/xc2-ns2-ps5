"""用 FFmpeg 本地生成纯色 AV1 和 440 Hz Vorbis 短样本，不读取游戏文件。"""
from pathlib import Path
import subprocess as sp
import sys


def fixture(source, codec, fmt):
    return sp.check_output(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", source,
                            *codec, "-f", fmt, "pipe:1"])


video = fixture("color=c=red:size=64x64:rate=1", ["-frames:v", "1", "-c:v", "libaom-av1", "-cpu-used", "8"], "obu")
audio = fixture("sine=frequency=440:sample_rate=48000:duration=0.1", ["-c:a", "libvorbis"], "ogg")
if not video or not audio.startswith(b"OggS"):
    raise ValueError("合成数据格式错误")
Path(sys.argv[1]).write_text("".join(
    "static unsigned char " + name + "[]={" + ",".join(map(str, buf)) + "};\n"
    for name, buf in (("red", video), ("tone", audio))), encoding="utf-8", newline="\n")
