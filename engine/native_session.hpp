// SPDX-License-Identifier: GPL-3.0-or-later
// 启动器拥有整个会话。引擎只在挂载原包后调用准备函数，退出前不改变会话地址。
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
namespace xc::boot {
struct NativeSession {
    void* owner;
    using Build=bool(*)(void*,std::atomic<unsigned>&,const std::atomic<unsigned>&);
    Build cpu;
    Build shaders;
    const std::string* shaderDirectory;
    bool (*unwind)(void*,unsigned,const void*,uint32_t,uint64_t,const uint64_t*,uint64_t*);
    // 可选。CPU 完成原包读取、版本校验并创建缓存目录后才允许着色器读包。
    std::atomic<bool>* inputsReady=nullptr;
    // 仅在所有部件线程均已退出、且未向游戏交付任何句柄时归还空闲堆段。
    void (*trimParts)()=nullptr;
    std::atomic<bool> rebuilding{};
    bool valid() const { return owner && cpu && shaders && shaderDirectory && unwind; }
};
inline NativeSession* local_session=nullptr;
inline void mark_rebuilding() {
    if(local_session) local_session->rebuilding=true;
}
}
