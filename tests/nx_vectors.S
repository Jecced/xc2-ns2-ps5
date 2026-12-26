// SPDX-License-Identifier: GPL-3.0-or-later
.text
str x1, [x0, #8]!
ldr x2, [x0], #-8
ldrsb x3, [x0, #1]
ldrsb w4, [x0, #1]
stp x1, x2, [x0, #16]
ldp x5, x6, [x0, #16]
str q1, [x0, #32]
ldr q2, [x0, #32]
ldr x7, [x0, w8, sxtw #3]
stur wzr, [x0, #-4]
ldaxr x9, [x0]
stlxr w10, x1, [x0]
ldaddal x1, x11, [x0]
casal x12, x1, [x0]
ldaxp x13, x14, [x0]
stlxp w15, x1, x2, [x0]
ld2 {v31.4s, v0.4s}, [x0], #32
st2 {v31.4s, v0.4s}, [x0]
ld3r {v2.4s, v3.4s, v4.4s}, [x0]
ld1 {v1.h}[5], [x0], #2
madd x0, x1, x2, x3
sdiv w4, w1, w2
ror x5, x1, x2
adcs x6, x1, x2
csneg x7, x1, x2, eq
ccmp w1, #3, #9, ne
fmov s1, #1.5
fmadd s2, s1, s1, s1
fneg d3, d4
fcvtzs w5, s2
scvtf s6, w5, #2
fdiv s7, s2, s1
movi v0.4s, #7
add v1.4s, v0.4s, v0.4s
dup v2.4s, v1.s[2]
fmov v3.4s, #1.5
fmul v4.4s, v3.4s, v3.s[2]
fmla v4.4s, v3.4s, v3.4s
ext v5.16b, v0.16b, v2.16b, #8
msr nzcv, x1
mrs x3, nzcv
clrex
dmb ish
fcvtzs v1.4s, v1.4s, #8
scvtf v1.4s, v1.4s, #8
facge v2.4s, v1.4s, v2.4s
sqdmulh v4.4h, v4.4h, v5.4h
sqrdmulh v5.4s, v5.4s, v6.s[2]
shadd v7.4s, v7.4s, v8.4s
shsub v8.4s, v7.4s, v8.4s
sqxtn v0.4h, v1.4s
sqxtn2 v0.8h, v1.4s
sqxtun v1.4h, v1.4s
shrn v2.4h, v3.4s, #16
rshrn2 v2.8h, v3.4s, #16
rshrn v3.2s, v3.2d, #32
udf #0x8002
uaddw v1.8h, v1.8h, v2.8b
umaxv h3, v1.8h
rev32 v4.8b, v4.8b
cmlt v5.8h, v1.8h, #0
ushl v6.4s, v6.4s, v7.4s
sshl v8.4s, v8.4s, v7.4s
uabd v9.8b, v2.8b, v4.8b
uabdl v10.8h, v2.8b, v4.8b
smin v11.4s, v6.4s, v8.4s
umax v12.4s, v6.4s, v8.4s
.arch armv8-a+crypto
aese v0.16b, v1.16b
aesd v0.16b, v1.16b
aesmc v0.16b, v1.16b
aesimc v0.16b, v1.16b
sha1h s0, s1
sha1su1 v0.4s, v1.4s
sha256su0 v0.4s, v1.4s
sha1c q0, s1, v2.4s
sha1p q0, s1, v2.4s
sha1m q0, s1, v2.4s
sha1su0 v0.4s, v1.4s, v2.4s
sha256h q0, q1, v2.4s
sha256h2 q0, q1, v2.4s
sha256su1 v0.4s, v1.4s, v2.4s
pmull v0.1q, v1.1d, v2.1d
pmull2 v0.1q, v1.2d, v2.2d
srshr v0.4s, v1.4s, #2
sqrshl v2.4s, v1.4s, v3.4s
sqdmlal v4.4s, v5.4h, v6.h[3]
ssra v7.4s, v1.4s, #2
sqshl v8.4s, v1.4s, #1
sqshlu v9.4s, v1.4s, #2
sli v10.4s, v1.4s, #8
sri v10.4s, v1.4s, #8
bic v11.4s, #255, lsl #8
orr v12.2s, #1
fmaxp v0.2s, v1.2s, v2.2s
fcvtl v3.2d, v1.2s
fcvtl2 v4.2d, v1.4s
clz v5.8h, v6.8h
addp v7.4s, v8.4s, v8.4s
addp d9, v10.2d
saddlp v11.2d, v8.4s
uminv s12, v8.4s
shll2 v13.4s, v6.8h, #16
uaddlv s14, v6.8h
rev16 v15.8b, v6.8b
uadalp v16.4s, v6.8h
cmle v17.4s, v8.4s, #0
fcvtas v18.4s, v1.4s
uqxtn v19.4h, v8.4s
saddw2 v20.2d, v10.2d, v8.4s
dc civac, x10
ic ivau, x10
sevl
wfe
yield
