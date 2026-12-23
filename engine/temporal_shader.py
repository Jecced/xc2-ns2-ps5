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
    s = patch(s, "    float wsum = 0.0, wmax = 0.0;", """
    float centreDepth = best_z;
    float wsum = 0.0, wmax = 0.0;""")
    anchor = "    float total = min(hw + wmax, pc.max_weight);"
    return patch(s, anchor, r"""
    uint level = (pc.flags >> 8) & 3u;
    if (level != 0u && hw > 0.0) {
        // 使用归一化运动在 1440p 下的像素位移。低速保留静态细节，高速提高当前帧占比。
        vec2 displacement = (puv - uv) * vec2(2560.0, 1440.0);
        float moving = smoothstep(1.0, 16.0, length(displacement));
        float cap = level == 1u ? 4.0 : (level == 2u ? 2.0 : 1.0);
        hw = mix(hw, min(hw, wmax * cap), moving);
        // 前景与背景交界处，最近深度的速度未必适合当前像素。
        // 判断相对深度差，不依赖深度轴方向。静态同色边缘不额外减权。
        vec3 hY = ycocg(hist);
        vec3 cY = ycocg(cur);
        float mismatch = smoothstep(0.025, 0.20, length(hY - cY));
        float zScale = max(1e-5, min(abs(centreDepth), abs(best_z)));
        float edge = smoothstep(0.015, 0.18, abs(centreDepth - best_z) / zScale);
        float different = 0.0;
        if ((pc.flags & kMotionOut) == 0u && any(notEqual(best, region(ic)))) {
            ivec2 center = aux(pc.mv_base, pc.mv_ratio, region(ic));
            vec2 own = texelFetch(u_motion, center, 0).rg * pc.mv_scale + pc.mv_offset;
            different = smoothstep(0.6, 5.0, length(own * vec2(2560,1440) - displacement));
        }
        float reject = max(different, max(edge, moving) * mismatch);
        float strength = level == 1u ? 0.55 : (level == 2u ? 0.85 : 1.0);
        hw *= 1.0 - strength * reject;
    }
""" + anchor)


if __name__ == "__main__":
    runtime = Path(sys.argv[1])
    if not shutil.which("spirv-val"):
        raise RuntimeError("需要 spirv-val")
    code = runpy.run_path(str(runtime / "scripts/gen_taau_shaders.py"))
    main = code["main"]
    main.__globals__["TAAU"] = adapt(code["TAAU"])
    # 仅在 FSR 路径借用横向比例符号，统一成反向深度，避免多编译一套管线。
    main.__globals__["PREP"] = patch(code["PREP"],
        "    imageStore(o_depth, t, vec4(texelFetch(u_depth, ivec2(pc.depth_base + floor((vec2(t) + 0.5) * pc.depth_ratio)), 0).r, 0.0, 0.0, 0.0));",
        """    float depth = texelFetch(u_depth, ivec2(pc.depth_base + floor((vec2(t) + 0.5) * abs(pc.depth_ratio))), 0).r;
    imageStore(o_depth, t, vec4(pc.depth_ratio.x < 0.0 ? 1.0-depth : depth, 0.0, 0.0, 0.0));""")
    main()
