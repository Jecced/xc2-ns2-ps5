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
