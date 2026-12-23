"""在工作线程结果表的锁内决定本次提交实际能接收的纹理。"""


def adapt(name, s, once):
    decl = "void ready_textures(std::vector<Ref<Texture>>& out, size_t max)"
    if name == "nvn_replay.cpp":
        s = once(s, "texprep::ready_textures(ready, max_pre_n);",
                 "texprep::ready_textures(ready, max_pre_n, max_pre_bytes);")
        # 预算已在取出时执行，禁止在已打标的批次中途退出。
        s = once(s, "                uint64_t bytes = 0;\n                for (const Ref<Texture>& rt : ready)",
                 "                for (const Ref<Texture>& rt : ready)")
        s = once(s, "                    if (n > 0 && bytes + t->storage_size > max_pre_bytes) break;\n", "")
        return once(s, "                    bytes += t->storage_size;\n", "")
    s = once(s, decl, decl[:-1] + ", uint64_t budget)")
    if name.endswith(".h"):
        return s
    s = '#include "upload_budget.hpp"\n' + s
    s = once(s, "    if (!g_state || !enabled()) return;\n    std::lock_guard<std::mutex> lk(S().mu);\n    for (auto& kv : S().map) {",
             """    if (!g_state || !enabled()) return;
    std::lock_guard<std::mutex> lk(S().mu);
    xc::ps5::UploadBudget slots{max,budget};
    for (auto& kv : S().map) {""")
    return once(s, "            e.offered = true;\n            out.push_back(e.keep);",
                """            if (!slots.take(e.keep->storage_size)) continue;
            out.push_back(e.keep);
            e.offered = true;""")
