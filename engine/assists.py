"""把上游实际加载的金手指接入手柄菜单，沿用模块版本和启用清单过滤。"""


def install(s, once):
    s = '#include "builtin.hpp"\n#include "nxrt/memory.h"\n' + s
    anchor = "    xc2::party::arm_301(main_base);"
    return once(s, anchor, anchor + """
    if (retail_301 && main_base==0x7100000000ULL) {
        namespace bi=xc::builtin;
        auto handler=[](Ctx* c,uint64_t address,void*) {
            xc::builtin::apply(xc::builtin::session,address-0x7100000000ULL,c->x,
                [](uint64_t a,uint64_t n){return nxrt::mem::is_mapped(a,n);});
        };
        const auto money=nxrt::hook_add_inline(main_base+bi::money_site,handler);
        const auto exp=nxrt::hook_add_inline(main_base+bi::exp_site,handler);
        const auto hp=nxrt::hook_add_inline(main_base+bi::hp_site,handler);
        const auto trust=nxrt::hook_add_inline(main_base+bi::trust_site,handler);
        const auto wp=nxrt::hook_add_inline(main_base+bi::wp_site,handler);
        const auto pickup=nxrt::hook_add_inline(main_base+bi::pickup_site,handler);
        const unsigned bound=unsigned(bool(money))+unsigned(bool(exp))+unsigned(bool(hp))+
            unsigned(bool(trust))+unsigned(bool(wp))+unsigned(bool(pickup));
        bi::session.reset();
        bi::session.ready.store(bound==6,std::memory_order_release);
        NXLOG_I("assist","XC2 3.0.1 builtin hooks=%u/6 hp=off exp=1 money=1 trust=1 wp=1 pickup=1",bound);
    }""")


def controls(s, once):
    s = '#include "runtime_entries.hpp"\n' + s
    s = once(s, "    std::vector<CheatProgram> programs;", """    std::vector<CheatProgram> programs;
    std::set<size_t> paused;""")
    if s.count("    st.programs.clear();") != 4:
        raise ValueError("金手指生命周期已变化")
    s = s.replace("    st.programs.clear();", "    st.programs.clear();\n    st.paused.clear();")
    s = once(s, "    if (mods_str.empty()) return;", """    if (mods_str.empty()) {
        state().initialized=true;
        state().pending_config_load=false;
        return;
    }""")
    s = once(s, "    if (text_end == 0) text_end = st.nso_text_end;", """    if (text_end == 0) text_end = st.nso_text_end;
    if (bid.empty() || !text_end) {
        st.pending_config_load=false;
        NXLOG_W(kTag,"No verified main module for runtime cheats");
        return;
    }""")
    s = once(s, "    for (const auto& prog : st.programs) {", """    for (size_t i=0;i<st.programs.size();++i) {
        if (st.paused.count(i)) continue;
        const auto& prog=st.programs[i];""")
    s = once(s, "            load_from_config_locked(st.pending_main_base);\n        }",
             """            load_from_config_locked(st.pending_main_base);
        }
        if (st.programs.size()==st.paused.size()) return;""")
    return once(s, "size_t loaded_count() {", """
std::vector<RuntimeEntry> runtime_entries() {
    auto& st=state();
    std::lock_guard lock(st.mu);
    std::vector<RuntimeEntry> rows;
    for (const auto& p:st.programs)
        rows.push_back({p.mod_name,p.title,!st.paused.count(rows.size())});
    return rows;
}
bool set_running(size_t index,const RuntimeEntry& item) {
    auto& st=state();
    std::lock_guard lock(st.mu);
    if (index>=st.programs.size() || st.programs[index].mod_name!=item.mod ||
        st.programs[index].title!=item.title) return false;
    if (item.running) st.paused.erase(index);
    else st.paused.insert(index);
    return true;
}
size_t loaded_count() {""")
