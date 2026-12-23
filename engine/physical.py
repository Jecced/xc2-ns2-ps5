"""为单次来宾映射保留增量，失败时按逆序撤销。"""


def transaction(s, once):
    start = s.index("void map_physical_memory(::Ctx* c)")
    end = s.index("void unmap_physical_memory(", start)
    fn = s[start:end]
    pivot = fn.index("    for (uint64_t g = addr", fn.index("if (mapped + want_bytes > lim)"))
    loop = fn[pivot:]
    error = "                svc_ret(c, kernel::kOutOfMemory);"
    if loop.count(error) != 2:
        raise ValueError("映射失败出口已变化")
    loop = loop.replace(error, "                rollback();\n" + error)
    loop = once(loop, "        if (add) mem::ww::forget", """        if (add) changes.push_back({g,it->second});
        if (add) mem::ww::forget""")
    loop = once(loop, "            mem::vm_set(a,", """            const auto bits = page_bits(g,a,a+n*mem::kPage);
            it->second |= bits;
            g_phys_pages += n;
            mem::vm_set(a,""")
    loop = once(loop, """        it->second = static_cast<uint16_t>(it->second | add);
        g_phys_pages += static_cast<uint64_t>(std::popcount(add));
""", "")
    return s[:start] + fn[:pivot] + """
    // 在 g_mu 内覆盖整个系统调用。保留本来就有的页，包括同块内不连续的页。
    struct PhysicalChange { uint64_t base; uint16_t before; };
    std::vector<PhysicalChange> changes;
    changes.reserve((end-1)/kGranule - addr/kGranule + 1);
    auto rollback = [&] {
        for (auto p=changes.rbegin();p!=changes.rend();++p) {
            const auto g=p->base;
            auto it=g_phys.find(g);
            const auto added=static_cast<uint16_t>(it->second & ~p->before);
            if (!p->before) {
                if (!VirtualFree(reinterpret_cast<void*>(g),0,MEM_RELEASE)) {
                    NXLOG_E(kTag,"physical rollback release failed %llx",U(g));
                    continue;
                }
                g_phys_pages-=std::popcount(added);
                g_phys.erase(it);
                if (added) mem::vm_set(g,kGranule,mem::kMemFree,0);
                continue;
            }
            for (uint64_t i=0;i<kGranulePages;++i) {
                if (!(added & (1u<<i))) continue;
                const auto page=g+i*mem::kPage;
                if (!VirtualFree(reinterpret_cast<void*>(page),mem::kPage,MEM_DECOMMIT)) {
                    NXLOG_E(kTag,"physical rollback decommit failed %llx",U(page));
                    continue;
                }
                it->second &= ~(1u<<i);
                --g_phys_pages;
                mem::vm_set(page,mem::kPage,mem::kMemFree,0);
            }
        }
    };
""" + loop + s[end:]
