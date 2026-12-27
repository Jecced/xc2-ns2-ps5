// SPDX-License-Identifier: GPL-3.0-or-later
// 仅在面板发起对照时启用。每个槽由一次提交的完成回调归还，忙时跳过，不等 GPU。
struct SkyReadback {
    static constexpr unsigned slots=256, stride=512;
    gfx::Buffer buffer;
    std::atomic<bool> busy[slots]{};
    unsigned cursor{};
    unsigned scene_id{},restores{},loads{},frames{};
    xc::sky::Window window;
    struct Tag {
        unsigned frame{},ms{};
        const char* stage{};
        char hash[17]{};
        unsigned slot{};
    } pass;

    void note_scene(Texture* t,unsigned w,unsigned h) {
        if(scene_id!=t->id || ++frames%600==0) {
            NXLOG_I(kTag,"xc2.sky.scene: source=%u %ux%u restored=%u kept=%u",t->id,w,h,restores,loads);
            scene_id=t->id;
        }
    }
    void scene_begin(Texture* t,unsigned slot,bool restored) {
        if(restored) ++restores; else ++loads;
        if(restores+loads<=3 || (xc::sky::request.load(std::memory_order_relaxed) && window.in_phase<=2))
            NXLOG_I(kTag,"xc2.sky.begin: t=%u slot=%u colors=%u base=%d restored=%u kept=%u",
                    t->id,slot,P.ncolor,int(restored),restores,loads);
    }

    static bool supported(VkFormat fmt) {
        return fmt==VK_FORMAT_R16G16B16A16_SFLOAT || fmt==VK_FORMAT_R16_SFLOAT ||
               fmt==VK_FORMAT_B10G11R11_UFLOAT_PACK32 || fmt==VK_FORMAT_R32_SFLOAT ||
               fmt==VK_FORMAT_R8G8B8A8_UNORM || fmt==VK_FORMAT_B8G8R8A8_UNORM ||
               fmt==VK_FORMAT_R8G8B8A8_SRGB || fmt==VK_FORMAT_B8G8R8A8_SRGB ||
               fmt==VK_FORMAT_A2B10G10R10_UNORM_PACK32;
    }
    static void pixel(xc::sky::Stats& stats,unsigned side,VkFormat fmt,const uint8_t* p) {
        if(fmt==VK_FORMAT_R16G16B16A16_SFLOAT)
            return stats.add(side,xc::sky::half(p),xc::sky::half(p+2),xc::sky::half(p+4));
        if(fmt==VK_FORMAT_R16_SFLOAT || fmt==VK_FORMAT_R32_SFLOAT) {
            float y;
            if(fmt==VK_FORMAT_R16_SFLOAT) y=xc::sky::half(p);
            else std::memcpy(&y,p,sizeof y);
            return stats.add(side,y,y,y);
        }
        uint32_t v;
        std::memcpy(&v,p,sizeof v);
        if(fmt==VK_FORMAT_B10G11R11_UFLOAT_PACK32)
            return stats.add(side,xc::sky::unpack(v,6),xc::sky::unpack(v>>11,6),xc::sky::unpack(v>>22,5));
        if(fmt==VK_FORMAT_A2B10G10R10_UNORM_PACK32)
            return stats.add(side,(v&1023)/1023.f,((v>>10)&1023)/1023.f,((v>>20)&1023)/1023.f);
        // 对 sRGB 输出只比较编码后的亮度和接近全白的像素比例，不与线性 HDR 相减。
        const bool bgr=fmt==VK_FORMAT_B8G8R8A8_UNORM || fmt==VK_FORMAT_B8G8R8A8_SRGB;
        stats.add(side,p[bgr?2:0]/255.f,p[1]/255.f,p[bgr?0:2]/255.f);
    }
    void sample(Texture* t,Tag tag,int binding) {
        if(P.open || !F || !t || !tag.stage || !tag.frame || t->destroyed.load() || !t->fmt ||
           t->fmt->compressed || t->b.depth>1 || t->layers!=1 || !tex_copy_source_ok(t) ||
           tex_aspect(t)!=VK_IMAGE_ASPECT_COLOR_BIT || window.taken>=32) return;
        const auto fmt=tex_vk_format(t);
        const auto e=tex_image_extent(t,0);
        const bool scalar=e.width==1 && e.height==1;
        if(!supported(fmt) || (!scalar && (e.width<8 || e.height<4))) return;
        const auto img=tex_image(t);
        if(!img) return;
        if(!buffer && device().create_buffer(slots*stride,VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                  gfx::MemoryUse::Readback,&buffer,"xc2 sky samples")!=VK_SUCCESS) {
            window.taken=32;
            NXLOG_W(kTag,"xc2.sky: no readback memory f=%u",tag.frame);
            return;
        }
        if(!buffer.mapped) return;
        const unsigned slot=cursor++%slots;
        if(busy[slot].exchange(true,std::memory_order_acquire)) return;
        ++window.taken;
        const unsigned count=scalar?1:32;
        VkBufferImageCopy regions[32]{};
        for(unsigned i=0;i<count;++i) {
            auto& c=regions[i];
            c.bufferOffset=slot*stride+16*i;
            c.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
            c.imageOffset={int32_t((2*(i%8)+1)*e.width/16),int32_t((2*(i/8)+1)*e.height/8),0};
            c.imageExtent={1,1,1};
        }
        const auto old=tex_layout(t);
        tex_transition(t,*F,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        vkCmdCopyImageToBuffer(F->cb,img,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,buffer.buffer,count,regions);
        tex_transition(t,*F,old);
        VkMemoryBarrier mb={VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mb.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        mb.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(F->cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                             0,1,&mb,0,nullptr,0,nullptr);
        // 回调只引用独立槽和录制时的值，不访问可能已被销毁的纹理或下一帧的状态。
        defer_destroy([this,slot,tag,binding,fmt,e,count,id=t->id]() {
            if(buffer && buffer.mapped) {
                device().invalidate_buffer(buffer);
                xc::sky::Stats stats;
                const auto* src=static_cast<const uint8_t*>(buffer.mapped)+slot*stride;
                for(unsigned i=0;i<count;++i) pixel(stats,i/16,fmt,src+16*i);
                NXLOG_I(kTag,"xc2.sky.rt: f=%u ms=%u %s fs=%s in=%d t=%u %ux%u fmt=%d y=%.5g/%.5g max=%.5g white=%u/%u bad=%u",
                        tag.frame,tag.ms,tag.stage,tag.hash,binding,id,e.width,e.height,int(fmt),
                        stats.mean(0),stats.mean(1),double(stats.peak),stats.white,count,stats.invalid);
            }
            busy[slot].store(false,std::memory_order_release);
        });
    }
    void finish() {
        if(!pass.stage) return;
        const auto tag=pass;
        pass={};
        if(tag.slot<P.ncolor && P.color[tag.slot].level==0 && P.color[tag.slot].layer==0)
            sample(P.color[tag.slot].tex,tag,-1);
    }
    void shutdown() {
        if(buffer) {device().destroy_buffer(buffer);buffer=gfx::Buffer();}
        pass={};
        window={};
        scene_id=restores=loads=frames=0;
    }
};
SkyReadback g_xc_sky;
