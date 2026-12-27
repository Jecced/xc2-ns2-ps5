# SPDX-License-Identifier: GPL-3.0-or-later
"""缩小每个提交槽的固定开销。溢出块沿用上游按 GPU 完成序号回收的路径。"""


def slots(s, once):
    s = '#include "submission_memory.hpp"\n' + s
    old = s[s.index('constexpr VkDeviceSize kUploadBytes ='):s.index('// Live-count gauges')]
    if '16ull << 20' not in old or len(old) > 500:
        raise ValueError("上游上传缓冲布局变化")
    s = once(s, old, '''using XcUpload=xc::ps5::UploadMemory;
constexpr VkDeviceSize kUploadBytes=XcUpload::chunk;

''')
    s = once(s, 'd.create_buffer(kUploadBytes, usage, gfx::MemoryUse::Upload, &s.upload,',
             'd.create_buffer(XcUpload::base, usage, gfx::MemoryUse::Upload, &s.upload,')
    s = once(s, 'if (off + size <= kUploadBytes)', 'if (XcUpload::fits(off,size))')
    # 只有空闲列表持有的块受此上限约束。未完成的提交和独占的大块不截断。
    old = 'constexpr size_t kUploadPoolMax = 8;'
    if s.count(old) != 2:
        raise ValueError("上游上传回收入口变化")
    s = s.replace(old, 'constexpr size_t kUploadPoolMax = XcUpload::idle;')
    s = once(s, '    // Pooled 16 MiB overflow chunk arena: avoids calling vkCreateBuffer/vkAllocateMemory per allocation when >16 MiB/submission!',
             '    // 超过常驻区时先复用已完成的溢出块，超过单块容量仍走专用上传。')
    s = once(s, 'before allocating a new 16 MiB chunk', 'before allocating a new chunk')
    s = once(s, 'reusable 16 MiB chunks borrowed', 'reusable overflow chunks borrowed')
    s = once(s, '    return staging(size + align);', '''    if (size>UINT64_MAX-align) return {};
    return staging(size + align);''')
    # 第一个描述符池按原来一半分配。若单个布局过大或一帧绘制很多，原重试路径
    # 会在同一槽继续申请完整规格的池，禁止减少一次分配可容纳的最大布局。
    s = once(s, 'VkDescriptorPool new_dpool() {\n    const VkDescriptorPoolSize sizes[] = {',
             'VkDescriptorPool new_dpool(bool first) {\n    VkDescriptorPoolSize sizes[] = {')
    s = once(s, '    ci.maxSets = 1u << 14;', '''    ci.maxSets = first ? XcUpload::sets : 1u << 14;
    if(first) for(auto& size:sizes) size.descriptorCount/=2;''')
    s = once(s, 'VkDescriptorPool p = new_dpool();', 'VkDescriptorPool p = new_dpool(s.dpools.empty());')
    return once(s, '    for (Slot& s : gp->slots)\n        if (!create_slot(s)) {', '''    gp->upload_pool.reserve(XcUpload::idle);
    NXLOG_I(kTag,"upload budget slots=%u fixed_mib=%u chunk_mib=%u idle_max_mib=%u first_sets=%u",
        kSlots,unsigned(kSlots*XcUpload::base>>20),unsigned(kUploadBytes>>20),
        unsigned(kUploadBytes*XcUpload::idle>>20),XcUpload::sets);
    for (Slot& s : gp->slots)
        if (!create_slot(s)) {''')
