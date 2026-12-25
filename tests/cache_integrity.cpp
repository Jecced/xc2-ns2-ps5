// SPDX-License-Identifier: GPL-3.0-or-later
// 仅在临时目录使用合成记录验证缓存边界，不创建可执行程序。
#include "shader_trial.hpp"
#include <cassert>
namespace xc::compiler {
Lowered translate(std::span<const uint8_t>,std::span<const uint8_t> ctrl) {
    Lowered ir;
    if(ctrl[0]) ir.error="unsupported native opcode";
    return ir;
}
VulkanTrial vulkan(const Lowered&,std::span<const uint8_t>) {
    return {"",{0x07230203,0x10600,0,1,0},true};
}
}
int main(int argc,char** argv) {
    using xc::compiler::ShaderTrial;
    assert(argc==2);
    std::array<uint8_t,64> id{};
    std::array<uint8_t,216> ctrl{};
    ShaderTrial pack(argv[1],id);
    assert(!pack.ready() && pack.begin());
    assert(!pack.finish());
    for(unsigned i=0;i<12159;i++) {
        ctrl[0]=i>=12137;
        assert(ShaderTrial::consume(i,nullptr,0,ctrl.data(),&pack));
    }
    assert(pack.finish());
    id[1]=1;
    assert(!ShaderTrial(argv[1],id).ready());
    std::string path=std::string(argv[1])+"/vk191.trial";
    int fd=open(path.c_str(),O_WRONLY|O_NOFOLLOW);
    assert(fd>=0);
    const uint8_t one=1,zero=0;
    assert(pwrite(fd,&one,1,128)==1 && !pack.ready());
    assert(pwrite(fd,&zero,1,128)==1 && pack.ready());
    auto n=lseek(fd,0,SEEK_END);
    assert(n>0 && write(fd,&one,1)==1 && !pack.ready());
    assert(!ftruncate(fd,n-1) && !pack.ready());
    assert(!close(fd));
    assert(!unlink(path.c_str()));
    assert(!symlink("/dev/null",path.c_str()) && !pack.ready());
    assert(!unlink(path.c_str()));
}
