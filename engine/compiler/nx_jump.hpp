// SPDX-License-Identifier: GPL-3.0-or-later
// 参照 nxrecomp/jumptables.py。仅在普通 BR 需要分派时向前查找表项、锚点和索引上界。
#pragma once
#include <capstone/capstone.h>
#include <array>
#include <cstdint>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
namespace xc::compiler::nx {
class JumpReader {
    using Addr=uint64_t;
    struct Op {
        Addr pc;
        unsigned kind;
        cs_arm64 detail;
        const cs_arm64_op& operator[](unsigned index) const {return detail.operands[index];}
    };
    csh handle=0;
    cs_insn* ins=nullptr;
    std::span<const uint8_t> bytes;
    Addr base;
    static int reg(unsigned r) {
        if(r>=ARM64_REG_X0 && r<=ARM64_REG_X28) return r-ARM64_REG_X0;
        if(r>=ARM64_REG_W0 && r<=ARM64_REG_W30) return r-ARM64_REG_W0;
        if(r==ARM64_REG_FP) return 29;
        if(r==ARM64_REG_LR) return 30;
        return -1;
    }
    static int id(const cs_arm64_op& op) {return op.type==ARM64_OP_REG?reg(op.reg):-1;}
    std::optional<Op> read(Addr pc) {
        if(pc<base || pc-base>=bytes.size() || bytes.size()-(pc-base)<4) return {};
        auto* p=bytes.data()+(pc-base);
        size_t n=4;
        Addr address=pc;
        if(!cs_disasm_iter(handle,&p,&n,&address,ins) || n) return {};
        return Op{pc,ins->id,ins->detail->arm64};
    }
    std::optional<Op> definition(Addr start,Addr end,int r) {
        if(r<0) return {};
        for(Addr pc=end;pc>start;) {
            pc-=4;
            auto o=read(pc);
            if(!o) return {};
            // 比较指令写标志位，不覆盖第一个参与比较的通用寄存器。
            if(o->kind==ARM64_INS_CMP || o->kind==ARM64_INS_CMN || o->kind==ARM64_INS_TST) continue;
            for(unsigned i=0;i<o->detail.op_count;i++) {
                auto& v=(*o)[i];
                if(id(v)==r && (v.access&CS_AC_WRITE)) return o;
                if(v.type==ARM64_OP_MEM && o->detail.writeback && reg(v.mem.base)==r) return {};
            }
        }
        return {};
    }
    std::optional<Addr> constant(Addr start,Addr end,int r,unsigned depth=0) {
        if(depth>4) return {};
        auto d=definition(start,end,r);
        if(!d || d->detail.op_count<2) return {};
        auto& op=*d;
        if((op.kind==ARM64_INS_ADR || op.kind==ARM64_INS_ADRP || op.kind==ARM64_INS_MOV) &&
           op[1].type==ARM64_OP_IMM) return Addr(op[1].imm);
        if(op.kind==ARM64_INS_MOV) return constant(start,op.pc,id(op[1]),depth+1);
        if(op.kind==ARM64_INS_ADD && op.detail.op_count==3 && op[2].type==ARM64_OP_IMM && !op[2].shift.value) {
            auto v=constant(start,op.pc,id(op[1]),depth+1);
            if(v) return *v+op[2].imm;
        }
        return {};
    }
    unsigned limit(Addr start,Addr load,int index) {
        if(index<0) return 0;
        for(Addr pc=load;pc>start && load-pc<160;) {
            auto op=read(pc-=4);
            if(!op) break;
            auto& o=*op;
            if(o.detail.op_count<2 || id(o[0])!=index) continue;
            if(o.kind==ARM64_INS_CMP && o[1].type==ARM64_OP_IMM && !o[1].shift.value &&
               o[1].imm>=0 && o[1].imm<=4095) {
                for(Addr a=pc+4;a<load && a<=pc+20;a+=4) {
                    auto b=read(a);
                    if(!b || b->detail.update_flags) break;
                    if(b->kind!=ARM64_INS_B) continue;
                    if(b->detail.cc==ARM64_CC_HI) return unsigned(o[1].imm)+1;
                    if(b->detail.cc==ARM64_CC_HS) return unsigned(o[1].imm);
                }
                break;
            }
            if((o.kind==ARM64_INS_MOV || o.kind==ARM64_INS_UXTW || o.kind==ARM64_INS_SXTW) && id(o[1])>=0)
                index=id(o[1]);
            else if(o[0].access&CS_AC_WRITE) break;
        }
        return 0;
    }
public:
    JumpReader(std::span<const uint8_t> image,Addr b):bytes(image),base(b) {
        if(cs_open(CS_ARCH_ARM64,CS_MODE_ARM,&handle)!=CS_ERR_OK) throw std::runtime_error("capstone open");
        if(cs_option(handle,CS_OPT_DETAIL,CS_OPT_ON)!=CS_ERR_OK || !(ins=cs_malloc(handle))) {
            cs_close(&handle);
            throw std::runtime_error("capstone detail");
        }
    }
    ~JumpReader() {cs_free(ins,1);cs_close(&handle);}
    JumpReader(const JumpReader&)=delete;
    JumpReader& operator=(const JumpReader&)=delete;
    // 短函数经 BR 转发参数。跟踪所有可达分支，包含从后续基本块返回的边。
    // 各路径合流取交集，调用后的寄存器及 32 位写入均不能证明仍是原始地址。
    bool argument_tail(Addr start,Addr end,Addr pc,unsigned r) {
        if(start<base || pc<start || pc>=end || end-start>256*4 || ((start|pc|end)&3) ||
           end-base>bytes.size() || r>=29) return false;
        std::array<std::optional<uint32_t>,256> incoming{};
        std::array<Addr,256> queue{};
        std::array<bool,256> queued{};
        unsigned begin=0,finish=0;
        auto merge=[&](Addr to,uint32_t mask) {
            if(to<start || to>=end) return;
            auto k=(to-start)/4;
            auto& at=incoming[k];
            if(at && (*at&mask)==*at) return;
            at=at.value_or(mask)&mask;
            if(!queued[k]) queue[finish++%queue.size()]=to;
            queued[k]=true;
        };
        merge(start,255);
        while(begin!=finish) {
            Addr pos=queue[begin++%queue.size()];
            queued[(pos-start)/4]=false;
            if(pos==pc) continue;
            auto state=incoming[(pos-start)/4];
            auto o=read(pos);
            if(!o) return false;
            const auto& op=*o;
            if(op.kind==ARM64_INS_RET || op.kind==ARM64_INS_RETAB) continue;
            if(op.kind==ARM64_INS_BR) return false;
            if(op.kind==ARM64_INS_B || op.kind==ARM64_INS_CBZ || op.kind==ARM64_INS_CBNZ ||
               op.kind==ARM64_INS_TBZ || op.kind==ARM64_INS_TBNZ) {
                if(!op.detail.op_count) return false;
                auto& dest=op[op.detail.op_count-1];
                if(dest.type!=ARM64_OP_IMM || (dest.imm&3)) return false;
                auto target=Addr(dest.imm);
                merge(target,*state);
                if(op.kind==ARM64_INS_B && op.detail.cc==ARM64_CC_INVALID) continue;
            }
            uint32_t mask=*state;
            cs_regs inputs{},outputs{};
            uint8_t ni=0,no=0;
            if(cs_regs_access(handle,ins,inputs,&ni,outputs,&no)!=CS_ERR_OK) return false;
            for(unsigned k=0;k<no;k++) {
                int dst=reg(outputs[k]);
                if(dst>=0) mask&=~(1u<<dst);
            }
            if(op.kind==ARM64_INS_BL || op.kind==ARM64_INS_BLR || op.kind==ARM64_INS_SVC) mask=0;
            if(op.kind==ARM64_INS_MOV && op.detail.op_count==2) {
                int dst=id(op[0]),src=id(op[1]);
                if(dst>=0 && dst<29 && src>=0 && src<29 && op[0].reg>=ARM64_REG_X0 &&
                   op[1].reg>=ARM64_REG_X0 && (*state&(1u<<src))) mask|=1u<<dst;
            }
            merge(pos+4,mask);
        }
        return (incoming[(pc-start)/4].value_or(0)&(1u<<r))!=0;
    }
    // 静态函数指针表可能也含函数内部标签。先查重定位，避免将内部跳转误判为尾调用。
    template<class Pointer>
    bool loaded_tail(Addr start,Addr end,Addr pc,unsigned r,Pointer pointer) {
        if(start<base || pc<start || pc>=end || end-base>bytes.size() || ((start|end|pc)&3) || r>=29)
            return false;
        auto d=definition(start,pc,r);
        if(!d) return false;
        if(d->kind==ARM64_INS_MOV && d->detail.op_count==2) {
            int src=id((*d)[1]);
            if(src<0 || src>=29) return false;
            d=definition(start,d->pc,src);
            if(!d) return src<8;
        }
        bool pair=d->kind==ARM64_INS_LDP;
        if(!pair && d->kind!=ARM64_INS_LDR && d->kind!=ARM64_INS_LDUR) return false;
        auto& o=*d;
        if(o.detail.op_count<(pair?3:2) || o[0].reg<ARM64_REG_X0 || o[pair?2:1].type!=ARM64_OP_MEM)
            return false;
        const auto mem=o[pair?2:1].mem;
        const int address=reg(mem.base);
        if(address<0 || address>=29) return false;
        if(reg(mem.index)<0) return true;
        auto table=constant(start,o.pc,address);
        if(!table || *table<base || *table-base>=bytes.size()) return true;
        Addr off=*table-base;
        for(unsigned i=0;i<256 && bytes.size()-off>=8;i++,off+=8) {
            auto value=pointer(off);
            if(value>=start && value<end) return false;
        }
        return true;
    }
    std::set<Addr> targets(Addr start,Addr end,Addr pc,unsigned r) {
        if(start<base || end<=start || pc<start || pc>=end || end-base>bytes.size() ||
           ((start|end|pc)&3) || r>=31) return {};
        auto add=definition(start,pc,r);
        if(!add || add->kind!=ARM64_INS_ADD || add->detail.op_count!=3) return {};
        auto& sum=*add;
        auto shift=sum[2].shift.value;
        if(shift>4 || (shift && sum[2].shift.type!=ARM64_SFT_LSL)) return {};
        for(unsigned src:{2u,1u}) {
            if(src==1 && shift) break;
            auto load=definition(start,add->pc,id(sum[src]));
            if(!load || load->detail.op_count!=2 || (*load)[1].type!=ARM64_OP_MEM) continue;
            unsigned width=0;
            bool sign=false;
            switch(load->kind) {
            case ARM64_INS_LDRSB: sign=true; [[fallthrough]];
            case ARM64_INS_LDRB: width=1;break;
            case ARM64_INS_LDRSH: sign=true; [[fallthrough]];
            case ARM64_INS_LDRH: width=2;break;
            case ARM64_INS_LDRSW: sign=true; [[fallthrough]];
            case ARM64_INS_LDR: width=4;break;
            default: continue;
            }
            auto mem=(*load)[1].mem;
            if(reg(mem.index)<0 || mem.disp || (load->kind==ARM64_INS_LDR && (*load)[0].reg>=ARM64_REG_X0))
                continue;
            const auto scale=(*load)[1].shift.value;
            if(scale>2 || (1u<<scale)!=width) continue;
            auto table=constant(start,load->pc,reg(mem.base));
            auto anchor=constant(start,add->pc,id(sum[3-src]));
            auto count=limit(start,load->pc,reg(mem.index));
            if(!table || !anchor || *table<base || *table-base>=bytes.size()) continue;
            const auto available=(bytes.size()-(*table-base))/width;
            if(count>available) continue;
            // 与原转换器保持一致。未找出显式上界时最多检查 256 项，遇到第 5 个无效项就停止。
            // 不读截断表，不把越界项作为标签，未匹配的地址交由运行时判断。
            unsigned misses=0;
            std::set<Addr> result;
            for(unsigned i=0;i<(count?count:256);i++) {
                if(i>=available) return {};
                Addr v=0;
                for(unsigned j=0;j<width;j++) v|=Addr(bytes[*table-base+i*width+j])<<(8*j);
                if(sign && (v&(Addr{1}<<(8*width-1)))) v|=~Addr{0}<<(8*width);
                const Addr target=*anchor+(v<<shift);
                if(target<start || target>=end || (target&3)) {
                    if(count) return {};
                    if(++misses>4) break;
                    continue;
                }
                result.insert(target);
            }
            return result;
        }
        return {};
    }
};
}
