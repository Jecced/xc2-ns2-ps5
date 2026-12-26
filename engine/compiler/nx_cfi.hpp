// SPDX-License-Identifier: GPL-3.0-or-later
// 参照 nxrecomp/eh.py 和 ehtables.py，保留 ABI 3 帧行以外的返回地址状态及寄存器规则。
#pragma once
#include "nx_unwind.hpp"
#include <nxrecomp/ctx.h>
#include <array>
#include <utility>
namespace xc::compiler::unwind {
inline int32_t narrow(Word v) {
    auto x=std::bit_cast<int64_t>(v);
    check(x>=INT32_MIN && x<=INT32_MAX,"CFA offset overflow");
    return int32_t(x);
}
inline int32_t alignedOffset(Word v) {
    // 先验证原始操作数，避免乘法溢出后看似在合法范围内。
    auto units=std::bit_cast<int64_t>(v);
    check(units>=-536870911 && units<=536870912,"CFA scaled offset overflow");
    return int32_t(units*(-4));
}
struct Cfi {
    struct Move {uint32_t row;uint8_t from,to;};
    struct Flags {bool signedReturn,keyB;};
    std::vector<NxCfiRow> rows;
    std::vector<NxCfiSaved> saved;
    std::vector<Move> moves;
    std::vector<Flags> flags;
    void append(std::span<const uint8_t> data,Word base,const Frame& frame) {
        struct Rule {int32_t offset=0;int source=-1;bool present=false;};
        struct State {
            uint8_t reg=31;
            int32_t offset=0;
            bool signedReturn=false;
            std::array<Rule,96> rules{};
        } state,initial;
        std::vector<State> stack;
        auto reg=[](Word r) {
            check(r<=31 || (r>=64 && r<=95),"bad CFI register");
            return uint8_t(r);
        };
        Word pc=frame.start;
        auto emit=[&] {
            check(rows.size()<4000000 && saved.size()<16000000,"unwind size limit");
            const auto idx=uint32_t(rows.size());
            NxCfiRow row{base+pc,state.reg,0,state.offset,uint32_t(saved.size())};
            for(unsigned r=0;r<state.rules.size();r++) {
                auto& rule=state.rules[r];
                if(!rule.present) continue;
                if(rule.source>=0) moves.push_back({idx,uint8_t(rule.source),uint8_t(r)});
                else {
                    saved.push_back({uint8_t(r),rule.offset});
                    ++row.nsaved;
                }
            }
            rows.push_back(row);
            flags.push_back({state.signedReturn,frame.common.keyB});
        };
        auto run=[&](Word at,Word end,bool header) {
            Reader rd(data,at);
            rd=rd.take(end-at);
            auto advance=[&](Word delta) {
                check(!header && delta<=frame.end-pc,"out of range CFI advance");
                if(delta) emit();
                pc+=delta;
            };
            auto offset=[&](uint8_t r,Word units) {
                check(r!=31,"invalid saved register");
                state.rules[r]={alignedOffset(units),-1,true};
            };
            while(rd.pos<rd.end) {
                unsigned op=rd.fixed(1);
                if(op>=0xc0) {
                    auto r=reg(op&63);
                    state.rules[r]=initial.rules[r];
                } else if(op>=0x80) offset(reg(op&63),rd.leb());
                else if(op>=0x40) advance(op&63);
                else switch(op) {
                case 0: break;
                case 1: advance(rd.relative(4)-pc); break;
                case 2: case 3: case 4: advance(rd.fixed(1u<<(op-2))); break;
                case 5: case 0x11: case 0x2f: {
                    auto r=reg(rd.leb());
                    auto units=rd.leb(op==0x11);
                    offset(r,op==0x2f?-units:units);
                    break;
                }
                case 6: case 7: case 8: {
                    auto r=reg(rd.leb());
                    state.rules[r]=op==6?initial.rules[r]:Rule{};
                    break;
                }
                case 9: {
                    auto dst=reg(rd.leb()),src=reg(rd.leb());
                    state.rules[dst]={0,src,true};
                    break;
                }
                case 10:
                    check(stack.size()<64,"CFI stack limit");
                    stack.push_back(state);
                    break;
                case 11:
                    check(!stack.empty(),"CFI stack underflow");
                    state=stack.back();
                    stack.pop_back();
                    break;
                case 12: case 0x12: case 13:
                    state.reg=reg(rd.leb());
                    check(state.reg<=31,"bad CFA base");
                    if(op!=13) state.offset=op==12?narrow(rd.leb()):alignedOffset(rd.leb(true));
                    break;
                case 14: state.offset=narrow(rd.leb());break;
                case 0x13: state.offset=alignedOffset(rd.leb(true));break;
                case 0x2d: state.signedReturn=!state.signedReturn;break;
                case 0x2e: rd.leb();break;
                default: throw std::runtime_error("unsupported CFI instruction");
                }
            }
        };
        const auto first=rows.size();
        run(frame.common.program,frame.common.end,true);
        initial=state;
        run(frame.program,frame.limit,false);
        if(pc<frame.end || first==rows.size()) emit();
    }
};
}
