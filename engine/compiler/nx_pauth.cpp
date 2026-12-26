// SPDX-License-Identifier: GPL-3.0-or-later
// 仅供单来宾进程使用。认证状态不属于重编译缓存，也不写入来宾可见的上下文。
#include <cstdint>
#include <cstdlib>
#ifdef __linux__
#include <sys/random.h>
#include <cerrno>
#else
extern "C" int sceRandomGetRandomNumber(void*,size_t);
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
    static void initialize(ARMPACKey& key) {
#ifdef __linux__
        auto* p=reinterpret_cast<unsigned char*>(&key);
        for(size_t done=0;done<sizeof key;) {
            auto n=getrandom(p+done,sizeof key-done,0);
            if(n<0 && errno==EINTR) continue;
            if(n<=0) std::abort();
            done+=size_t(n);
        }
#else
        if(sceRandomGetRandomNumber(&key,sizeof key)!=0) std::abort();
#endif
    }
    ProcessKeys() {
        initialize(a);
        initialize(b);
        initialize(generic);
    }
};
const ProcessKeys& keys() {
    static const ProcessKeys process;
    return process;
}

// 目前只接受七模块所用的低 39 位来宾代码地址，不接受高地址或带标签的入口。
constexpr uint64_t addressMask=bit_mask(0,39);
constexpr uint64_t authMask=~(addressMask|bit_mask(55,1));
uint64_t sign_code(uint64_t lr,uint64_t sp,const ARMPACKey& key) {
    if(lr&~addressMask) std::abort();
    return lr|(pauth_computepac_architected(lr,sp,key,false)&authMask);
}
uint64_t verify_code(uint64_t lr,uint64_t sp,const ARMPACKey& key) {
    const auto original=lr&addressMask;
    if(sign_code(original,sp,key)!=lr) std::abort();
    return original;
}
}

extern "C" uint64_t xc_pacia(uint64_t value,uint64_t modifier) {
    return sign_code(value,modifier,keys().a);
}
extern "C" uint64_t xc_autia(uint64_t value,uint64_t modifier) {
    return verify_code(value,modifier,keys().a);
}
extern "C" uint64_t xc_pacga(uint64_t value,uint64_t modifier) {
    return pauth_computepac_architected(value,modifier,keys().generic,false)&0xffffffff00000000ULL;
}
extern "C" uint64_t xc_pacibsp(uint64_t lr,uint64_t sp) {
    return sign_code(lr,sp,keys().b);
}
extern "C" uint64_t xc_autibsp(uint64_t lr,uint64_t sp) {
    return verify_code(lr,sp,keys().b);
}
extern "C" void xc_retab(uint64_t lr,uint64_t sp) {
    // RETAB 验证目标后由宿主调用栈返回，不回写 X30。
    if(xc_autibsp(lr,sp)&3) std::abort();
}
