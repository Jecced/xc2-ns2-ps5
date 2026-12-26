# SPDX-License-Identifier: GPL-3.0-or-later
"""支持交错声明类型的模块，以及 SPIR-V 1.4 起的全局接口规则。"""


def apply(text, once):
    begin = text.index("bool spirv_int_attributes(")
    end = text.index("std::vector<SpvIntSlot> spirv_predict_int_inputs(", begin)
    old = s = text[begin:end]
    # 原输入转为 Private 后不必再保留原声明位置。放到第一条函数之前，
    # 这样后半段已有的标量、向量和指针类型可以直接复用，不会重复声明。
    anchor = """    size_t first_function = 0;
    for (const Inst& n : insts)
        if (n.op == OpFunctionOp) { first_function = n.at; break; }"""
    s = once(s, anchor, "")
    s = once(s, "    size_t first_var_at = SIZE_MAX;", anchor + """
    if (!first_function) return false;""")
    s = once(s, "        first_var_at = std::min(first_var_at, at);\n", "")
    s = once(s, "    // the types the new variables need have to be declared before the first variable that changes",
             "    // 类型按原序复用，只在全局区末尾补齐缺项。")
    s = s.replace("first_var_at", "first_function")
    s = once(s, """            c[1] = private_of(work[old_to_work[w[2]]].old_ptr);
            c[3] = StoragePrivateC;""", """            c[1] = priv_ptr_of.at(work[old_to_work[w[2]]].old_ptr);
            c[3] = StoragePrivateC;
            decls_after_types.insert(decls_after_types.end(), c.begin(), c.end());
            continue;""")
    s = once(s, "                    for (const Elem& el : work[old_to_work[c[k]]].elems) nc.push_back(el.new_var);",
             """                    if (in[1] >= 0x10400u) nc.push_back(c[k]);
                    for (const Elem& el : work[old_to_work[c[k]]].elems) nc.push_back(el.new_var);""")
    return once(text, old, s)
