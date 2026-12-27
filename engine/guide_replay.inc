// SPDX-License-Identifier: GPL-3.0-or-later
// 复用渲染线程的分配器和延迟销毁队列，避免保留来宾纹理视图。
struct GuideReplay {
    xc::ps5::GuidePipeline pipe;
    Img field;
    unsigned idle{},retry{};
    void shutdown() {
        xc::ps5::frame_guide={};
        if (field.img) device().destroy_image(field.img);
        pipe.destroy(device().device());
        *this={};
    }
    void capture(Frame& f,NetGpu& n,const extras::TaauPrepFrame& p,VkExtent2D in,
                 const float jitter[2],bool reset,bool inverted) {
        auto& guide=xc::ps5::frame_guide;
        guide.next=VK_NULL_HANDLE;
        if (!guide.wanted) {
            if (field.img && ++idle>=180) retire(field);
            return;
        }
        idle=0;
        if (reset || !p.depth || !p.motion || p.depth==p.color || p.motion==p.color ||
            !in.width || !in.height || !(p.mv_scale[0] && p.mv_scale[1])) return;
        if (retry) { --retry; return; }
        constexpr VkExtent2D size{1280,720};
        auto dev=device().device();
        if ((!pipe.shader && !pipe.create(dev)) ||
            !ensure(n,field,size,VK_FORMAT_R16G16B16A16_SFLOAT,"fg motion guide")) {
            retry=600;
            NXLOG_W("xc2.fg","motion guide unavailable; keep interpolated colour");
            return;
        }
        auto set=f.alloc_set(pipe.sets);
        if (!set) return;
        const bool flip=gpu::window_origin_mode()==NVN_WINDOW_ORIGIN_MODE_LOWER_LEFT;
        xc::ps5::GuideParams pc{{float(in.width),float(in.height)},
            {p.depth_base[0],p.depth_base[1]},{p.depth_ratio[0],p.depth_ratio[1]},
            {p.mv_base[0],p.mv_base[1]},{p.mv_ratio[0],p.mv_ratio[1]},
            {p.mv_scale[0],p.mv_scale[1]},{p.mv_offset[0],p.mv_offset[1]},
            {jitter[0],jitter[1]},uint32_t(inverted),uint32_t(flip)};
        // 同一图形队列，复用前等上一张生成图采样完毕。读取超分输入后再允许游戏覆盖。
        gpu::memory_barrier(f.cb);
        to_general(f,field);
        pipe.dispatch(dev,f.cb,set,size,p.depth,p.depth_layout,p.motion,p.motion_layout,field.img.view,pc);
        gpu::memory_barrier(f.cb);
        guide.next=field.img.view;
    }
};
GuideReplay guide_replay;
