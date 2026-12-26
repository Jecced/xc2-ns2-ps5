// SPDX-License-Identifier: GPL-3.0-or-later
// 对应 nxrecomp 的普通跳转和系统调用。只有确认目标范围后才产生标签或外部引用。
#pragma once
#include "nx_memory.hpp"
namespace xc::compiler::nx {
inline constexpr char returnHelpers[]=R"(
extern "C" uint64_t xc_pacibsp(uint64_t,uint64_t);
extern "C" uint64_t xc_autibsp(uint64_t,uint64_t);
extern "C" void xc_retab(uint64_t,uint64_t);
extern "C" bool xc_local_event(bool);
)";
inline constexpr char authDeclarations[]=R"(
extern "C" uint64_t xc_pacia(uint64_t,uint64_t);
extern "C" uint64_t xc_autia(uint64_t,uint64_t);
extern "C" uint64_t xc_pacga(uint64_t,uint64_t);
)";
inline string hex_digits(uint64_t a) {
    char buf[16];
    auto end=std::to_chars(buf,buf+sizeof buf,a,16).ptr;
    return string(buf,end);
}
struct Flow {
    uint64_t start,end;
    uint64_t label=0,call=0;
    bool jumps=false,calls=false,dispatch=false,terminates=false;
    bool extraAuth=false,storeTag=false,metadata=false;
    string metadata_pc(unsigned rd) {
        metadata=true;
        return put(rd,"xc_metadata_pc("+reg(rd)+")");
    }
    string authenticate(unsigned rd,unsigned modifier,bool verify,bool keyB) {
        extraAuth=!keyB;
        const char* helper=verify?(keyB?"xc_autibsp":"xc_autia"):(keyB?"xc_pacibsp":"xc_pacia");
        return put(rd,string(helper)+"("+reg(rd)+", "+reg(modifier,true,true)+")");
    }
    string jump(uint64_t target,bool link) {
        terminates=!link;
        if(!link && target>=start && target<end) {
            label=target;
            jumps=true;
            return "goto L_"+hex_digits(target)+";";
        }
        calls=true;
        call=target;
        auto stmt="f_"+hex_digits(target)+"(c);";
        return link?stmt:"{ "+stmt+" return; }";
    }
    string instruction(uint32_t w,uint64_t pc) {
        const unsigned rt=w&31,rn=(w>>5)&31;
        const string test=(w&(1u<<24))?" != 0) ":" == 0) ";
        auto branch=[&](unsigned width) {
            auto text=jump(pc+4*signed_field(w>>5,width),false);
            terminates=false;
            return text;
        };
        if((w&0x7c000000)==0x14000000) {
            const bool link=w>>31;
            auto body=jump(pc+4*signed_field(w,26),link);
            return link?"c->x[30] = "+literal(pc+4)+"; "+body:body;
        }
        if((w&0xff000010)==0x54000000)
            return "if (cond(c, "+to_string(w&15)+")) "+branch(19);
        if((w&0x7e000000)==0x34000000) return "if ("+reg(rt,w>>31)+test+branch(19);
        if((w&0x7e000000)==0x36000000)
            return "if ((("+reg(rt)+" >> "+to_string(((w>>26)&32)|((w>>19)&31))+") & 1)"+test+branch(14);
        if(w==0xd50320ff) return metadata_pc(30);
        if(w==0xd503237f) return "c->x[30] = xc_pacibsp(c->x[30], c->x[31]);";
        if(w==0xd50323ff) return "c->x[30] = xc_autibsp(c->x[30], c->x[31]);";
        if(w==0xd503233f || w==0xd50323bf) return authenticate(30,31,w==0xd50323bf,false);
        if(w==0xd503219f || w==0xd50321df) return authenticate(17,16,true,w==0xd50321df);
        if(w==0xd65f0fff) {
            terminates=true;
            return "return xc_retab(c->x[30], c->x[31]);";
        }
        if(w==0xd65f03c0) {terminates=true;return "return;";}
        if((w&0xfffffc1f)==0xd63f0000)
            return "{ uint64_t t = "+reg(rn)+"; c->x[30] = "+literal(pc+4)+"; call_indirect(c, t); }";
        if((w&0xfffffc1f)==0xd61f0000) {
            dispatch=terminates=true;
            return "{ jt = "+reg(rn)+"; goto L_dispatch; }";
        }
        if(w==0xd503201f) return ";";
        if(w==0xd503203f) return "nx_spin_hint(0);";
        if(w==0xd50320bf) return "xc_local_event(true);";
        if(w==0xd503205f) return "if (!xc_local_event(false)) nx_spin_hint(1);";
        // 静态编译的代码只执行链接器登记的目标。对映射的来宾存储刷新对应缓存行。
        if((w&0xffffffe0u)==0xd50b7e20 || (w&0xffffffe0u)==0xd50b7520)
            return "__builtin_ia32_clflush((const void*)"+reg(rt)+");";
        if((w&0xffe0001f)==0xd4000001) return "guest_svc(c, 0x"+hex_digits((w>>5)&65535)+");";
        if((w&0xffe0001f)==0xd4200000) return "guest_trap(\"brk\", "+literal(pc)+");";
        switch(w&0xffffffe0u) {
        case 0xd53bd040: return put(rt,"c->tpidr");
        case 0xd53bd060: return put(rt,"c->tpidrro");
        case 0xd51bd040: return "c->tpidr = "+reg(rt)+";";
        case 0xd53b00e0: return put(rt,"0x10ULL");
        case 0xd53b0020: return put(rt,"0x8444c004ULL");
        case 0xd53b4400: return put(rt,"c->fpcr");
        case 0xd53b4420: return put(rt,"c->fpsr");
        case 0xd51b4400: return "c->fpcr = "+reg(rt)+" & 0x07f70000ULL;";
        case 0xd51b4420: return "c->fpsr = "+reg(rt)+" & 0xf800009fULL;";
        case 0xd53b4200: return put(rt,"get_nzcv(c)");
        case 0xd51b4200: return "set_nzcv(c, (int)("+reg(rt)+" >> 28));";
        }
        switch(w&0xfffff0ffu) {
        case 0xd50330bf: case 0xd503309f: return "__atomic_thread_fence(__ATOMIC_SEQ_CST);";
        case 0xd503305f: return "c->ex_addr = ~0ULL;";
        case 0xd50330df: return ";";
        }
        const auto key="0x"+hex_digits((w>>5)&65535);
        if((w&0xfff00000)==0xd5300000) return put(rt,"guest_mrs(c, "+key+")");
        if((w&0xfff00000)==0xd5100000) return "guest_msr(c, "+key+", "+reg(rt)+");";
        return {};
    }
};
}
