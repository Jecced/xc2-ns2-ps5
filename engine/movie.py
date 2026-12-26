"""限制 4K 过场的预读，直接向客户端的输出池转换。"""


def terminate(s, once, section):
    # 使用同一个预打开的追加描述符，退出阶段的次生信号不能覆盖原始异常。
    s = '#include <new>\n#include <system_error>\n#include <ps5platform/heap.h>\n' + s
    s = once(s, 'g_ps5_crash_fd = open(crash_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);',
             'g_ps5_crash_fd = open(crash_path, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0644);')
    s = once(s, 'write(fd, "[xc3n2-ps5] SIG_ENTER\\n", 21)',
             'write(fd, "[xc2-ns2-ps5] SIG_ENTER\\n", sizeof("[xc2-ns2-ps5] SIG_ENTER\\n")-1)')
    return section(s, '    std::set_terminate([]() {', '        nxrt::log_flush();', r'''    std::set_terminate([]() {
        const int fd=g_ps5_crash_fd;
        if (fd>=0) {
            constexpr char marker[]="[xc2-ns2-ps5] std::terminate\n";
            (void)write(fd,marker,sizeof(marker)-1);
            const char* cause="no_active_exception";
            int code=0;
            if (auto e=std::current_exception()) {
                try { std::rethrow_exception(e); }
                catch (const std::bad_alloc&) { cause="bad_alloc"; }
                catch (const std::system_error& ex) { cause="system_error"; code=ex.code().value(); }
                catch (const std::out_of_range&) { cause="out_of_range"; }
                catch (const std::length_error&) { cause="length_error"; }
                catch (const std::exception&) { cause="std_exception"; }
                catch (...) { cause="other"; }
            }
            char msg[256];
            int n=std::snprintf(msg,sizeof msg,"exception=%s code=%d thread=%llu\n",cause,code,
                (unsigned long long)(uintptr_t)pthread_self());
            if (n>0 && size_t(n)<sizeof msg) (void)write(fd,msg,n);
            struct ps5_heap_stats heap{};
            ps5_heap_stats(&heap);
            n=std::snprintf(msg,sizeof msg,"heap_mib=%llu peak_mib=%llu segments=%u fallbacks=%llu\n",
                (unsigned long long)(heap.mapped_bytes>>20),(unsigned long long)(heap.peak_bytes>>20),
                heap.segments,(unsigned long long)heap.libc_fallbacks);
            if (n>0 && size_t(n)<sizeof msg) (void)write(fd,msg,n);
        }
''')


def video(s, once, section):
    s = '#include "movie_clock.hpp"\n' + s
    s = once(s, '    std::deque<Picture> ready;', '''    xc::ps5::MovieClock playback;
    std::deque<Picture> ready;''')
    s = once(s, '        Picture p = std::move(d.ready.front());', '''        int64_t now=0;
        if (d.codec==10) {
            const uint64_t ticks=nxrt::kernel::system_tick(),hz=nxrt::kernel::tick_hz();
            now=(ticks/hz)*1000000000ull+(ticks%hz)*1000000000ull/hz;
            d.playback.catch_up(d.ready,now);
        }
        Picture p = std::move(d.ready.front());''')
    s = once(s, '            s.ts = p.pts;', '''            s.ts=p.pts;
            if (d.codec==10 && !p.eos) {
                s.ts=d.playback.present(p.pts,now);
                if (d.playback.frames==2 || !(d.playback.frames%60))
                    NXLOG_I("vcodec","timeline %u frames=%u source_ms=%lld present_ms=%lld adjusted=%u late_peak_ms=%lld skipped=%u",
                        d.id,d.playback.frames,(long long)(p.pts/1000000),(long long)(s.ts/1000000),
                        d.playback.adjusted,(long long)(d.playback.late_peak/1000000),d.playback.skipped);
            }''')
    s = once(s, '        d->eos_queued = false;', '''        d->playback={};
        d->eos_queued = false;''')
    s = '#include "av1_queue.hpp"\n#include "movie_pool.hpp"\n#include "movie_budget.hpp"\n#include <ps5platform/heap.h>\n#include "temporal.hpp"\n#include "texture_pressure.hpp"\nextern "C" unsigned dav1d_cpu_flags;\n' + s
    s = once(s, 'void av1_close(Decoder& d) {', '''static void movie_memory(const Decoder& d,const char* stage) {
    if (!d.movie_session.large) return;
    struct ps5_heap_stats heap{};
    ps5_heap_stats(&heap);
    NXLOG_I("movie.mem","decoder=%u %s vamm_mib=%u heap_mib=%llu available_range_mib=%llu",
        d.id,stage,xc::ps5::vamm_mib.load(),(unsigned long long)(heap.mapped_bytes>>20),
        (unsigned long long)(xc::ps5::movie_available()>>20));
}
void av1_close(Decoder& d) {''')
    s = once(s, '    d->codec = codec;', '''    d->codec = codec;
    d->movie_session.large=codec==10 && uint64_t(w)*h>2560ull*1440;''')
    s = once(s, '    if (d.codec == 10 && d.pictures == 0) NXLOG_I(',
             '''    ++xc::ps5::av1_sessions;
    d.movie_session.open();
    movie_memory(d,"open");
    NXLOG_I("vcodec","dav1d SIMD flags=0x%x avx2=%d frame_delay=%d",dav1d_cpu_flags,
        int((dav1d_cpu_flags&8u)!=0),s.max_frame_delay);
    if (d.codec == 10 && d.pictures == 0) NXLOG_I(''')
    s = once(s, '    Dav1dContext* av1 = nullptr;', '''    xc::ps5::MovieSession movie_session;
    xc::ps5::MoviePool surfaces;
    Dav1dContext* av1 = nullptr;''')
    s = section(s, '    if (d.av1) dav1d_close(&d.av1);', 'bool av1_open(Decoder& d)', '''    if (!d.av1) return;
    dav1d_close(&d.av1);
    auto& pool=d.surfaces;
    pool.trim();
    NXLOG_I("vcodec","timeline end %u frames=%u source_ms=%lld present_ms=%lld adjusted=%u skipped=%u",
        d.id,d.playback.frames,(long long)(d.playback.last_source/1000000),(long long)(d.playback.last_out/1000000),
        d.playback.adjusted,d.playback.skipped);
    movie_memory(d,"close");
    d.movie_session.close();
    --xc::ps5::av1_sessions;
    NXLOG_I("vcodec", "decoder %u AV1 peak_kib=%zu surfaces=%zu busy=%zu remaining_kib=%zu heap_uses=%zu failures=%zu split=%zu",
        d.id,pool.peak>>10,pool.highest,pool.active,pool.mapped>>10,pool.fallbacks,pool.misses,pool.split);
}
''')
    s = once(s, '    s.max_frame_delay = 0;', '    d.surfaces.configure(s);')
    # 停止信号到达时解码可能已在锁外执行，等待结束后再清空最后一批图像。
    s = once(s, '            vpx_close(*d);', '            d->ready.clear();\n            vpx_close(*d);')
    s = once(s, '    if (worker.joinable()) worker.join();', '''    if (worker.joinable()) worker.join();
    ready.clear();
#if NXRT_HAVE_DAV1D
    av1_close(*this);
#endif''')
    s = once(s, '                if (dav1d_get_picture(d.av1, &pic) < 0) break;', '''                int status=dav1d_get_picture(d.av1,&pic);
                if (status<0) {
                    if (status!=DAV1D_ERR(EAGAIN)) note_error("decoder %u: get_picture failed: %d",d.id,status);
                    break;
                }''')
    s = once(s, 'struct Picture {', '''struct Picture {
    xc::ps5::MovieFrame frame;''')
    s = once(s, '                Dav1dPicture pic{};', '''                Picture p;
                auto& pic=p.frame.pic;''')
    s = section(s, '''                    Picture p;
                    p.w = static_cast<uint16_t>((pic.p.w''', '                    if (d.pictures++ == 0)', '''
                    if (pic.p.w<=0 || pic.p.h<=0 || pic.p.w>65534 || pic.p.h>65534) {
                        note_error("decoder %u: invalid frame dimensions",d.id);
                        continue;
                    }
                    p.w=static_cast<uint16_t>((pic.p.w+1)&~1);
                    p.h=static_cast<uint16_t>((pic.p.h+1)&~1);
                    p.pts=pic.m.timestamp;
                    if (!d.pictures) NXLOG_I("vcodec","direct NV12 output, startup watermark %zu",
                        xc::ps5::movie_ahead(p.w,p.h,kAheadStartup));
''')
    s = once(s, '                dav1d_picture_unref(&pic);', '')
    # 尺寸相同时直接写满已有缓冲区。不同尺寸仍保留原来的黑边、裁切和奇数补齐。
    anchor = '    image.assign(pw * ph + pw * ph / 2, 0);'
    s = once(s, anchor, '''    const auto& src=p.frame.pic;
    if (src.data[0] && pw && ph) {
        image.resize(pw*ph+pw*ph/2);
        const auto w=std::min<size_t>(pw,src.p.w), h=std::min<size_t>(ph,src.p.h);
        i420_to_nv12(image.data(),pw,ph,w,h,
            static_cast<const uint8_t*>(src.data[0]),src.stride[0],
            static_cast<const uint8_t*>(src.data[1]),src.stride[1],
            static_cast<const uint8_t*>(src.data[2]),src.stride[1]);
        if (pw>p.w || ph>p.h) {
            const auto cw=std::min<size_t>(pw,p.w),ch=std::min<size_t>(ph,p.h);
            for (size_t y=0;y<ph;++y) {
                const size_t x=y<ch?cw:0;
                if (x<pw) std::memset(image.data()+y*pw+x,16,pw-x);
            }
            for (size_t y=0;y<ph/2;++y) {
                const size_t x=y<ch/2?cw:0;
                if (x<pw) std::memset(image.data()+pw*ph+y*pw+x,128,pw-x);
            }
        }
        return;
    }
''' + anchor)
    return once(s, '            return d.ready.size() < ahead;', '''            if (d.codec==10 && !d.ready.empty()) {
                const auto& p=d.ready.front();
                return d.ready.size()<xc::ps5::movie_ahead(p.w,p.h,ahead);
            }
            return d.ready.size() < ahead;''')


def diagnostics(s, once, section):
    # 正式版不读回像素做摘要。保留解码器生命周期、片尾统计和所有警告与错误。
    s = section(s, "    // NXRT_FILM_HASH=1:", "    const size_t pw = p->w, ph = p->h;", "")
    s = section(s, """        {
            static std::atomic<uint32_t> n{0};
            const uint32_t k = n.fetch_add(1, std::memory_order_relaxed);
            if (k < 40) {""", """        {
            static std::atomic<uint32_t> n{0};
            if (n.fetch_add(1, std::memory_order_relaxed) < 8)""", "")
    s = once(s, 'config_get_bool("media", "movie_trace", true)', 'xc::ps5::detailed_log()')
    s = s.replace('NXLOG_I("vcodec",', 'XC_DETAIL_I("vcodec",')
    for prefix in ('"timeline end ', ' "decoder %u AV1 peak_kib=', ' "AV1 decoder %u created', ' "decoder %u finalized'):
        key = 'XC_DETAIL_I("vcodec",' + prefix
        s = once(s, key, 'NXLOG_I("vcodec",' + prefix)
    return '#include "detail_log.hpp"\n' + s


def audio(s, once, section):
    # 只处理本作 48 kHz 双声道过场的特定描述符，合法偏移、输入设备和不可读区间沿用原行为。
    s = '#include "movie_audio.hpp"\n' + s
    s = once(s, 'struct Entry {', '''struct Entry {
    bool movie_offset=false;''')
    s = once(s, '    const uint32_t channels_;', '''    const uint32_t channels_;
    const bool movie_stream_=xc::ps5::movie_audio_active.load(std::memory_order_acquire);
    uint64_t movie_fixed_=0, movie_unreadable_=0;''')
    s = section(s, '    const bool in_range = d.offset <= d.capacity', '    } else if (d.size) {', '''    const auto src=xc::ps5::movie_samples(dir_==Dir::Out,rate_,channels_,
        d.buffer,d.capacity,d.size,d.offset,
        movie_stream_ && xc::ps5::movie_audio_active.load(std::memory_order_acquire));
    if (src.addr && guest_readable(src.addr,src.corrected?d.capacity:d.size)) {
        e.samples=src.addr;
        e.movie_offset=src.corrected;
''')
    s = once(s, '    if (readable) std::memcpy(pcm.data(),', '''    // 仅音频线程累加。shutdown 已 join 才取汇总，避免每个包争用一把锁。
    if (!readable) ++movie_unreadable_;
    else if (e.movie_offset) {
        if (++movie_fixed_==1)
            NXLOG_I("audout","movie PCM offset corrected, %llu bytes at buffer start",
                static_cast<unsigned long long>(n));
    }
    if (readable) std::memcpy(pcm.data(),''')
    return once(s, '''    release_all_locked();
}

void Stream::halt()''', '''    release_all_locked();
    if (movie_fixed_ || movie_unreadable_) {
        NXLOG_I("audout","movie PCM corrected=%llu unreadable=%llu",
            static_cast<unsigned long long>(movie_fixed_),static_cast<unsigned long long>(movie_unreadable_));
        movie_fixed_=movie_unreadable_=0;
    }
}

void Stream::halt()''')


def output_pool(s, once, section):
    s = '#include "movie_image.hpp"\n#include "nxrt/memory.h"\n' + s
    s = once(s, 'std::vector<std::vector<uint8_t>> imgs;', 'std::vector<xc::ps5::MovieImage> imgs;')
    s = once(s, 'std::vector<uint8_t>& img(uint32_t i)', 'xc::ps5::MovieImage& img(uint32_t i)')
    s = once(s, 'std::vector<uint8_t>& image = pool.img(index);', 'auto& image = pool.img(index);')
    s = section(s, '    // The client hands us the memory its pool', '    film_range_note(mem, size);',
                '    // 仅复用经校验的单图输出池，读取仍经过游戏的原生交付路径。\n')
    s = once(s, '            std::vector<uint8_t>& im = p->img(i);', '''            auto& im=p->img(i);
            if (i==0 && p->w==3840 && p->h==2160) {
                const bool reuse=im.borrow(mem,size,p->w,p->h,p->format,count,g,pref,
                    [](uint64_t begin,uint64_t bytes) {
                        const uint64_t end=begin+bytes;
                        for (auto cur=begin;cur<end;) {
                            const auto v=nxrt::mem::vm_query(cur);
                            if (v.state!=nxrt::mem::kMemAlias || v.perm!=3 || v.addr>cur ||
                                v.size>UINT64_MAX-v.addr || v.addr+v.size<=cur) return false;
                            cur=v.addr+v.size;
                        }
                        return nxrt::mem::is_mapped(begin,bytes);
                    });
                NXLOG_I("movie.mem","NV12 output %s bytes=%zu",reuse?"shared":"private",n+n/2);
            }''')
    s = once(s, '    const std::vector<uint8_t>& nv12 = p->imgs[image_index];', '''    auto& source=p->imgs[image_index];
    source.protect(ydst,ysize);
    source.protect(uvdst,uvsize);
    const auto& nv12=source;''')
    return once(s, '    const std::vector<uint8_t>& nv12 = p->imgs[rgba_index];', '''    p->imgs[rgba_index].protect(dst,size);
    const auto& nv12=p->imgs[rgba_index];''')
