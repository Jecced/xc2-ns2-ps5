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
    text = once(text, old, s)
    # 复用上游已解析的 vec4、常量、数组长度和 Location，单独记录只读取 x 的槽。
    start = 'std::vector<SpvIntSlot> spirv_predict_int_inputs(const std::vector<uint32_t>& in) {'
    end = text.index('\n}  // namespace', text.index(start))
    old = s = text[text.index(start):end]
    s = once(s, start, '''std::vector<SpvIntSlot> xc_predict_inputs(const std::vector<uint32_t>& in,uint32_t& mask) {
    mask=0;
    xc::ps5::ScalarInputs scalar;''')
    s = once(s, '    auto spoil_var =', '''    auto reject = [&](uint32_t var) {
        for(uint32_t e=0;e<var_elems[var];++e) scalar.read(location[var]+e,4);
    };
    auto spoil_var =''')
    s = once(s, '|| (want == 2 && !const_value.count(w[5]))) continue;',
             '|| (want == 2 && !const_value.count(w[5]))) { reject(var); continue; }')
    s = once(s, '            chain_loc[w[2]] = location[var] + elem;', '''
            scalar.read(location[var]+elem,const_value[w[3+want]]);
            chain_loc[w[2]] = location[var] + elem;''')
    s = once(s, 'else if (var_elems.count(w[3])) spoil_var(w[3]);',
             'else if (var_elems.count(w[3])) { reject(w[3]); spoil_var(w[3]); }')
    s = once(s, '    return result;\n}', '''    mask=scalar.mask();
    return result;
}

std::vector<SpvIntSlot> spirv_predict_int_inputs(const std::vector<uint32_t>& in) {
    uint32_t unused=0;
    return xc_predict_inputs(in,unused);
}''')
    return '#include "vertex_variants.hpp"\n' + once(text, old, s)


def prediction(text, once):
    head = 'namespace nxrt::nvn::be::gpu {\nnamespace {'
    text = once(text, head, '''namespace nxrt::nvn::be::gpu {
std::vector<SpvIntSlot> xc_predict_inputs(const std::vector<uint32_t>&,uint32_t&);
namespace {''')
    text = once(text, 'void predict_int_attributes(GraphicsKey& k);',
                'uint32_t predict_int_attributes(GraphicsKey& k);')
    begin = text.index('std::unordered_map<const ShaderInfo*, std::vector<SpvIntSlot>> g_pred_cache;')
    end = text.index('void run_job(const Job& j)',begin)
    text = once(text, text[begin:end], '''struct VertexPrediction {
    std::vector<SpvIntSlot> slots;
    uint32_t scalar{};
};
std::unordered_map<const ShaderInfo*,VertexPrediction> g_pred_cache;

void xc_vertex_slots(GraphicsKey& key,uint32_t slots,uint32_t sign) {
    key.attr_count=0;
    for(unsigned i=0;i<16;++i) if(slots&(1u<<i)) {
        auto& a=key.attr[key.attr_count++];
        a.location=uint8_t(i);
        a.format=sign&(1u<<i) ? VK_FORMAT_R32_SINT : VK_FORMAT_R32_UINT;
    }
}

uint32_t predict_int_attributes(GraphicsKey& k) {
    if(!k.stage[0]) return 0;
    std::lock_guard<std::mutex> lk(g_pred_mu);
    auto it=g_pred_cache.find(k.stage[0]);
    if(it==g_pred_cache.end()) {
        VertexPrediction info;
        info.slots=xc_predict_inputs(k.stage[0]->spirv,info.scalar);
        it=g_pred_cache.emplace(k.stage[0],std::move(info)).first;
    }
    const bool sg=g_pred_signed.load(std::memory_order_relaxed);
    for(const auto& sl:it->second.slots) if(k.attr_count<16) {
        auto& a=k.attr[k.attr_count++];
        a.location=uint8_t(sl.location);
        a.format=sg ? VK_FORMAT_R32_SINT : VK_FORMAT_R32_UINT;
    }
    return it->second.scalar;
}

''')
    text = once(text, '    if (!j.fragment) predict_int_attributes(k);', '''    if (!j.fragment) {
        const auto scalar=predict_int_attributes(k);
        // 后台只抢先实例化一种候选。其他变体保存在驱动缓存，不占用常驻部件名额。
        if(xc::ps5::first_use && !k.attr_count && scalar && !(scalar&(scalar-1)))
            xc_vertex_slots(k,scalar,0);
    }''')
    return once(text, '    g_rasters.assign(1, RasterKey{});\n    const unsigned hw', '''    g_rasters.assign(1, RasterKey{});
    if(limited) g_rasters.front().clamp=0;
    const unsigned hw''')
