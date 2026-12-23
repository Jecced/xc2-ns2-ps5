"""在独立构建目录内调整上游着色器，编译并校验 SPIR-V。"""
from pathlib import Path
import runpy
import shutil
import sys


def patch(source, anchor, replacement):
    if source.count(anchor) != 1:
        raise ValueError(f"上游着色器定位失败 {anchor}")
    return source.replace(anchor, replacement)


def adapt(s):
    anchor = "    float total = min(hw + wmax, pc.max_weight);"
    return patch(s, anchor, r"""
    uint level = (pc.flags >> 8) & 3u;
    if (level != 0u && hw > 0.0) {
        // 使用归一化运动在 1440p 下的像素位移。低速保留静态细节，高速提高当前帧占比。
        vec2 displacement = (puv - uv) * vec2(2560.0, 1440.0);
        float moving = smoothstep(1.0, 16.0, length(displacement));
        float cap = level == 1u ? 4.0 : (level == 2u ? 2.0 : 1.0);
        hw = mix(hw, min(hw, wmax * cap), moving);
    }
""" + anchor)


if __name__ == "__main__":
    runtime = Path(sys.argv[1])
    if not shutil.which("spirv-val"):
        raise RuntimeError("需要 spirv-val")
    code = runpy.run_path(str(runtime / "scripts/gen_taau_shaders.py"))
    main = code["main"]
    main.__globals__["TAAU"] = adapt(code["TAAU"])
    main()
