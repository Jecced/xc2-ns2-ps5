// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <cstring>

namespace xc::ps5::scene_table {
// 调用者持有映射锁。只看地址是否落在预留窗口内会把已撤销的 4 KiB 页误判为可读。
template<class Units>
bool mapped(const Units& units,uint64_t begin,uint64_t end,uint64_t addr,uint64_t length) {
    if(!length || addr<begin || addr>=end || length>end-addr) return false;
    const uint64_t last=addr+length-1;
    for(uint64_t u=addr&~65535ULL;u<=last;u+=65536) {
        const auto it=units.find(u);
        if(it==units.end()) return false;
        const unsigned lo=u<addr?unsigned((addr-u)>>12):0;
        const unsigned hi=last-u>=65535?15:unsigned((last-u)>>12);
        const unsigned mask=(2u<<hi)-(1u<<lo);
        if((it->second.mask&mask)!=mask) return false;
    }
    return true;
}

enum class Result { pending, ready, original, rebound };
template<class T> T read(uint64_t addr) {
    T value;
    std::memcpy(&value,reinterpret_cast<const void*>(addr),sizeof value);
    return value;
}

// 3.0.1 的节点长 36 字节。两个偏移相对资源起点，数量是相邻的两个 16 位字段。
template<class Live>
bool snapshot(uint64_t data,uint64_t node,uint32_t* words,const Live& live) {
    if(!live(node,36)) return false;
    std::memcpy(words,reinterpret_cast<const void*>(node+24),12);
    const unsigned children=words[2]&0xffffu,items=words[2]>>16;
    return (!children || live(data+words[0],children*2)) &&
           (!items || live(data+words[1],items*4));
}

// 主入口在交换双缓冲前调用，递归入口另取字段快照。非 VAMM 资源仍由原访问器处理。
template<class Inside,class Live>
Result probe(uint64_t owner,uint64_t node,uint32_t* out,const Inside& inside,const Live& live) {
    if(!owner) return Result::pending;
    if(inside(owner) && !live(owner,512)) return Result::pending;
    if(!out && (read<uint8_t>(owner+140)&8)) return Result::original;
    const auto data=read<uint64_t>(owner+344);
    if(!data) return Result::pending;
    const auto root=out?node:read<uint64_t>(owner+368);
    if(!inside(data)) {
        if(!root || (inside(root) && !live(root,36))) return Result::pending;
        return Result::original;
    }
    if(!live(data,16)) return Result::pending;
    uint32_t scratch[3];
    if(snapshot(data,root,out?out:scratch,live)) return Result::ready;
    if(out || (owner&7)) return Result::pending;
    // 仅在缓存失效时按当前资源重新定位根。旧场景的计数和新表不匹配时留待下一帧。
    const auto offset=read<uint32_t>(data+12);
    if(!offset || !live(data+offset,16)) return Result::pending;
    const auto table=data+offset;
    const auto count=read<uint32_t>(table);
    const auto relative=read<int32_t>(table+12);
    if(!count || count!=read<uint32_t>(owner+508) || !relative) return Result::pending;
    const auto next=data+int64_t(relative);
    if(next==root || !snapshot(data,next,scratch,live) || read<uint64_t>(owner+344)!=data)
        return Result::pending;
    auto old=root;
    return __atomic_compare_exchange_n(reinterpret_cast<uint64_t*>(owner+368),&old,next,false,
        __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)?Result::rebound:Result::pending;
}
}
