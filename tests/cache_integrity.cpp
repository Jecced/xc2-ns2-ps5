// SPDX-License-Identifier: GPL-3.0-or-later
// 仅在临时目录使用合成记录验证缓存边界，不创建可执行程序。
#include "shader_trial.hpp"
#include <cassert>
namespace xc::compiler {
Lowered translate(std::span<const uint8_t>,std::span<const uint8_t> ctrl) {
    Lowered ir;
    if(ctrl[0]==1) ir.error="unsupported native opcode";
    if(ctrl[0]==2) ir.error="unexpected input";
    if(ctrl[0]==3) throw std::runtime_error("worker error");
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
    for(unsigned reason=1;reason<=3;reason++) {
        ShaderTrial broken(argv[1],id);
        assert(broken.begin());
        ctrl[0]=reason;
        ctrl[86]=2; // 不允许排除几何着色器
        assert(ShaderTrial::consume(1,ctrl.data(),1,ctrl.data(),&broken));
        assert(!broken.finish() && !broken.ready());
        assert(!ShaderTrial::consume(2,ctrl.data(),1,ctrl.data(),&broken));
    }
    {
        ShaderTrial broken(argv[1],id);
        assert(broken.begin());
        assert(!ShaderTrial::consume(1,nullptr,0,ctrl.data(),&broken));
        assert(!broken.finish());
    }
    ShaderTrial pack(argv[1],id);
    assert(!pack.ready() && pack.begin());
    assert(!pack.finish());
    for(unsigned i=0;i<12159;i++) {
        ctrl[0]=i>=12137;
        ctrl[86]=i<12140?0:i<12144?1:5;
        assert(ShaderTrial::consume(i,ctrl.data(),1,ctrl.data(),&pack));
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
