"""让标题现有的模块加载器和 RomFS 布局共用原包索引。"""


def apply(path, s, once, section):
    name = path.name
    if name == "xc2_boot.cpp":
        s = '#include "module_bind.hpp"\n#include "index_screen.hpp"\n' + s
        # 安装 NVN 时就会首次打开着色器目录。原包版在加载界面交接时安装，保留首启预热进度。
        anchor = '        if (!nxrt::nvn::install_backend(bd))'
        s = once(s, anchor, '''
        if (auto* session=xc::boot::local_session) {
            bool installed=false;
            auto abort_setup=[&](int rc) {
                NXLOG_E("package","initialization stopped code=%d",rc);
                nxrt::log_flush();
                if(installed) nxrt::nvn::shutdown_backend();
                nxrt::play::stop();
                gfx_renderer.reset();
                gfx_device.reset();
                if(!headless) nxrt::platform::shutdown();
                nxrt::shutdown();
                return rc;
            };
            if(headless || !xc::pack::active() || !xc::pack::nup_name(exefs)) return abort_setup(4);
            nxrt::play::StartOptions early;
            early.device=gfx_device.get();
            early.renderer=gfx_renderer.get();
            early.window=early.overlay=true;
            early.external_frame_boundary=nxrt::config_get_bool("xc2","frame_boundary",true);
            if(!nxrt::play::start(early)) return abort_setup(5);
            // 原包任务全部交接后、加载画面淡出前，在主线程安装一次后端。
            auto start_backend=[&] {
                if(!g_modules || g_module_count!=7 || session->shaderDirectory->empty()) return false;
                for(const auto& m:module_table()) if(!m.file || !m.nx || !m.abi) return false;
                nxrt::config_set("nvn","shader_cache",(*session->shaderDirectory+"/spirv").c_str());
                // 管线预热键仅按原指令编号索引，无法区分不同生成器的描述符及程序。
                // 两份缓存随当前有效着色器目录切换，保留用户显式关闭磁盘缓存的选择。
                for (const char* key: {"pipeline_keys","pipeline_cache"}) {
                    if (!nxrt::config_get_str("nvn",key,key).empty())
                        nxrt::config_set("nvn",key,(*session->shaderDirectory+"/"+key+".bin").c_str());
                }
                programs_file=*session->shaderDirectory+"/programs.bin";
                NXLOG_I("package","native modules=%d shader directory ready",g_module_count);
                installed=nxrt::nvn::install_backend(bd);
                return installed;
            };
            if(!xc::loading::prepare(*gfx_renderer,xc_audio_missing,nxrt::config_get_bool("fs","full_index",true),
                                     start_backend) || !installed) return abort_setup(6);
        } else ''' + anchor.lstrip())
        # 原包路径已在加载界面完成部件编译，避免旧配置再次触发上游独立准备。
        anchor = 'if (!headless && nxrt::config_get_bool("nvn", "auto_prepare", true)) {'
        s = once(s, anchor, anchor.replace('!headless', '!xc::boot::local_session && !headless'))
        anchor = '        nxrt::play::start(po);'
        s = once(s, anchor, '''
        if (!xc::boot::local_session) {
            nxrt::play::start(po);
            if (!headless && xc::pack::nup_name(exefs) && nxrt::config_get_bool("fs","full_index",true))
                xc::loading::prepare(*gfx_renderer,xc_audio_missing);
        }''')
        anchor = '                xc2::prompts::tick();'
        s = once(s, anchor, anchor + '''
                static unsigned boot_ticks=0;
                if (xc::pack::active() && boot_ticks<2700 && ++boot_ticks==2700)
                    NXLOG_I("package","startup cache %s",xc::pack::finish_cache().c_str());''')
        anchor = '                    NXLOG_I("package","startup cache %s",xc::pack::finish_cache().c_str());'
        s = once(s, anchor, anchor + '''
                static unsigned audio_mask=0;
                auto mask=xc::pack::audio_page_hits();
                if (mask!=audio_mask) {
                    audio_mask=mask;
                    NXLOG_I("package","audio pages hit_mask=%u",mask);
                }
                static unsigned index_ticks=0;
                if (index_ticks==60 && nxrt::config_get_bool("fs","archive_warmup",true) &&
                    xc::pack::warm_archive(true))
                    NXLOG_I("package","deferred archive warmup started");
                static const bool sound_warm=nxrt::config_get_bool("fs","archive_warmup",true) &&
                    nxrt::config_get_bool("fs","sound_warmup",true);
                if (sound_warm && index_ticks>=120 && index_ticks%60==0) xc::pack::warm_sound();
                if (xc::pack::active() && ++index_ticks%600==0) {
                    NXLOG_I("package","read stats %s",xc::pack::read_stats().c_str());
                    if (index_ticks<=3600)
                        NXLOG_I("package","background archive indexed=%llu MiB",
                            (unsigned long long)(xc::pack::warmed()>>20));
                }''')
        anchor = '    const uint64_t main_base = module_base("main");'
        s = once(s, anchor, anchor + '''
    if (xc::pack::active() && nxrt::config_get_bool("fs","archive_warmup",true) && xc::pack::warm_archive())
        NXLOG_I("package","background archive warmup started");''')
        anchor = '    if (!nxrt::init(opt)) die("runtime start-up failed (address-space layout)");'
        s = once(s, anchor, anchor + '''
    bool xc_audio_missing=false;
    if (xc::pack::nup_name(exefs) || exefs.ends_with(".xc2pack")) {
        if (!xc::pack::mount(exefs)) die("invalid XC2 Program 1 package");
        const bool pages=nxrt::config_get_bool("fs","audio_pages",true);
        xc_audio_missing=pages && !xc::pack::load_audio_pages();
        NXLOG_I("package","audio pages %s",!pages?"disabled":xc_audio_missing?"fallback":"ready");
        const auto& cat=xc::pack::catalog();
        if (nxrt::config_get_bool("fs","startup_cache",true))
            NXLOG_I("package","startup cache %s",xc::pack::start_cache());
        NXLOG_I("package","%s direct: modules=%zu images=%zu base=%zu no directory fallback",
                cat.images.at(0).at("bf2.ard").chunks?"XC2Pack":"NUP",
                cat.modules.size(),cat.images.size(),cat.images.at(0).size());
    } else if (nxrt::config_get_bool("fs","require_nup",false)) die("XC2 3.0.1 NUP required");''')
        s = once(s, "if (!file_exists(path))", "if (!xc::pack::active() && !file_exists(path))")
        s = once(s, "nxrt::Module *m = nxrt::module_load_nso_file(path.c_str(), lo, &err);", '''
        nxrt::Module *m=nullptr;
        if (xc::pack::active()) {
            std::vector<uint8_t> bytes;
            if (!xc::pack::module(g.file,bytes) || !xc::boot::compatible(g.nx->index,bytes)) die("NUP module read failed: %s",g.file);
            m=nxrt::module_load_nso_memory(bytes.data(),bytes.size(),lo,&err);
        } else m=nxrt::module_load_nso_file(path.c_str(),lo,&err);'''.lstrip())
        s = once(s, "const nxrt::RegResult r = nxrt::nxmodule_register(m, g.nx, *g.abi);", """
        static std::array<xc::boot::Module,7> dynamic_modules;
        if(g.nx->index>=dynamic_modules.size() ||
           !dynamic_modules[g.nx->index].bind(*g.nx,m->symbols()))
            die("XC2 dynamic symbol mismatch: %s",g.file);
        auto& current=dynamic_modules[g.nx->index].nx;
        NXLOG_I("boot","module %s symbols=%d source=image",g.file,current.nsyms);
        const nxrt::RegResult r=nxrt::nxmodule_register(m,&current,*g.abi);""")
    elif name == "unwind.cpp" and path.parent.name == "eh":
        s = '#include "native_session.hpp"\n' + s
        s = once(s, "    for (int i = 0; i < row->nsaved; i++) {", """    const Frame previous=*fr;
    for (int i = 0; i < row->nsaved; i++) {""")
        return once(s, "    fr->sp = cfa;", """    if(auto* session=xc::boot::local_session) {
        if(!session->unwind(session->owner,fi.mod->index,eh->rows,uint32_t(row-eh->rows),cfa,previous.x,fr->x))
            return false;
    }
    fr->sp = cfa;""")
    elif name == "nso.cpp" and path.parent.name=="loader":
        key = 'Module* module_load_nso_memory('
        return once(s,key,"""bool xc_lz4(const uint8_t* src,size_t len,uint8_t* dst,size_t n) {
    return lz4_block_decode(src,len,dst,n);
}
""" + key)
    elif name == "tex_patch.h":
        s = once(s, "namespace nxrt::gfx {", "namespace xc::prompt { struct Signature; }\nnamespace nxrt::gfx {")
        s = once(s, "struct TexContentMatch {", """struct TexContentMatch {
    const xc::prompt::Signature* fingerprint = nullptr;""")
        return once(s, "std::vector<uint32_t> texture_find_by_content(", """
std::vector<std::vector<uint32_t>> find_prompt_atlases(const TexContentMatch*, size_t, const std::vector<uint32_t>&);
std::vector<uint32_t> texture_find_by_content(""")
    elif name in ("nvn_core.h", "nvn_texture_registry.cpp"):
        decl = "std::vector<Ref<Texture>> texture_registry_collect(bool (*pred)(const Texture& t, void* user), void* user)"
        if name == "nvn_core.h":
            return once(s,decl,decl[:-1]+", bool prompts_only=false)")
        # 两张表共用同一把锁、地址排序和生命周期。副表不持有额外引用，也不缓存内容判定。
        s = once(s, "std::multimap<uint64_t, Texture*> g_by_start;",
                 "std::multimap<uint64_t, Texture*> g_prompt_by_start;\nstd::multimap<uint64_t, Texture*> g_by_start;")
        add = "    g_by_start.emplace(reinterpret_cast<uint64_t>(t->mem), t);"
        s = once(s,add,add+"""
    if (xc::prompt::indexed(t->b.width,t->b.height))
        g_prompt_by_start.emplace(reinterpret_cast<uint64_t>(t->mem), t);""")
        s = once(s,"if (it->second == t) { g_by_start.erase(it); break; }","""if (it->second == t) {
            auto range=g_prompt_by_start.equal_range(it->first);
            for (auto p=range.first;p!=range.second;++p)
                if (p->second==t) { g_prompt_by_start.erase(p); break; }
            g_by_start.erase(it);
            break;
        }""")
        start = s.index(decl)
        loop = "for (auto& kv : g_by_start)"
        cut = s.index(loop,start)
        s = once(s,s[start:cut+len(loop)],decl[:-1]+", bool prompts_only)"+s[start+len(decl):cut]+
                 "for (auto& kv : (prompts_only ? g_prompt_by_start : g_by_start))")
        return '#include "prompt_batch.hpp"\n' + s
    elif name == "nvn_tex_patch.cpp":
        s = once(s, "if (!m.data || !m.size) return out;",
                 "if ((!m.data && !m.fingerprint) || !m.size) return out;")
        s = once(s, "std::memcmp(t->mem, m.data, m.size) == 0",
                 "(m.fingerprint ? m.fingerprint->matches(t->mem, m.size) : std::memcmp(t->mem, m.data, m.size) == 0)")
        s = once(s, "std::vector<uint32_t> texture_find_by_content(", """
// 仅收集尺寸相符的活纹理，内容比较放在注册表锁外。引用不跨帧。
std::vector<std::vector<uint32_t>> find_prompt_atlases(const TexContentMatch* queries, size_t count,
                                                       const std::vector<uint32_t>& skip) {
    xc::prompt::Batch<TexContentMatch> scan(queries,count,skip);
    auto pred=[](const Texture& t,void* arg) {
        auto& batch=*static_cast<decltype(scan)*>(arg);
        return block4(t) && batch.candidate(t.id,t.b.width,t.b.height,std::max(t.layers,1u));
    };
    for (const Ref<Texture>& ref:nvn::be::texture_registry_collect(pred,&scan,scan.can_use_index())) {
        auto* t=ref.get();
        if (block4(*t)) scan.match(t->id,t->b.width,t->b.height,std::max(t->layers,1u),
                                  t->fmt->nvn,t->mem,t->storage_size);
    }
    return std::move(scan.results);
}

std::vector<uint32_t> texture_find_by_content(""")
        return '#include "prompt_batch.hpp"\n#include "prompt_cache.hpp"\n' + s
    elif name == "xc2_prompts.cpp":
        s = once(s, "struct PromptState {", """struct PromptState {
    xc::prompt::Features features{};
    bool cached=false;""")
        s = once(s, "    ++s.sig_attempts;", """    ++s.sig_attempts;
    static_assert(kSingleAtlasCount==4 && kPushSlotCount==8);
    const bool packaged=xc::pack::active();
    const auto cache=packaged ? xc::pack::cache_base()+".prompts-v1.cache" : std::string{};
    if (packaged && s.sig_attempts==1) {
        if (xc::prompt::load(cache,xc::pack::catalog().archive_id,s.features)) {
            for (auto& sig:s.sigs) sig.loaded=true;
            s.push_sigs_loaded=s.cached=true;
            NXLOG_I(kTag, "prompt cache hit: 5 atlases, 12 signatures");
            return;
        }
        NXLOG_I(kTag, "prompt cache miss: reading original atlases");
    }""")
        s = once(s, "    if (ok > 0 || s.sig_attempts >= 5) {", """    if (packaged && ok==kSingleAtlasCount+1) {
        for (int i=0;i<kSingleAtlasCount;++i) {
            const auto& v=s.sigs[i].prefix;
            s.features[i]=xc::prompt::identify(v.data(),v.size());
        }
        for (int i=0;i<kPushSlotCount;++i) {
            const auto& v=s.push_prefix[i];
            s.features[kSingleAtlasCount+i]=xc::prompt::identify(v.data(),v.size());
        }
        if (xc::prompt::save(cache,xc::pack::catalog().archive_id,s.features))
            NXLOG_I(kTag, "prompt cache saved: 12 signatures");
        else NXLOG_W(kTag, "prompt cache unavailable, using original atlas prefixes");
    }
    if (ok > 0 || s.sig_attempts >= 5) {""")
        s = once(s, "            m.size = s.sigs[k].prefix.size();", """            m.size = s.sigs[k].match_bytes;
            if (s.cached) m.fingerprint=&s.features[k];""")
        s = once(s, "                m.size = s.push_prefix[slot].size();", """                m.size = xc::prompt::push_length;
                if (s.cached) m.fingerprint=&s.features[kSingleAtlasCount+slot];""")
        s = once(s, "constexpr size_t kPushMatchBytes = 16384;",
                 "constexpr size_t kPushMatchBytes = xc::prompt::push_length;")
        # 保持主图集、QTE 图集优先级。成功取到原图后才排除同一个纹理 ID。
        begin = s.index("        for (int k = 0; k < kSingleAtlasCount; ++k) {", s.index("s.scan_countdown = 30;"))
        match = "for (uint32_t id : nxrt::gfx::texture_find_by_content(m, &skip)) {"
        a = s.index(match, begin)
        b = s.index("        if (s.push_sigs_loaded) {", a)
        c = s.index(match, b)
        end = s.index("    } else {\n        --s.scan_countdown;", c)
        data = s[begin:a].replace("nxrt::gfx::TexContentMatch m{};", "auto& m=queries[k];")
        push = s[b:c].replace("nxrt::gfx::TexContentMatch m{};", "auto& m=queries[kSingleAtlasCount+slot];")
        batch = """        nxrt::gfx::TexContentMatch queries[kSingleAtlasCount+kPushSlotCount]{};
""" + data.rstrip() + "\n        }\n" + push.rstrip() + """
            }
        }
        auto hits=nxrt::gfx::find_prompt_atlases(queries,kSingleAtlasCount+kPushSlotCount,skip);
        for (int k=0;k<kSingleAtlasCount;++k) {
            for (uint32_t id:hits[k]) {
                if (std::find(skip.begin(),skip.end(),id)!=skip.end()) continue;""" + s[a+len(match):b] + """
        if (s.push_sigs_loaded) {
            for (int slot=0;slot<kPushSlotCount;++slot) {
                for (uint32_t id:hits[kSingleAtlasCount+slot]) {
                    if (std::find(skip.begin(),skip.end(),id)!=skip.end()) continue;""" + s[c+len(match):end]
        s = once(s,s[begin:end],batch)
        return '#include "package.hpp"\n#include "prompt_cache.hpp"\n' + s
    elif name in ("xc2_nav_mesh.cpp", "xc2_toon_grad.cpp"):
        if name == "xc2_nav_mesh.cpp":
            s = once(s, "#define MINIZ_NO_DEFLATE_APIS", "// 同一份 miniz 同时用于生成 PNG 图标。")
        # 这两处使用流迭代器、末尾定位和 64 位绝对定位，不经过游戏文件服务。
        patterns = ("f(arh_path,", "ard(arh.ard_path,", "ard(ard_path,") if name == "xc2_nav_mesh.cpp" else (
            "f(path,", "f(ard_path,", "(ard,")
        for token in patterns:
            s = once(s, "std::ifstream" + ("" if token.startswith("(") else " ") + token,
                     "xc::pack::ArchiveInput" + ("" if token.startswith("(") else " ") + token)
        return '#include "archive_input.hpp"\n' + s
    elif name == "xc2_nav_overlay.cpp":
        s = once(s, 'const std::string romfs = nxrt::config_get_str("fs", "romfs", "game/romfs");',
                 'const std::string romfs = xc::pack::active() ? xc::pack::source() : nxrt::config_get_str("fs", "romfs", "game/romfs");')
    elif name == "xc3n2_stubs_ps5.cpp":
        anchor = "    for (const char *r : kRoots) {"
        s = '#include "app_layout.hpp"\n' + s
        s = once(s, 'static const char *xc3n2_ps5_resolve_writable_root(void) {',
            '''extern "C" __attribute__((weak,noinline)) bool xc2_native_nup_only() {return false;}
static const char *xc3n2_ps5_resolve_writable_root(void) {''')
        s = once(s, '    if (access("/app0/game/program/1/exefs/main", F_OK) == 0 ||',
            '''    const bool original=xc2_native_nup_only();
    if (!original && (access("/app0/game/program/1/exefs/main", F_OK) == 0 ||''')
        s = once(s, 'access("/app0/game/exefs/main", F_OK) == 0) {',
                    'access("/app0/game/exefs/main", F_OK) == 0)) {')
        s = section(s, "static void xc3n2_ps5_seed_file_if_missing(", "__attribute__((constructor(101)))", "")
        s = once(s, 'open("/data/xc2-ns2-ps5/logs/ps5_crash.log",',
                 'open("/data/homebrew/PPSA89202/logs/ps5_crash.log",')
        s = once(s, '    ::mkdir("/data/xc2-ns2-ps5", 0777);', '''    if (!std::strcmp(wroot,xc::storage::app)) {
        if(!xc::storage::prepare(wroot,xc::storage::legacy,"/app0/xc2ns2.ini")) {
            (void)sceKernelDebugOutText(0,"XC2: missing NUP or incomplete user data migration, launch stopped\\n");
            _exit(4);
        }
    }''')
        s = once(s, 'std::snprintf(ini_path, sizeof(ini_path), "%s/xc2ns2.ini", wroot);',
                 'std::snprintf(ini_path, sizeof(ini_path), "%s", xc::storage::config(wroot).c_str());')
        s = once(s, 'xc3n2_ps5_seed_file_if_missing("/app0/xc2ns2.ini", ini_path);',
                 'if (std::strcmp(wroot,xc::storage::app)) (void)xc::host::seed_config("/app0/xc2ns2.ini", ini_path);')
        return once(s, anchor, '''    if (original) {
        const auto* r=xc::storage::choose_root(xc::host::original_root(kRoots,xc::storage::legacy));
        std::snprintf(g_wroot,sizeof g_wroot,"%s",r);
        return g_wroot;
    }
    for (const char *r : kRoots) {
        if (!xc::host::package_path(r,false).empty()) {
            std::snprintf(g_wroot,sizeof g_wroot,"%s",r);
            return g_wroot;
        }
    }
''' + anchor)
    elif path.parent.name != "services":
        return s
    elif name == "common.cpp":
        s = once(s,'std::string romfs_dir() { return config_get_str(',
                 'std::string romfs_dir() { if (xc::pack::active()) return xc::pack::source(); return config_get_str(')
    elif name == "fs.cpp":
        s = once(s,'std::string dir = base + "/romfs";',
                 'std::string dir = xc::pack::active() ? xc::pack::addon(id) : base + "/romfs";')
        s = once(s,'        // Some dumps keep', '''        if (xc::pack::active()) {
            NXLOG_W("package","add-on unavailable: %s",name.c_str());
            cache[id]=nullptr;
            return nullptr;
        }
        // Some dumps keep''')
        s = once(s,"if (nup::is_nup(romfs_dir()))", "if (xc::pack::active() || nup::is_nup(romfs_dir()))")
    elif name == "misc.cpp":
        s = once(s,"    const std::string dir = aoc_romfs_dir();",
                 "    const std::string dir = xc::pack::active() ? xc::pack::source() : aoc_romfs_dir();")
        s = once(s,"    } else {\n        const std::filesystem::path dir_path = aoc_path_from_str(dir);",
                 '''    } else if (xc::pack::active()) {
        for (const auto& pair:xc::pack::catalog().images) {
            if (!pair.first) continue;
            const int index=aoc_index_of_id(pair.first);
            if (index>=0 && !aoc_is_incompatible_pack(pid,index)) v.push_back(index);
        }
    } else {
        const std::filesystem::path dir_path = aoc_path_from_str(dir);''')
    elif name == "fs_romfs.cpp":
        s = '#include "event_text.hpp"\n#include <atomic>\n#include <chrono>\n' + s
        # 沿用上游目录排序和镜像合成，文件路径保持相对，只有实际读取时才解释压缩跨度。
        s = once(s, "struct Layout {", "struct Layout {\n    const xc::pack::Tree* package=nullptr;")
        s = once(s, "    const bool packaged = nup::is_nup(host_dir);", '''
    L.package=xc::pack::image(host_dir);
    if (xc::pack::active() && !L.package) {
        if (err) *err="missing NUP image";
        return false;
    }
    const bool packaged = L.package || nup::is_nup(host_dir);''')
        s = once(s,"    if (!nup::open(nup_path, c, &msg)) return false;",'''
    if (const auto* tree=xc::pack::image(nup_path)) {
        c.romfs.reserve(tree->size());
        for (const auto& [key,entry]:*tree) c.romfs.push_back({key,entry.size,0});
    } else if (!nup::open(nup_path, c, &msg)) return false;''')
        s = once(s,"        std::shared_ptr<HandleBox> box = acquire(idx);",'''
        if (l.package) {
            const mem::ww::OsWriteScope ws(out,n);
            const auto& key=l.files[idx].path;
            const auto begin=std::chrono::steady_clock::now();
            const bool ok=xc::pack::read(*l.package,key.substr(1),ofs,out,n);
            const auto us=std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now()-begin).count();
            const auto ms=us/1000;
            if (ok) {
                using xc::ps5::EventRead;
                const auto kind=xc::ps5::event_read(key,ofs,out,n);
                if (kind!=EventRead::none) {
                    static std::atomic<unsigned> notes{};
                    if (notes.fetch_add(1,std::memory_order_relaxed)<128) {
                        if (kind==EventRead::chinese)
                            NXLOG_I("xc2.event","text range read event=bf01220100 locale=cn rows=4");
                        else
                            NXLOG_I("xc2.event","%s read %s",kind==EventRead::movie?"movie":"speech",key.c_str());
                    }
                }
            }
            static const bool trace=nxrt::config_get_bool("ps5","bench_enabled",false);
            if (trace) {
                // 每个来宾线程独立汇总，避免在高频读取路径加锁或逐笔写日志。
                struct Batch {
                    std::chrono::steady_clock::time_point start{};
                    uint64_t count{},bytes{},total{},peak{},pos{},size{};
                    const char* type="";
                };
                static thread_local Batch batch;
                if (!batch.count) batch.start=begin;
                ++batch.count;
                batch.bytes+=n;
                batch.total+=us;
                if (uint64_t(us)>=batch.peak) {
                    batch.peak=us; batch.pos=ofs; batch.size=n;
                    batch.type=key=="/bf2.ard"?"main":key.ends_with(".ard")?"addon":key.ends_with(".pck")?"audio":"other";
                }
                const auto span=std::chrono::duration_cast<std::chrono::microseconds>(begin-batch.start).count()+us;
                if (span>=25000 || us>=4000) {
                    if (batch.total>=1000)
                        NXLOG_I("package","io batch span=%llu calls=%llu bytes=%llu us=%llu peak=%llu type=%s pos=%llu size=%llu",
                            (unsigned long long)span,(unsigned long long)batch.count,(unsigned long long)batch.bytes,
                            (unsigned long long)batch.total,(unsigned long long)batch.peak,batch.type,
                            (unsigned long long)batch.pos,(unsigned long long)batch.size);
                    batch={};
                }
            }
            if (ms>=100) {
                if (xc::pack::note_slow()<=128)
                    NXLOG_I("package","slow read %s offset=%llu MiB size=%llu bytes time=%llu ms warmed=%llu MiB pos=%llu file=%s",
                        key=="/bf2.ard"?"main":key.ends_with(".ard")?"addon":key.ends_with(".pck")?"audio":"other",
                        (unsigned long long)(ofs>>20),(unsigned long long)n,(unsigned long long)ms,
                        (unsigned long long)(xc::pack::warmed()>>20),(unsigned long long)ofs,key.c_str());
            }
            static std::atomic<bool> reported{false};
            if (ok && !reported.exchange(true)) NXLOG_I("package","first RomFS read from package");
            if (!ok) NXLOG_E("package","read failed %s at %llu",key.c_str(),(unsigned long long)ofs);
            return ok;
        }
        std::shared_ptr<HandleBox> box = acquire(idx);''')
    else:
        return s
    return '#include "package.hpp"\n#include <atomic>\n' + s
