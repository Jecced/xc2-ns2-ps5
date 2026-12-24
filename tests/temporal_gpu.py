"""使用离屏 OpenGL 计算着色器验证 TAAU。只改绑定布局，不改重建数学。"""
import ctypes as c
import math
import random
from pathlib import Path
import runpy
import sys

ptr, i32, uint = c.c_void_p, c.c_int, c.c_uint
egl = c.CDLL("libEGL.so.1")
gl = c.CDLL("libGL.so.1")


def call(name, result, *types):
    f = getattr(egl if name.startswith("egl") else gl, name)
    f.argtypes, f.restype = types, result
    return f


display = call("eglGetPlatformDisplay", ptr, uint, ptr, ptr)(0x31DD, None, None)
assert call("eglInitialize", uint, ptr, ptr, ptr)(display, None, None)
assert call("eglBindAPI", uint, uint)(0x30A2)
ctx = call("eglCreateContext", ptr, ptr, ptr, ptr, ptr)(display, None, None, None)
assert ctx and call("eglMakeCurrent", uint, ptr, ptr, ptr, ptr)(display, None, None, ctx)
print(call("glGetString", c.c_char_p, uint)(0x1F01))
adapt = runpy.run_path("engine/temporal_shader.py")["adapt"]
original = runpy.run_path(str(Path(sys.argv[1]) / "scripts/gen_taau_shaders.py"))["TAAU"]


def compile_shader(unroll):
    src = adapt(original, unroll=unroll).replace("set = 0, ", "").replace("push_constant", "std430, binding = 6").replace(
        "uniform Push", "readonly buffer Push")
    src_bytes = c.c_char_p(src.encode("utf-8"))
    shader = gl.glCreateShader(0x91B9)
    gl.glShaderSource(shader, 1, c.byref(src_bytes), None)
    gl.glCompileShader(shader)
    ok, log = i32(), c.create_string_buffer(4096)
    gl.glGetShaderiv(shader, 0x8B81, c.byref(ok))
    gl.glGetShaderInfoLog(shader, len(log), None, log)
    assert ok.value, log.value
    program = gl.glCreateProgram()
    gl.glAttachShader(program, shader)
    gl.glLinkProgram(program)
    gl.glGetProgramiv(program, 0x8B82, c.byref(ok))
    assert ok.value
    return program


reference = compile_shader(False)
program = compile_shader(True)
gl.glUseProgram(program)
N = 16
pixels = c.c_float * (N*N*4)
tex = (uint * 6)()
gl.glGenTextures(6, tex)
for unit, name in enumerate(tex):
    gl.glActiveTexture(0x84C0+unit)
    gl.glBindTexture(0x0DE1, name)
    gl.glTexStorage2D(0x0DE1, 1, 0x881A if unit == 5 else 0x8814, N, N)
    for param in (0x2800, 0x2801):
        gl.glTexParameteri(0x0DE1, param, 0x2601)
    for param in (0x2802, 0x2803):
        gl.glTexParameteri(0x0DE1, param, 0x812F)
gl.glBindImageTexture(5, tex[5], 0, 0, 0, 0x88B9, 0x881A)
buf = uint()
gl.glGenBuffers(1, c.byref(buf))
gl.glBindBufferBase(0x90D2, 6, buf)

def run(flags, color, hist, mv=0.0, edge=False, full=False):
    import struct
    params = struct.pack("=24fIf", N,N,0,0,N,N,0,0,1,1,0,0,0,0,1,1,0,0,1,1,0,0,1,1,flags,8)
    gl.glBufferData(0x90D2, len(params), params, 0x88E0)
    depth = pixels(*([0.8,0,0,0]*N*N))
    motion = pixels(*([mv,0,0,0]*N*N))
    if edge:
        depth[4*(8*N+7)] = 0.1
        motion[4*(8*N+7)] = 0.05
    for j, data in enumerate((color,depth,motion,pixels(),hist)):
        gl.glActiveTexture(0x84C0+j)
        gl.glTexSubImage2D(0x0DE1, 0, 0, 0, N, N, 0x1908, 0x1406, data)
    gl.glDispatchCompute(N//8, N//8, 1)
    gl.glMemoryBarrier(0x100)
    gl.glActiveTexture(0x84C0+5)
    result = pixels()
    gl.glGetTexImage(0x0DE1, 0, 0x1908, 0x1406, result)
    assert gl.glGetError() == 0
    assert all(0 <= v <= 65000 and math.isfinite(v) for v in result)
    k = (8*N+8)*4
    return result[:] if full else result[k:k+4]


flat = pixels(*([0.25,0.5,0.75,1]*N*N))
past = pixels(*([0.25,0.5,0.75,7]*N*N))
for level in range(4):
    flag = level << 8
    stationary = run(flag, flat, past)
    assert max(abs(x-y) for x,y in zip(stationary,[0.25,0.5,0.75,8])) < 0.01
    assert run(flag | 1, flat, past)[3] == 1
    assert run(flag | 16, flat, past)[3] == 1
    assert run(flag, flat, past, 2.0)[3] == 1
    assert run(flag, flat, past, float("nan"))[3] == 1
    assert run(flag, flat, pixels(*([1,1,1,float("nan")]*N*N)))[3] == 1
    glow = pixels(*flat)
    glow[(8*N+8)*4] = 65000
    run(flag, glow, past, edge=True)
# 中档在同色边缘应保留部分历史，颜色完全不匹配时优先当前帧。
same = run(512, flat, past, edge=True)
changed = run(512, flat, pixels(*([1,0,0,7]*N*N)), edge=True)
# 大位移时历史上限为 2，中档同色速度分歧只削减 0.85 × 0.35。
assert abs(same[3] - (1 + 2*(1 - 0.85*0.35))) < 0.01 and changed[3] == 1
print("PASS", same, changed)

# 逐像素比较展开前后，覆盖边缘、非零运动、重置和多种抗重影强度。
rng = random.Random(301)
worst = 0.0
for flag in (0, 1, 2, 4, 8, 16, 256, 512, 768, 514, 520):
    for move in (0.0, 0.02, -0.05):
        color = pixels(*(rng.random()*3 for _ in range(N*N*4)))
        hist = pixels(*(rng.random()*2 for _ in range(N*N*4)))
        gl.glUseProgram(reference)
        before = run(flag, color, hist, move, edge=True, full=True)
        gl.glUseProgram(program)
        after = run(flag, color, hist, move, edge=True, full=True)
        worst = max(worst, max(abs(a-b) for a,b in zip(before, after)))
assert worst < 0.003, worst
print("邻域循环展开前后 RGBA 最大绝对差", worst)
