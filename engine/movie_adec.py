"""管理过场音频解码器、片尾通知和 Vorbis 解码状态的生存期。"""


def adapt(s, once, section):
    s = '#include "movie_audio.hpp"\n#include <memory>\n' + s
    s = once(s, 'uint64_t create_event, attach_event, get_int32,',
             'uint64_t create_event, attach_event, destroy_event, get_int32,')
    s = once(s, '        o.get_int32 = module_find_symbol(', '''        o.destroy_event = module_find_symbol("_ZN2nn2os18DestroySystemEventEPNS0_15SystemEventTypeE");
        o.get_int32 = module_find_symbol(''')
    s = once(s, '    services::ServiceEvent in_ready, out_ready;', '''    // 输出通知可能已被视频线程取出。事件关闭与最后一次通知需要互斥。
    std::mutex event_mu;
    bool events_closed=false, in_bound=false, out_bound=false;
    services::ServiceEvent in_ready, out_ready;''')
    s = once(s, '    bool vorbis_open = false;', '''    bool vorbis_open = false;
    ~AudioDecoder() {
        if (!vorbis_open) return;
        vorbis_block_clear(&vb);
        vorbis_dsp_clear(&vd);
        vorbis_comment_clear(&vc);
        vorbis_info_clear(&vi);
    }''')
    s = once(s, '''        return false;
    }
    d.vorbis_open = true;''', '''        if (!si) vorbis_dsp_clear(&d.vd);
        vorbis_comment_clear(&d.vc);
        vorbis_info_clear(&d.vi);
        return false;
    }
    d.vorbis_open = true;''')
    # 两个独立表会在 Finalize 后保留旧对象。所有查找和通知共用一个注册表，
    # 只在遍历时持表锁。取下的对象由手上还有引用的解码任务托管至实际完成。
    s = once(s, 'std::vector<AudioDecoder*> g_reg;', '''using AudioRef=std::shared_ptr<AudioDecoder>;
std::map<uint64_t,AudioRef> g_reg;''')
    s = section(s, 'std::mutex g_map_mu;', '    gcall(c, fns().create_event,', '''AudioRef adec_of(uint64_t self) {
    std::lock_guard lk(g_reg_mu);
    auto it=g_reg.find(self);
    return it==g_reg.end()?AudioRef{}:it->second;
}
AudioRef replace_adec(uint64_t self,AudioRef next) {
    std::lock_guard lk(g_reg_mu);
    auto it=g_reg.find(self);
    AudioRef old;
    if (it!=g_reg.end()) {
        old=std::move(it->second);
        if (next) it->second=std::move(next);
        else g_reg.erase(it);
    } else if (next) g_reg.emplace(self,std::move(next));
    xc::ps5::movie_audio_active.store(!g_reg.empty(),std::memory_order_release);
    return old;
}
bool attach_event(::Ctx* c, uint8_t* guest_ev, services::ServiceEvent& host) {
    if (!fns().attach_event || !fns().create_event) return false;
''')
    s = once(s, '    gcall(c, fns().attach_event, reinterpret_cast<uint64_t>(guest_ev), h, 1, 1);',
             '''    if (h) gcall(c, fns().attach_event, reinterpret_cast<uint64_t>(guest_ev), h, 1, 1);
    return true;''')
    s = once(s, 'void signal_output_ready(AudioDecoder& d) {', '''void signal_output_ready(AudioDecoder& d) {
    std::lock_guard lk(d.event_mu);
    if (d.events_closed) return;''')
    s = section(s, 'void adec_finalize(::Ctx* c) {', '        bool wake_in = false, wake_out = false;', '''void retire_adec(::Ctx* c,AudioRef d) {
    if (d) {
''')
    s = section(s, '        if (wake_out) signal_output_ready(*d);',
                '    // Initialize(void* workspace', '''        if (wake_out) signal_output_ready(*d);
        {
            std::lock_guard lk(d->event_mu);
            d->events_closed=true;
        }
        // 和视频解码器相同，在有效的游戏调用上下文中销毁已创建的系统事件。
        // 此处不持有注册表、音频队列或事件锁，不在析构函数里回调游戏。
        if (fns().destroy_event) {
            if (d->out_bound) gcall(c,fns().destroy_event,reinterpret_cast<uint64_t>(d->out_ev));
            if (d->in_bound) gcall(c,fns().destroy_event,reinterpret_cast<uint64_t>(d->in_ev));
        }
        NXLOG_I("movie.mem","audio decoder retired, pending_refs=%ld",long(d.use_count()-1));
    }
}
void adec_finalize(::Ctx* c) {
    retire_adec(c,replace_adec(A(0),{}));
    RET(0);
}

void adec_initialize(::Ctx* c) {
    if (!A(0)) { RET(0); return; }
    auto d=std::make_shared<AudioDecoder>();
''')
    s = section(s, '    attach_event(c, d->in_ev, d->in_ready);', '    NXLOG_I(kTag, "AudioDecoder: MIME', '''    d->in_bound=attach_event(c,d->in_ev,d->in_ready);
    d->out_bound=attach_event(c,d->out_ev,d->out_ready);
    retire_adec(c,replace_adec(A(0),d));
''')
    for old, new, count in [
        ('AudioDecoder* d = adec_of(', 'auto d = adec_of(', 12),
        ('adec_state_tick(d);', 'adec_state_tick(d.get());', 3),
        ('for (AudioDecoder* d : g_reg)', 'for (const auto& [key,d] : g_reg)', 2)
    ]:
        if s.count(old) != count:
            raise ValueError(f'过场音频入口数量已变 {old}')
        s = s.replace(old, new)
    s = once(s, 'std::vector<AudioDecoder*> to_signal;', 'std::vector<AudioRef> to_signal;')
    s = once(s, 'for (AudioDecoder* d : to_signal)', 'for (const auto& d : to_signal)')
    return once(s, 'void deliver_sound(AudioDecoder& d) {', '''void deliver_sound(AudioDecoder& d) {
    if (d.finalized) return;''')
