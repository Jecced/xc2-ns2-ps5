// SPDX-License-Identifier: GPL-3.0-or-later
// 仅供单来宾进程使用。认证状态不属于重编译缓存，也不写入来宾可见的上下文。
#include <cstdint>
#include <cstdlib>
#ifdef __linux__
#include <sys/random.h>
#include <cerrno>
#else
#include <sys/types.h>
#include <sys/sysctl.h>
#endif

namespace {
struct ARMPACKey { uint64_t lo, hi; };
constexpr uint64_t bit_mask(unsigned start,unsigned length) {
    return ((uint64_t{1}<<length)-1)<<start;
}
constexpr uint64_t extract64(uint64_t word,unsigned start,unsigned length) {
    return (word>>start)&bit_mask(0,length);
}
constexpr uint32_t extract32(uint32_t word,unsigned start,unsigned length) {
    return static_cast<uint32_t>(extract64(word,start,length));
}
#define MAKE_64BIT_MASK bit_mask
// QEMU v9.2.0，target/arm/tcg/pauth_helper.c，Linaro，LGPL-2.1-or-later。
#include <xc_qemu_pauth.inc>
#undef MAKE_64BIT_MASK

struct ProcessKeys {
    ARMPACKey a{},b{},generic{};
    bool ready=false;
    static bool initialize(ARMPACKey& key) {
#ifdef __linux__
        auto* p=reinterpret_cast<unsigned char*>(&key);
        for(size_t done=0;done<sizeof key;) {
            auto n=getrandom(p+done,sizeof key-done,0);
            if(n<0 && errno==EINTR) continue;
            if(n<=0) return false;
            done+=size_t(n);
        }
#else
        // 使用 SDK 已提供的内核随机源。短读继续，空读或出错不进入来宾。
        const int mib[2]={CTL_KERN,KERN_ARND};
        auto* p=reinterpret_cast<unsigned char*>(&key);
        for(size_t done=0;done<sizeof key;) {
            size_t n=sizeof key-done;
            if(sysctl(mib,2,p+done,&n,nullptr,0) || !n || n>sizeof key-done) return false;
            done+=n;
        }
#endif
        return true;
    }
    ProcessKeys() {
        ready=initialize(a) && initialize(b) && initialize(generic);
    }
};
const ProcessKeys& initialized() {
    static const ProcessKeys process;
    return process;
}
const ProcessKeys& keys() {
    const auto& process=initialized();
    if(!process.ready) std::abort();
    return process;
}

// 目前只接受七模块所用的低 39 位来宾代码地址，不接受高地址或带标签的入口。
constexpr uint64_t addressMask=bit_mask(0,39);
constexpr uint64_t authMask=~(addressMask|bit_mask(55,1));
uint64_t sign_code(uint64_t lr,uint64_t sp,const ARMPACKey& key) {
    if(lr&~addressMask) std::abort();
    // 同一进程内密钥不可变，每个线程只缓存完整输入对应的期望值。
    // 仅复用已有的计算，认证仍逐次比较完整签名，不缓存认证结果。
    struct Entry {
        const ARMPACKey* scope=nullptr;
        uint64_t address=0,modifier=0,expected=0;
    };
    constexpr unsigned count=4096;
    static thread_local Entry table[count]{};
    const uint64_t slot=(lr>>2) ^ (sp>>4)*0x9e3779b1u;
    auto& e=table[(slot^(slot>>16))&(count-1)];
    if(e.scope==&key && e.address==lr && e.modifier==sp)
        return e.expected;
    const auto expected=lr|(pauth_computepac_architected(lr,sp,key,false)&authMask);
    e=Entry{&key,lr,sp,expected};
    return expected;
}
uint64_t verify_code(uint64_t lr,uint64_t sp,const ARMPACKey& key) {
    const auto original=lr&addressMask;
    if(sign_code(original,sp,key)!=lr) std::abort();
    return original;
}

// 仅供同一来宾线程查询自己生成的代码地址元数据。保留签名时的参数，重新做完整认证，
// 不保存密钥、不接收外部记录，也不参与实际返回和异常展开的目标选择。
struct Metadata {
    struct Record {uint64_t token,modifier;bool keyB;};
    static constexpr unsigned limit=256;
    Record records[limit]{};
    unsigned next=0;
    uint64_t sign(uint64_t value,uint64_t modifier,bool keyB) {
        const auto token=sign_code(value,modifier,keyB?keys().b:keys().a);
        records[next]={token,modifier,keyB};
        next=(next+1)%limit;
        return token;
    }
    uint64_t read(uint64_t value) const {
        if(value<=addressMask) return value;
        for(unsigned n=0;n<limit;n++) {
            const auto& r=records[(next+limit-1-n)%limit];
            if(r.token==value) return verify_code(value,r.modifier,r.keyB?keys().b:keys().a);
        }
        std::abort();
    }
};
thread_local Metadata metadata;
}

extern "C" bool xc_pauth_init() {return initialized().ready;}
extern "C" uint64_t xc_metadata_pc(uint64_t value) {
    return metadata.read(value);
}
extern "C" uint64_t xc_pacia(uint64_t value,uint64_t modifier) {
    return metadata.sign(value,modifier,false);
}
extern "C" uint64_t xc_autia(uint64_t value,uint64_t modifier) {
    return verify_code(value,modifier,keys().a);
}
extern "C" uint64_t xc_pacga(uint64_t value,uint64_t modifier) {
    return pauth_computepac_architected(value,modifier,keys().generic,false)&0xffffffff00000000ULL;
}
extern "C" uint64_t xc_pacibsp(uint64_t lr,uint64_t sp) {
    return metadata.sign(lr,sp,true);
}
extern "C" uint64_t xc_autibsp(uint64_t lr,uint64_t sp) {
    return verify_code(lr,sp,keys().b);
}
extern "C" void xc_retab(uint64_t lr,uint64_t sp) {
    // RETAB 验证目标后由宿主调用栈返回，不回写 X30。
    if(xc_autibsp(lr,sp)&3) std::abort();
}
