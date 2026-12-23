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
    s = once(s, "    bool offered = false;", "    uint8_t deferred = 0;\n    bool offered = false;")
    s = once(s, "            e2.offered = false;", "            e2.deferred = 0;\n            e2.offered = false;")
    # 注册和命令绑定共享准备过程。只在命令绑定时打标，不在录制热路径上取结果表锁。
    s = once(s, "void on_registered(Texture* t) {", """static void request_texture(Texture* t);
void on_registered(Texture* t) {""")
    s = once(s, "    on_bound(t);\n}\n\nvoid on_bound(Texture* t) {", """    request_texture(t);
}

constexpr uint8_t kDrawBound = 8;
void on_bound(Texture* t) {
    if (t && !(t->prep_flags.load(std::memory_order_relaxed) & kDrawBound))
        t->prep_flags.fetch_or(kDrawBound,std::memory_order_relaxed);
    request_texture(t);
}

static void request_texture(Texture* t) {""")
    # 仅重新允许下一次真实绑定发起准备，避免在淘汰循环内立即重建。
    s = once(s, "        drop_result(victim->second);", """        if (auto* tex=victim->second.keep.get()) {
            uint32_t previous=victim->second.job_gen | 0x80000000u;
            tex->prep_sched.compare_exchange_strong(previous,0u,std::memory_order_relaxed);
        }
        drop_result(victim->second);""")
    s = once(s, "    if (!g_state || !enabled()) return;\n    std::lock_guard<std::mutex> lk(S().mu);\n    for (auto& kv : S().map) {",
             """    if (!g_state || !enabled()) return;
    std::lock_guard<std::mutex> lk(S().mu);
    xc::ps5::UploadBudget slots{max,budget};
    for (auto& kv : S().map) {""")
    return once(s, """    for (auto& kv : S().map) {
        if (out.size() >= max) break;
        Entry& e = kv.second;
        if (e.st == Entry::Done && e.res && e.keep && !e.offered) {
            e.offered = true;
            out.push_back(e.keep);
        }
    }""", """    struct Pending { Entry* job; xc::ps5::UploadRank rank; };
    // 仅在锁内引用表项。先固定优先级，排序中不再读取跨线程更新的标志。
    static std::vector<Pending> pending;
    pending.clear();
    for (auto& kv : S().map) {
        Entry& e=kv.second;
        if (e.st!=Entry::Done || !e.res || !e.keep || e.offered) continue;
        auto* t=e.keep.get();
        if (t->destroyed.load() || t->prep_gen.load()!=e.job_gen) continue;
        bool bound=(t->prep_flags.load(std::memory_order_relaxed)&kDrawBound)!=0;
        pending.push_back({&e,{e.seq,e.deferred,bound,t->storage_size >= (1u<<20)}});
        if (e.deferred<255) ++e.deferred;
    }
    std::sort(pending.begin(),pending.end(),[](const Pending& a,const Pending& b){
        return a.rank.before(b.rank);
    });
    for (const auto& p : pending) {
        auto& e=*p.job;
        if (!slots.take(e.keep->storage_size)) continue;
        out.push_back(e.keep);
        e.offered=true;
        if (!slots.count || !slots.left) break;
    }
    pending.clear();""")
