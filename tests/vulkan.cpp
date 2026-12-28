// SPDX-License-Identifier: GPL-3.0-or-later
// 基于 r29 的 Vulkan 合成图测试。在无窗口的计算队列回读像素。
#include <xc/generator.hpp>
#include "lsfg/bridge.h"
#include "../engine/filter.hpp"
#include "../engine/guide_record.hpp"
#include "../engine/guide_state.hpp"
#include "../engine/options.hpp"
#include "../engine/pipeline.hpp"
#include <vector>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unistd.h>

int main(int argc, char** argv) {
    assert(argc==1 || argc==3 || argc==4);
    const bool lsfg=argc>=3 && !strcmp(argv[1],"lsfg");
    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.apiVersion = VK_API_VERSION_1_2;
    VkInstanceCreateInfo ic{};
    ic.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ic.pApplicationInfo = &app;
    VkInstance instance{};
    assert(vkCreateInstance(&ic, nullptr, &instance) == VK_SUCCESS);
    uint32_t count = 1;
    VkPhysicalDevice gpu{};
    assert(vkEnumeratePhysicalDevices(instance, &count, &gpu) >= 0 && count);
    float priority = 1;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, 0, 1, &priority};
    VkPhysicalDeviceRobustness2FeaturesEXT robust{};
    robust.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT;
    robust.nullDescriptor = VK_TRUE;
    VkPhysicalDeviceVulkan12Features v12{};
    v12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    v12.shaderFloat16 = VK_TRUE;
    v12.pNext = &robust;
    VkPhysicalDeviceFeatures enabled{};
    enabled.shaderStorageImageWriteWithoutFormat = enabled.shaderStorageImageExtendedFormats = VK_TRUE;
    const char* ext = VK_EXT_ROBUSTNESS_2_EXTENSION_NAME;
    VkDeviceCreateInfo ci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &v12, 0, 1, &qci, 0, nullptr, 1, &ext, &enabled};
    VkDevice dev{};
    assert(vkCreateDevice(gpu, &ci, nullptr, &dev) == VK_SUCCESS);
    // 从当前 Vulkan 驱动获取原生缓存并重新创建，验证 PS5 封装与嵌套头格式。
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(gpu,&props);
    xc::ps5::PipelineKey key;
    key.header.vendor=props.vendorID;
    key.header.device=props.deviceID;
    key.driver=props.driverVersion;
    std::memcpy(key.header.uuid.data(),props.pipelineCacheUUID,VK_UUID_SIZE);
    VkPipelineCacheCreateInfo cache_ci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    VkPipelineCache pipe{};
    assert(vkCreatePipelineCache(dev,&cache_ci,nullptr,&pipe)==VK_SUCCESS);
    size_t nbytes=0;
    assert(vkGetPipelineCacheData(dev,pipe,&nbytes,nullptr)==VK_SUCCESS && nbytes>=32);
    std::vector<uint8_t> raw(nbytes);
    assert(vkGetPipelineCacheData(dev,pipe,&nbytes,raw.data())==VK_SUCCESS);
    vkDestroyPipelineCache(dev,pipe,nullptr);
    auto cache_path=std::filesystem::temp_directory_path()/("xc-vk-"+std::to_string(getpid()));
    assert(!std::filesystem::exists(cache_path));
    assert(key.persist(cache_path.c_str(),raw)!=xc::WriteResult::failed);
    std::unique_ptr<uint8_t[]> storage;
    auto warm=key.restore(cache_path.c_str(),storage);
    assert(warm.size()==nbytes);
    cache_ci.initialDataSize=warm.size();
    cache_ci.pInitialData=warm.data();
    assert(vkCreatePipelineCache(dev,&cache_ci,nullptr,&pipe)==VK_SUCCESS);
    vkDestroyPipelineCache(dev,pipe,nullptr);
    assert(std::filesystem::remove(cache_path));
    VkQueue queue{};
    vkGetDeviceQueue(dev, 0, 0, &queue);
    auto idle = [&] { assert(vkDeviceWaitIdle(dev)==VK_SUCCESS); };
    {
        using namespace swls;
        Device d(gpu, dev, {}, {});
        constexpr u32 w=320, h=192;
        VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D,
            VK_FORMAT_R8G8B8A8_UNORM, {w,h,1}, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
            VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
            VK_IMAGE_USAGE_STORAGE_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr, VK_IMAGE_LAYOUT_UNDEFINED};
        Surface s[3];
        for (auto& f : s) {
            auto im = d.CreateImage(image);
            f = {*im, *CreateWrappedImageView(d,im,image.format)};
        }
        xc::Target target{gpu,dev,{s[0].image,s[0].view},{s[1].image,s[1].view},
                          {s[2].image,s[2].view},true};
        xc::Settings cfg{xc::Method::lsfg,xc::Mode::double_rate,{w,h}};
        auto missing = "xc-test-does-not-exist.cache";
        auto unsupported=target;
        unsupported.lsfg_enabled=false;
        assert(!xc::configure(unsupported,cfg,missing));
        assert(!xc::configure(target,cfg,missing));
        auto bad=std::filesystem::temp_directory_path()/("xc-bad-cache-"+std::to_string(getpid()));
        assert(std::filesystem::create_directory(bad));
        auto malformed=bad/"bad.cache";
        std::ofstream(malformed,std::ios::binary).seekp(327967).put(0);
        assert(!xc::configure(target,cfg,malformed.c_str()));
        assert(std::filesystem::remove(malformed));
        assert(std::filesystem::remove(bad));
        auto tiny=cfg;
        tiny.workspace={3840,64};
        assert(!xc::configure(target,tiny,missing));
        auto overlap=target;
        overlap.output=overlap.next;
        assert(!xc::configure(overlap,cfg,missing));
        cfg.method=xc::Method::mihawk;
        assert(!xc::configure(target,cfg,missing));
        assert(!xc::record(nullptr,0,0,{1,{w,h}}));
        assert(xc::finish(true,false));
        assert(xc::stats().real==1 && xc::stats().gen==0);
        xc::shutdown();
        // 无需外部模型。蓝色代表已生成的中间画面，绿色是原尺寸的界面。
        // 固定笔画必须恢复为绿色，移动笔画的新位置必须保留中间结果。
        for (bool scaled : {false,true}) {
            Device arena(gpu,dev,{},{});
            xc::Image inputs[6]{};
            for (auto& f:inputs) {
                auto im=arena.CreateImage(image);
                f={*im,*CreateWrappedImageView(arena,im,image.format)};
            }
            xc::ps5::Composite hud;
            hud.create(arena,inputs,scaled);
            xc::ps5::GuidePipeline guide;
            assert(guide.create(dev));
            auto format=image;
            format.format=VK_FORMAT_R16G16B16A16_SFLOAT;
            auto field=arena.CreateImage(format);
            auto view=CreateWrappedImageView(arena,field,format.format);
            xc::ps5::FrameGuide once{true,*view};
            assert(once.take()==*view && !once.wanted && !once.take());
            VkDescriptorPoolSize counts[]{{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,2},{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1}};
            VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,nullptr,0,1,2,counts};
            VkDescriptorPool descriptors{};
            assert(vkCreateDescriptorPool(dev,&pi,nullptr,&descriptors)==VK_SUCCESS);
            VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,nullptr,descriptors,1,&guide.sets};
            VkDescriptorSet set{};
            assert(vkAllocateDescriptorSets(dev,&alloc,&set)==VK_SUCCESS);
            auto point=arena.CreateBuffer({VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,nullptr,0,4,
                                         VK_BUFFER_USAGE_TRANSFER_SRC_BIT,VK_SHARING_MODE_EXCLUSIVE});
            *static_cast<uint32_t*>(point.ptr)=0xffffffffu;
            auto out=arena.CreateBuffer({VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,nullptr,0,w*h*4,
                                         VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_SHARING_MODE_EXCLUSIVE});
            VkCommandPool pool{};
            VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
            assert(vkCreateCommandPool(dev,&pc,nullptr,&pool)==VK_SUCCESS);
            VkCommandBufferAllocateInfo ac{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,nullptr,pool,VK_COMMAND_BUFFER_LEVEL_PRIMARY,1};
            VkCommandBuffer cb{};
            assert(vkAllocateCommandBuffers(dev,&ac,&cb)==VK_SUCCESS);
            for (unsigned pass=0;pass<5;pass++) {
                bool moving=pass==1 || pass==3;
                VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
                assert(vkBeginCommandBuffer(cb,&begin)==VK_SUCCESS);
                VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
                for (unsigned j=0;j<6;++j) {
                    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,nullptr,0,VK_ACCESS_TRANSFER_WRITE_BIT,
                        VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_GENERAL,VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,
                        inputs[j].image,range};
                    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&b);
                    VkClearColorValue c{{0,0,0,1}};
                    if (j==0 || (j==1 && !moving) || (scaled && j==3)) c.float32[1]=1;
                    if (j==2) c.float32[2]=1;
                    vkCmdClearColorImage(cb,inputs[j].image,VK_IMAGE_LAYOUT_GENERAL,&c,1,&range);
                }
                auto sync=[&] {
                    VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER,nullptr,VK_ACCESS_MEMORY_WRITE_BIT,
                        VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT};
                    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,1,&b,0,nullptr,0,nullptr);
                };
                sync();
                if (pass>=2) {
                    // 合成一个位于远景前方的静止像素。两端颜色冲突或速度过快时不保护。
                    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,nullptr,0,VK_ACCESS_SHADER_WRITE_BIT,
                        VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_GENERAL,VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,
                        *field,range};
                    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,0,nullptr,0,nullptr,1,&b);
                    VkBufferImageCopy mark{0,0,0,{VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},{w/2,h/2,0},{1,1,1}};
                    vkCmdCopyBufferToImage(cb,*point,inputs[4].image,VK_IMAGE_LAYOUT_GENERAL,1,&mark);
                    sync();
                    xc::ps5::GuideParams params{{w,h},{},{1,1},{},{1,1},{1,1},{pass==4?0.02f:0.0f,-1.0f},{},1,0};
                    guide.dispatch(dev,cb,set,{w,h},inputs[4].view,VK_IMAGE_LAYOUT_GENERAL,inputs[0].view,VK_IMAGE_LAYOUT_GENERAL,*view,params);
                    sync();
                    hud.apply(cb,0,{w,h},0,false,*view);
                } else if (scaled && moving) hud.apply(cb,0,{w,h},0,true,{},inputs[4].view,inputs[3].view);
                else hud.apply(cb,0,{w,h},0,true);
                sync();
                VkBufferImageCopy reg{0,0,0,{VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},{0,0,0},{w,h,1}};
                vkCmdCopyImageToBuffer(cb,inputs[scaled?5:2].image,VK_IMAGE_LAYOUT_GENERAL,*out,1,&reg);
                VkMemoryBarrier ready{VK_STRUCTURE_TYPE_MEMORY_BARRIER,nullptr,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_HOST_READ_BIT};
                vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&ready,0,nullptr,0,nullptr);
                assert(vkEndCommandBuffer(cb)==VK_SUCCESS);
                VkSubmitInfo sub{VK_STRUCTURE_TYPE_SUBMIT_INFO,nullptr,0,nullptr,nullptr,1,&cb};
                assert(vkQueueSubmit(queue,1,&sub,VK_NULL_HANDLE)==VK_SUCCESS);
                idle();
                const auto* pixel=static_cast<const u8*>(out.ptr)+(w*h/2+w/2)*4;
                if (pass==2) assert(pixel[1]>230 && pixel[2]<25 && pixel[6]==255);
                else if (pass>=3) assert(pixel[1]==0 && pixel[2]==255);
                else assert(pixel[moving?2:1]==255 && pixel[moving?1:2]==0);
                assert(vkResetCommandPool(dev,pool,0)==VK_SUCCESS);
            }
            vkDestroyDescriptorPool(dev,descriptors,nullptr);
            guide.destroy(dev);
            vkDestroyCommandPool(dev,pool,nullptr);
        }
        if (argc>=3) {
            cfg.method=lsfg ? xc::Method::lsfg : xc::Method::mihawk;
            assert(xc::configure(target,cfg,argv[2]));
            assert(xc::configure(target,cfg,argv[2]));
            auto readback = d.CreateBuffer({VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, w*h*4,
                VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr});
            auto upload = d.CreateBuffer({VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, w*h*4,
                VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr});
            VkCommandPool pool{};
            VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, 0};
            assert(vkCreateCommandPool(dev, &pc, nullptr, &pool) == VK_SUCCESS);
            VkCommandBufferAllocateInfo ac{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
            VkCommandBuffer cb{};
            assert(vkAllocateCommandBuffers(dev, &ac, &cb) == VK_SUCCESS);
            VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
            unsigned total=0;
            for (u32 i=0; i<24; ++i) {
                if (i==12) {
                    cfg.mode=xc::Mode::adaptive;
                    assert(xc::configure(target,cfg,argv[2]));
                }
                VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, 0, nullptr};
                assert(vkBeginCommandBuffer(cb,&begin)==VK_SUCCESS);
                auto sync = [&] {
                    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_WRITE_BIT,
                                       VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT};
                    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                         0, 1, &mb, 0, nullptr, 0, nullptr);
                };
                if (!i) for (auto& f : s) {
                    VkImageMemoryBarrier bar{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_MEMORY_WRITE_BIT,
                        VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, f.image, range};
                    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,0,nullptr,0,nullptr,1,&bar);
                }
                auto transition = [&](VkImage im, bool to_read) {
                    VkImageLayout layout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                    VkImageMemoryBarrier bar{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,nullptr,
                        VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT,
                        VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT,
                        to_read ? VK_IMAGE_LAYOUT_GENERAL : layout,
                        to_read ? layout : VK_IMAGE_LAYOUT_GENERAL,
                        VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,im,range};
                    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                         0,0,nullptr,0,nullptr,1,&bar);
                };
                if (!lsfg && i>=2) transition(s[i%2].image,false);
                VkClearColorValue color{{0.25f,0.5f,0.75f,1.0f}}, empty{};
                bool motion=i>=8 && i<12;
                int center=100+12*(int(i)-8);
                if (motion) {
                    // 带纹理的圆向右移动。输出质心应在相邻真实帧之间。
                    auto px=static_cast<u32*>(upload.ptr);
                    for (int y=0;y<int(h);y++) for (int x=0;x<int(w);x++) {
                        int dx=x-center,dy=y-int(h/2);
                        px[y*w+x]=dx*dx+dy*dy<42*42 ?
                            (0xff2020c0u | (((dx/6 ^ dy/6)&1)*0x22u)) : 0xff802008u;
                    }
                    VkBufferImageCopy reg{0,0,0,{VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},{0,0,0},{w,h,1}};
                    vkCmdCopyBufferToImage(cb,*upload,s[i%2].image,VK_IMAGE_LAYOUT_GENERAL,1,&reg);
                } else vkCmdClearColorImage(cb,s[i%2].image,VK_IMAGE_LAYOUT_GENERAL,&color,1,&range);
                vkCmdClearColorImage(cb,s[2].image,VK_IMAGE_LAYOUT_GENERAL,&empty,1,&range);
                if (!lsfg) transition(s[i%2].image,true);
                sync();
                const xc::Size source=i<4 ? xc::Size{w,h} : xc::Size{w*2,h*2};
                uint64_t stamp=i<12 ? 33333333ULL*i : 400000000ULL+(i-12)*1000000000ULL/55;
                bool produced=xc::record(cb,i%3,i%2,{1+stamp,source,0,false,i==8});
                // 55 fps 下的 11 个间隔缺一帧，第 6 个间隔达到最近的空刷新点。
                assert(produced == (i<12 ? i%4 >= (lsfg ? 2 : 1) : i==18));
                if (produced) {
                    sync();
                    VkBufferImageCopy copy{0,0,0,{VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},{0,0,0},{w,h,1}};
                    vkCmdCopyImageToBuffer(cb,s[2].image,VK_IMAGE_LAYOUT_GENERAL,*readback,1,&copy);
                    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER,nullptr,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_HOST_READ_BIT};
                    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&mb,0,nullptr,0,nullptr);
                }
                assert(vkEndCommandBuffer(cb)==VK_SUCCESS);
                VkSubmitInfo sub{VK_STRUCTURE_TYPE_SUBMIT_INFO,nullptr,0,nullptr,nullptr,1,&cb,0,nullptr};
                assert(vkQueueSubmit(queue,1,&sub,VK_NULL_HANDLE)==VK_SUCCESS);
                idle();
                assert(xc::finish(true,produced));
                total+=produced;
                assert(xc::stats().gen==total && xc::stats().real==i+1);
                uint64_t ns=0;
                if (xc::gpu_time(i%3,ns)) assert(!xc::gpu_time(i%3,ns));
                if (produced && motion) {
                    const auto pixels=static_cast<const u8*>(readback.ptr);
                    unsigned sum=0,count=0;
                    for (unsigned j=0;j<w*h;j++) {
                        if (pixels[4*j]>100) { sum+=j%w; ++count; }
                    }
                    assert(count>4500 && count<6500);
                    double measured=double(sum)/count;
                    fprintf(stderr,"frame=%u midpoint=%d actual=%.2f\n",i,center-6,measured);
                    assert(measured>center-11 && measured<center-1);
                } else if (produced) {
                    auto p = (u8*)readback.ptr + (w*h/2+w/2)*4;
                    fprintf(stderr, "frame=%u pixel=%d,%d,%d,%d\n",i,p[0],p[1],p[2],p[3]);
                    assert(p[0]>=62 && p[0]<=66 && p[1]>=125 && p[1]<=130 && p[2]>=189 && p[2]<=194);
                }
            }
            assert(total==(lsfg ? 7u : 10u) && xc::stats().resets==4);
            xc::shutdown();
            // 与 PS5 送显共用捕获、缩放和输出代码。第一个生成结果模拟无空闲交换链图像。
            assert(xc::ps5::accepted(VK_SUBOPTIMAL_KHR) && !xc::ps5::accepted(VK_ERROR_OUT_OF_DATE_KHR));
            xc::ps5::Filter filter;
            cfg.mode=xc::Mode::double_rate;
            cfg.workspace={256,160};
            auto plain=d.CreateImage(image);
            auto plain_view=swls::CreateWrappedImageView(d,plain,image.format);
            // 同一组 HUD 像素在有复制后备图、只保留原尺寸输出图两种布局中应完全一致。
            for (bool direct : {false,true}) {
            assert(filter.open(gpu,dev,cfg,true,argv[2],{w,h},direct));
            auto alternate=cfg;
            alternate.hz=59.94;
            alternate.low_latency=!cfg.low_latency;
            assert(xc::retime(alternate) && xc::retime(cfg));
            alternate.workspace={768,448};
            assert(!xc::retime(alternate));
            unsigned reserved=0, shown=0;
            auto other=cfg;
            other.method=lsfg?xc::Method::mihawk:xc::Method::lsfg;
            assert(!filter.change(other,missing));
            for (int pass=0;pass<(argc==4?5:1);++pass) {
            const auto before=shown;
            if (pass) assert(filter.change(pass%2?other:cfg,argv[pass%2?3:2]));
            for (unsigned i=0;i<6;i++) {
                VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
                assert(vkBeginCommandBuffer(cb,&begin)==VK_SUCCESS);
                VkClearColorValue color{{0.25f,0.5f,0.75f,1.f}};
                vkCmdClearColorImage(cb,s[2].image,VK_IMAGE_LAYOUT_GENERAL,&color,1,&range);
                VkImageMemoryBarrier bar{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,nullptr,0,VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_GENERAL,VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,*plain,range};
                vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&bar);
                vkCmdClearColorImage(cb,*plain,VK_IMAGE_LAYOUT_GENERAL,&color,1,&range);
                // 在最终图左上角叠加一块不参与运动估计的绿色标记。
                auto* bytes=static_cast<u32*>(upload.ptr);
                // 左侧灰阶条由场景与界面共享，必须来自生成图，覆盖边缘采样和非整数缩放。
                for (unsigned y=0;y<h;y++)
                    for (unsigned x=0;x<96;x++)
                        bytes[1024+y*96+x]=0xff000000u+0x010101u*(20+2*x);
                VkBufferImageCopy ramp{4096,0,0,{VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},{0,0,0},{96,h,1}};
                vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,0,nullptr);
                vkCmdCopyBufferToImage(cb,*upload,*plain,VK_IMAGE_LAYOUT_GENERAL,1,&ramp);
                vkCmdCopyBufferToImage(cb,*upload,s[2].image,VK_IMAGE_LAYOUT_GENERAL,1,&ramp);
                for (int j=0;j<32*32;++j) bytes[j]=0xff00ff00u;
                bytes[4*32+4]=0xff0000ffu;
                VkBufferImageCopy mark{0,0,0,{VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},{0,0,0},{32,32,1}};
                vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,0,nullptr);
                vkCmdCopyBufferToImage(cb,*upload,s[2].image,VK_IMAGE_LAYOUT_GENERAL,1,&mark);
                bool present=filter.capture(cb,i%3,s[2].image,{w,h},{1+i*33333333ull,{w,h}},
                    VK_IMAGE_LAYOUT_GENERAL,*plain,[](void* p){return (*static_cast<unsigned*>(p))++!=0;},&reserved,
                    (direct || i%2) ? *plain_view : VK_NULL_HANDLE,(direct || i%2) ? s[2].view : VK_NULL_HANDLE);
                if (present) {
                    filter.output(cb,s[0].image,{w,h},VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
                    VkBufferImageCopy reg{0,0,0,{VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},{0,0,0},{w,h,1}};
                    vkCmdCopyImageToBuffer(cb,s[0].image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,*readback,1,&reg);
                    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER,nullptr,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_HOST_READ_BIT};
                    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&mb,0,nullptr,0,nullptr);
                }
                assert(vkEndCommandBuffer(cb)==VK_SUCCESS);
                VkSubmitInfo sub{VK_STRUCTURE_TYPE_SUBMIT_INFO,nullptr,0,nullptr,nullptr,1,&cb,0,nullptr};
                assert(vkQueueSubmit(queue,1,&sub,VK_NULL_HANDLE)==VK_SUCCESS);
                idle();
                assert(xc::finish(true,present));
                if (present) {
                    const auto* p=static_cast<const u8*>(readback.ptr)+(w*h/2+w/2)*4;
                    assert(p[0]>=62 && p[0]<=66 && p[1]>=125 && p[1]<=130 && p[2]>=189 && p[2]<=194);
                    const auto* hud=static_cast<const u8*>(readback.ptr)+(w*16+16)*4;
                    assert(hud[0]<4 && hud[1]>251 && hud[2]<4);
                    const auto* dot=static_cast<const u8*>(readback.ptr)+(w*4+4)*4;
                    assert(dot[0]>251 && dot[1]<4 && dot[2]<4);
                    for (int x : {0,16,41,80}) {
                        auto gray=static_cast<const u8*>(readback.ptr)+(w*(h/2)+x)*4;
                        for(int c=0;c<3;c++) assert(std::abs(int(gray[c])-(20+2*x))<=5);
                    }
                    ++shown;
                }
            }
            assert(shown>before && xc::stats().gen==shown && xc::stats().real==6u*(pass+1));
            fprintf(stderr,"PS5 filter pass=%d real=6 gen=%u\n",pass,shown-before);
            }
            assert(reserved-shown==1);
            filter.close();
            }
            // 同一个设备连续重开，交替覆盖完整尺寸与缩放路径，重复关闭必须安全。
            for (int j=0;j<3;j++) {
                assert(filter.open(gpu,dev,cfg,true,argv[2],j%2?cfg.workspace:xc::Size{w,h}));
                assert(!filter.open(gpu,dev,cfg,true,argv[2]));
                filter.close();
                filter.close();
            }
            vkDestroyCommandPool(dev, pool, nullptr);
        }
    }
    vkDestroyDevice(dev,nullptr);
    vkDestroyInstance(instance,nullptr);
}
