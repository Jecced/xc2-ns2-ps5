// SPDX-License-Identifier: GPL-3.0-or-later
#include "package.hpp"
#include "readers.hpp"
#include "boot_cache.hpp"
#include "audio_pages.hpp"
#include "nup_index.hpp"
#include "nup_pages.hpp"
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>

namespace xc::pack {
namespace {
struct State {
    int fd=-1;
    std::string path,base;
    Index index;
    std::vector<std::shared_ptr<NupIndex>> maps;
    BootCache cache;
    std::unique_ptr<NupPages> hot;
    std::atomic<unsigned> slow{};
    std::atomic<const Entry*> voice{};
    AudioPages audio;
    std::unique_ptr<Readers> reader;
    ~State() { reader.reset(); if (fd>=0) close(fd); }
};
State& state() { static State s; return s; }
}
bool active() { return state().fd>=0; }
const std::string& source() { return state().path; }
const std::string& cache_base() { return state().base; }
const Index& catalog() { return state().index; }
bool read_metadata(std::vector<uint8_t>& out) {
    const auto& t=catalog();
    out.clear();
    if(!active() || !t.metadata_size || t.metadata_size>(2u<<20)) return false;
    out.resize(t.metadata_size);
    return fetch(state().fd,t.metadata_offset,out.data(),out.size());
}
static bool mount_at(const std::string& path,const std::string& prefix) {
    if (active()) return source()==path && cache_base()==prefix;
    int fd=open(path.c_str(),O_RDONLY);
    if (fd<0) return false;
    auto& s=state();
    if (!parse(fd,s.index)) { close(fd); return false; }
    s.path=path;
    s.base=prefix;
    if (nup_name(path)) {
        s.hot=std::make_unique<NupPages>(s.base+".pages-v1.cache");
        for (auto& [id,tree]:s.index.images) for (auto& [name,e]:tree) {
            const bool sound=!id && name.starts_with("sound/") && name.ends_with(".pck");
            if (e.codec!=1 || !e.tag || !(sound || name.ends_with(".ard")) || s.maps.size()>=10) continue;
            e.blocks=std::make_shared<NupIndex>(e,s.base);
            s.maps.push_back(e.blocks);
        }
    }
    s.reader=std::make_unique<Readers>(fd,s.base+".seek-"+std::to_string(getpid()),s.hot!=nullptr);
    s.fd=fd;
    return true;
}
bool mount(const std::string& path) { return mount_at(path,cache_prefix(path)); }
// 测试入口仅重定向派生缓存。原包路径必须保持不变，导航模块会再次用它查找映像。
bool mount_trial(const std::string& path,const std::string& dir) {
    return nup_name(path) && !dir.empty() && mount_at(path,dir+"/input.nup");
}
std::string addon(uint64_t id) {
    char suffix[24];
    std::snprintf(suffix,sizeof suffix,"#%016llx",static_cast<unsigned long long>(id));
    return source()+suffix;
}
const Tree* image(const std::string& path) {
    if (!active()) return nullptr;
    for (const auto& [id,tree]:catalog().images)
        if ((id?addon(id):source())==path) return &tree;
    return nullptr;
}
bool module(const std::string& name,std::vector<uint8_t>& out) {
    const auto& files=catalog().modules;
    auto i=files.find(name);
    if (i==files.end() || i->second.size>128u<<20) return false;
    out.resize(i->second.size);
    return state().reader->other.read(i->second,0,out.data(),out.size());
}
// 首次遍历归档不污染启动缓存与热点页。
bool read_linear(const Entry& e,uint64_t pos,void* out,size_t len) {
    return active() && state().reader->main.read(e,pos,out,len);
}
bool read_section(const Entry& e,Segment range,uint64_t pos,void* out,size_t len,
                  const std::atomic<unsigned>& stop) {
    return active() && state().reader->main.section(e,range,pos,out,len,stop);
}
bool read(const Tree& tree,const std::string& name,uint64_t offset,void* out,size_t n) {
    auto i=tree.find(name);
    if (i==tree.end()) return false;
    auto& e=i->second;
    auto& s=state();
    auto& reader=s.reader->select(&tree!=&s.index.images.at(0),name);
    if (&reader==&s.reader->voice && (name=="sound/jp.pck" || name=="sound/en.pck"))
        s.voice.store(&e,std::memory_order_relaxed);
    if ((&reader==&s.reader->audio || &reader==&s.reader->effects) &&
        s.audio.copy(e,offset,out,n)) return true;
    return reader.grouped(e,offset,out,n,&s.cache,s.hot.get());
}
bool load_audio_pages() {
    return state().audio.load(catalog(),cache_base()+".audio-v2.cache");
}
unsigned audio_page_hits() { return state().audio.hits(); }
IndexPlan::IndexPlan() {
    if (!state().hot) return;
    for (auto& [id,tree]:catalog().images) for (auto& [name,e]:tree) {
        if (!e.blocks) continue;
        if (e.blocks->bytes()==e.size) { ++reused; continue; }
        bool main=!id && name=="bf2.ard";
        const char* label=main?"主世界":name.ends_with(".ard")?"追加内容":
            name.starts_with("sound/music")?"背景音乐":
            name=="sound/se.pck" || name=="sound/system.pck"?"环境音效":"角色语音";
        jobs.push_back({&e,label,main});
        total+=e.size;
    }
}
void IndexPlan::run() noexcept {
    try {
        for (size_t i=0;i<jobs.size();++i) {
            const auto& j=jobs[i];
            auto& lane=j.main?state().reader->main:state().reader->other;
            current=static_cast<unsigned>(i);
            if (stop || !lane.scan(*j.file,j.main,progress[i],stop)) break;
            // 独立读回刚发布的块表。写盘失败时不把内存进度误报为已持久化。
            NupIndex check(*j.file,cache_base());
            if (check.bytes()!=j.file->size) break;
            if (i+1==jobs.size()) ok=true;
        }
    } catch (...) { ok=false; }
    finished=true;
}
unsigned note_slow() { return ++state().slow; }
std::string read_stats() {
    auto& s=state();
    return "slow="+std::to_string(s.slow.load())+(s.hot?s.hot->stats():"")+
           " history_ref_mib="+std::to_string(s.reader->main.referenced_history()>>20)+
           " history_ram_mib="+std::to_string(s.reader->resident()>>20)+
           " history_disk_mib="+std::to_string(s.reader->spilled()>>20)+
           " sound_warm_mib="+std::to_string((s.reader->audio.warmed()+s.reader->effects.warmed()+
                                              s.reader->voice.warmed())>>20)+
           " allocation_retries="+std::to_string(s.reader->pressure());
}
const char* start_cache() {
    return state().cache.start(cache_base()+".boot-v1.cache",catalog().archive_id,state().hot!=nullptr);
}
bool needs_startup() { return state().cache.needs_initial(); }

// 3.0.1 零缓存实测慢读区间。只记录读取位置，内容来自当前挂载包。
// 与实际读路径共用 64 KiB 小读合并、分块直读和校验，跳过不存在的可选语音库。
bool prepare_startup(std::atomic<unsigned>& done,const std::atomic<unsigned>& stop) {
    struct Request { const char* name; uint64_t pos; size_t len; };
    constexpr Request requests[]={
        {"bf2.ard",57936544,48}, {"bf2.ard",452219568,524288},
        {"bf2.ard",4017086608,48}, {"bf2.ard",9678406320,109067},
        {"bf2.ard",9678515392,48}, {"bf2.ard",9953623568,48},
        {"bf2.ard",15070358752,286024},
        {"sound/se.pck",119914252,16384}, {"sound/se.pck",157733373,16384},
        {"sound/se.pck",287750840,16384}, {"sound/jp.pck",137527964,16384}
    };
    static_assert(std::size(requests)==startup_count);
    auto& s=state();
    const auto& tree=s.index.images.at(0);
    std::vector<uint8_t> buf(524288);
    for (auto r:requests) {
        if (stop) return false;
        auto it=tree.find(r.name);
        if (it!=tree.end() && !read(tree,r.name,r.pos,buf.data(),r.len)) return false;
        ++done;
    }
    return !stop && s.cache.checkpoint();
}

bool prepare_audio(std::atomic<unsigned>& done,const std::atomic<unsigned>& stop) {
    static_assert(std::size(audio_sites)==audio_count);
    auto& s=state();
    const auto& tree=s.index.images.at(0);
    const auto path=s.base+".audio-v2.cache";
    // 已有文件可能通过表头校验而数据损坏。先独立写入，再逐页校验后替换。
    const auto candidate=path+".build-"+std::to_string(getpid());
    if (access(candidate.c_str(),F_OK)==0 || errno!=ENOENT) return false;
    struct Cleanup {
        std::string file,partial;
        ~Cleanup() { unlink(partial.c_str()); unlink(file.c_str()); }
    } cleanup{candidate,candidate+".partial"};
    BootCache writer;
    if (std::strcmp(writer.start(candidate,s.index.archive_id),"recording")) return false;
    for (auto site:audio_sites) {
        if (stop) return false;
        auto it=tree.find(site.name);
        if (it==tree.end() || it->second.codec!=1 || !it->second.tag) return false;
        std::vector<uint8_t> data(site.bytes());
        auto& lane=s.reader->select(false,site.name);
        if (!lane.read(it->second,site.page(),data.data(),data.size())) return false;
        writer.remember(it->second,site.page(),data.data(),data.size());
        ++done;
    }
    if (stop || !writer.finish().saved) return false;
    return s.audio.load(s.index,candidate) && !std::rename(candidate.c_str(),path.c_str());
}
std::string finish_cache() {
    auto a=state().cache.finish();
    for (auto& m:state().maps) m->publish();
    auto& r=*state().reader;
    const auto reused=r.main.page_hits()+r.audio.page_hits()+r.addon.page_hits()+
                      r.other.page_hits()+r.voice.page_hits()+r.effects.page_hits();
    uint64_t indexed=0,reads=0,bytes=0;
    for (auto& m:state().maps) {
        indexed+=m->bytes(); reads+=m->hits(); bytes+=m->copied();
    }
    return "records="+std::to_string(a.records)+" bytes="+std::to_string(a.bytes)+
           " mapped_mib="+std::to_string(indexed>>20)+" raw_reads="+std::to_string(reads)+
           " raw_mib="+std::to_string(bytes>>20)+
           " hits="+std::to_string(a.hits)+" misses="+std::to_string(a.misses)+
           " bad="+std::to_string(a.bad)+" saved="+std::to_string(a.saved)+
           " page_hits="+std::to_string(reused)+" indexed_mib="+std::to_string(warmed()>>20)+
           " "+r.main.chunk_stats();
}
uint64_t history() { return active()?state().reader->history():0; }
bool warm_archive(bool later) {
    // 增强版首次访问约在 3830 MiB，允许读取器在此前台请求到达时提前让出。
    if (!active()) return false;
    auto& e=catalog().images.at(0).at("bf2.ard");
    if (warmed()==e.size) return false;
    // 命中时从缓存供给标题画面，后台利用空闲时间继续建立完整主归档的进程内定位表。
    const bool resume=state().cache.ready();
    // 只有完整块索引和两层持久缓存均可用时才把后台解码移到标题出画之后。
    // 未访问过的区域仍需要压缩流的历史窗口，不能省掉后台预热。
    const bool delay=resume && state().hot && state().hot->ready() &&
                     e.blocks && e.blocks->bytes()==e.size;
    if (delay!=later) return false;
    return state().reader->main.warm(e,resume?e.size:3840ull<<20,resume);
}
uint64_t warmed() { return active()?state().reader->main.warmed():0; }
// 仅由呈现线程每秒轮询。主归档结束后一次启动一个通道，复用前台解码器。
void warm_sound() {
    static unsigned next=0;
    static Reader* pending=nullptr;
    static uint64_t limit=0;
    auto& s=state();
    if (next>=3 || !active() || !s.hot || !s.reader->split) return;
    const auto& files=catalog().images.at(0);
    if (warmed()!=files.at("bf2.ard").size || (pending && pending->warmed()<limit)) return;
    const Entry* file=nullptr;
    Reader* lane=nullptr;
    if (next<2) {
        const auto it=files.find(next==0?"sound/se.pck":"sound/music.pck");
        if (it!=files.end()) file=&it->second;
        lane=next==0?&s.reader->effects:&s.reader->audio;
    } else {
        // 只为游戏实际访问的配音建表，文字语言不能推断语音选择。
        file=s.voice.load(std::memory_order_relaxed);
        if (!file) return;
        lane=&s.reader->voice;
    }
    ++next;
    if (file && file->blocks && file->blocks->bytes()==file->size &&
        lane->warm(*file,file->size,true)) {
        pending=lane;
        limit=file->size;
    }
}
}
