// SPDX-License-Identifier: GPL-3.0-or-later
// 参照 nxrecomp/lift/a64.py 的 AdvSIMD 解码。操作符对应运行时 neon.h 的枚举。
#pragma once
#include "nx_float.hpp"
#include "nx_vector_math.hpp"
#include "nx_vector_shift.hpp"
#include "nx_flow.hpp"
namespace xc::compiler::nx {
inline string vector_op(uint32_t w) {
    if((w&0x8e000000)!=0x0e000000) return {};
    const unsigned rd=w&31,rn=(w>>5)&31,rm=(w>>16)&31,sz=(w>>22)&1,size=(w>>22)&3;
    const bool q=w&(1u<<30),u=w&(1u<<29),scalar=w&(1u<<28),a=w&(1u<<23);
    if(scalar && !q) return {};
    if((w&0xfffffc00)==0x5ef1b800)
        return "{ V128 r = nx::vzero(); r.u64[0] = "+vec(rn)+".u64[0] + "+vec(rn)+".u64[1]; "+vec(rd)+" = r; }";
    const unsigned shiftOp=(w>>11)&31;
    if((w&(1u<<24)) || (shiftOp>=9 && shiftOp<=11) || shiftOp==18) {
        auto shift=vector_shift(w);
        if(!shift.empty()) return shift;
    }
    // ARMv8 扩展按原寄存器次序调用 nxrecomp/cxx.h。此处只处理指令编码和参数类型。
    const unsigned extension=(w>>12)&7;
    if((w&0xffffcc00)==0x4e284800) {
        static constexpr const char* names[]={"aese","aesd","aesmc","aesimc"};
        auto d=vec(rd);
        return d+" = nx::"+names[extension-4]+"("+(extension<6?d+", ":"")+vec(rn)+");";
    }
    if((w&0xffffcc00)==0x5e280800 && extension<3) {
        if(!extension) return "{ V128 r = nx::vzero(); r.u32[0] = nx::sha1h("+vec(rn)+".u32[0]); "+vec(rd)+" = r; }";
        return vec(rd)+" = nx::"+(extension==1?"sha1su1":"sha256su0")+"("+vec(rd)+", "+vec(rn)+");";
    }
    if((w&0xffe08c00)==0x5e000000 && extension<7) {
        static constexpr const char* names[]={"sha1c","sha1p","sha1m","sha1su0","sha256h","sha256h2","sha256su1"};
        return vec(rd)+" = nx::"+names[extension]+"("+vec(rd)+", "+vec(rn)+(extension<3?".u32[0]":"")+", "+vec(rm)+");";
    }
    if((w&0xbfe0fc00)==0x0ee0e000) {
        auto lane=".u64["+to_string(q)+"]";
        return vec(rd)+" = nx::clmul64("+vec(rn)+lane+", "+vec(rm)+lane+");";
    }
    if(!scalar) {
        auto math=vector_math(w);
        if(!math.empty()) return math;
    }
    if((w&0x9ff80c00)==0x0f000400) {
        const unsigned imm=(((w>>16)&7)<<5)|rn,mode=(w>>12)&15;
        if((mode&1) && mode<=11 && !scalar) {
            unsigned bits=mode<8?32:16;
            auto n=to_string(bits),lane="r.u"+n+"[k]",v=hex_digits(imm<<(8*((mode>>1)&3)));
            return "{ V128 r = "+vec(rd)+"; for (int k = 0; k < "+to_string((q?128:64)/bits)+"; k++) "+
                   lane+" = "+lane+(u?" & ":" | ")+"uint"+n+"_t("+(u?"~":"")+"0x"+v+"ull); "+
                   (q?"":"r.u64[1] = 0; ")+vec(rd)+" = r; }";
        }
        uint64_t value=0;
        if(mode==15) {
            double v=fp_value(imm);
            value=u?std::bit_cast<uint64_t>(v):std::bit_cast<uint32_t>(float(v))*0x100000001ULL;
        } else if(mode==14) {
            if(u) {
                for(unsigned i=0;i<8;i++) if(imm&(1u<<i)) value|=uint64_t{255}<<(i*8);
            } else value=imm*0x0101010101010101ULL;
        } else if(mode==8 || mode==10) {
            value=((imm<<(mode==8?0:8))^(u?65535u:0))*0x0001000100010001ULL;
        } else if(!(mode&1) || mode==13) {
            uint32_t v=mode==12?(imm<<8)|255:mode==13?(imm<<16)|65535:imm<<(4*mode);
            value=(u?~v:v)*0x100000001ULL;
        } else return {};
        return "{ "+vec(rd)+".d[0] = "+literal(value)+"; "+vec(rd)+".d[1] = "+(q?literal(value):"0")+"; }";
    }
    const auto key=w&0xbfe0fc00u;
    if(key==0x0ea01c00 && rn==rm)
        return "{ V128 t = "+vec(rn)+"; "+(q?"":"t.d[1] = 0;")+" "+vec(rd)+" = t; }";
    if(key==0x0e201c00 || key==0x2e201c00 || key==0x0e601c00 || key==0x0ea01c00 || key==0x0ee01c00) {
        const char* ops[]={"a & b","a & ~b","a | b","a | ~b","a ^ b"};
        string body;
        for(unsigned k=0;k<1u+q;k++) {
            auto lane=".d["+to_string(k)+"]";
            body+="{ uint64_t a = "+vec(rn)+lane+", b = "+vec(rm)+lane+"; t"+lane+" = "+ops[size+4*u]+"; } ";
        }
        return "{ V128 t; t.d[1] = 0; "+body+" "+vec(rd)+" = t; }";
    }
    auto lanes=[&](unsigned es){return to_string(scalar?1:(q?16:8)>>es);};
    auto args=[&](unsigned k){return "&"+vec(rd)+", &"+vec(rn)+", &"+vec(k)+", ";};
    auto pair="&"+vec(rd)+", &"+vec(rn)+", ";
    const auto fcount=lanes(sz+2),s=to_string(size),z=to_string(sz),half=to_string(q);
    const unsigned op=(w>>11)&31,minor=(w>>12)&15;
    if(!(w&(1u<<24))) {
        if(w&(1u<<21)) {
            if(w&1024) {
                if(op>=24) {
                    static constexpr const char* f[4][8]={
                        {"MAXNM","MLA","ADD",nullptr,"CMEQ",nullptr,"MAX","RECPS"},
                        {"MINNM","MLS","SUB",nullptr,nullptr,nullptr,"MIN","RSQRTS"},
                        {nullptr,nullptr,"ADDP","MUL","CMGE",nullptr,nullptr,"DIV"},
                        {nullptr,nullptr,"ABD",nullptr,"CMGT",nullptr,nullptr,nullptr}};
                    auto name=f[2*u+a][op-24];
                    if(!name || (scalar && u && !a && op==26)) return {};
                    return "v_f3v("+args(rm)+"F_"+name+", "+z+", "+fcount+");";
                }
                if(op==3 && u && size) return "v_bitsel("+args(rm)+s+", "+half+");";
                string name;
                switch(op) {
                case 1: name=u?"UQADD":"SQADD"; break;
                case 5: name=u?"UQSUB":"SQSUB"; break;
                case 6: name=u?"CMHI":"CMGT"; break;
                case 7: name=u?"CMHS":"CMGE"; break;
                case 16: name=u?"SUB":"ADD"; break;
                case 17: name=u?"CMEQ":"CMTST"; break;
                case 18: if(u || size==3) return {}; name="MLA"; break;
                case 19: if(u) return {}; name="MUL"; break;
                default: return {};
                }
                return "v_i3v("+args(rm)+"I_"+name+", "+s+", "+lanes(size)+");";
            }
            if((rm>>1)==0 && (w&2048)) {
                const unsigned k=(w>>12)&31;
                if((k==24 || k==25) && !scalar) {
                    const int modes[]={0,2,3,4,1,0,-1,0};
                    int mode=modes[4*u+2*a+k-24];
                    if(mode>=0) return "v_frint("+pair+to_string(mode)+", "+z+", "+fcount+");";
                }
                string name;
                if(k==15 && a) name=u?"NEG":"ABS";
                if(k==31 && u && a) name="SQRT";
                if(k==29) name=a?(u?"RSQRTE":"RECPE"):(u?"UCVTF":"SCVTF");
                if(k==27 && a) name=u?"CVTZU":"CVTZS";
                if(k==13 && a) name=u?"CMLE0":"CMEQ0";
                if(k==12 && a) name=u?"CMGE0":"CMGT0";
                if(k==14 && !u && a) name="CMLT0";
                if(!name.empty()) return "v_f1v("+pair+"F1_"+name+", "+z+", "+fcount+");";
                if(!u && k==18 && !scalar && size<3) return "v_xtn("+pair+s+", "+half+");";
                if(k==5 && !size) name=u?"NOT":"CNT";
                if(k==11) name=u?"NEG":"ABS";
                if(!u && k==9) name="CMEQ0";
                if(!u && !k) name="REV64";
                if(!name.empty()) return "v_i1v("+pair+"I1_"+name+", "+s+", "+lanes(size)+");";
            }
            if(!(w&2048) && !scalar && size<3 && (minor==12 || minor==8 || minor==10))
                return "v_mull("+args(rm)+s+", "+half+", "+to_string(u)+", "+to_string(minor==12?0:minor==8?1:2)+", -1);";
            if((rm>>1)==8 && (w&2048)) {
                const unsigned k=(w>>12)&31;
                if(scalar && u && k==13) {
                    string member=sz?".df":".f";
                    return string("{ ")+(sz?"double":"float")+" t = "+vec(rn)+member+"[0] + "+vec(rn)+member+
                           "[1]; vzero(&"+vec(rd)+"); "+vec(rd)+member+"[0] = t; }";
                }
                if(!scalar && u && q && !a && (k==12 || k==15))
                    return "v_fred32("+pair+z+", "+to_string(k==12)+");";
                if(!scalar && !u && k==27 && size<3 && (size<2 || q))
                    return "v_addv("+pair+s+", "+lanes(size)+");";
            }
            return {};
        }
        if(w&32768) return {};
        if(w&1024) {
            if(!(rm&15)) return {};
            unsigned es=std::countr_zero(rm);
            auto e=to_string(es),i=to_string(rm>>(es+1)),src="vget(&"+vec(rn)+", "+e+", "+i+")";
            if(scalar) {
                if(u || op) return {};
                return "{ uint64_t t = "+src+"; vzero(&"+vec(rd)+"); vset(&"+vec(rd)+", "+e+", 0, t); }";
            }
            if(u) return "vset(&"+vec(rd)+", "+e+", "+i+", vget(&"+vec(rn)+", "+e+", "+to_string(op>>es)+"));";
            if(op<=1) return "v_dup(&"+vec(rd)+", "+(op?reg(rn):src)+", "+e+", "+lanes(es)+");";
            if(op==3) return "vset(&"+vec(rd)+", "+e+", "+i+", "+reg(rn)+");";
            if(op==7) return put(rd,src);
            if(op==5) return put(rd,"vsext("+src+", "+e+")",q);
            return {};
        }
        if(scalar) return {};
        if(u) return "v_ext("+args(rm)+to_string(op)+", "+half+");";
        if(!(op&1)) return "v_tbl(c, "+to_string(rd)+", "+to_string(rn)+", "+to_string((op>>2)+1)+
                            ", "+to_string(rm)+", "+half+", "+to_string((op>>1)&1)+");";
        return "v_perm("+args(rm)+to_string(op>>1)+", "+s+", "+lanes(size)+");";
    }
    if(!(w&1024)) {
        if(!scalar && (size==1 || size==2)) {
            const auto idx=to_string((((w>>11)&1)<<(3-size))|(((w>>20)&3)>>(size-1)));
            auto prefix=args(size==1?rm&15:rm)+s+", ";
            if(minor==10 || minor==2 || minor==6)
                return "v_mull("+prefix+half+", "+to_string(u)+", "+to_string(minor==10?0:minor==2?1:2)+", "+idx+");";
            if((!u && minor==8) || (u && (minor==0 || minor==4)))
                return "v_mul_elem("+prefix+idx+", "+to_string(u?(minor?2:1):0)+", "+lanes(size)+");";
        }
        if(u || !a || (minor!=9 && minor!=1 && minor!=5)) return {};
        unsigned idx=sz?op&1:((op&1)<<1)|((w>>21)&1);
        return "v_f3e("+args(rm)+to_string(idx)+", F_"+(minor==9?"MUL":minor==1?"MLA":"MLS")+
               ", "+z+", "+to_string(scalar?1:q?(sz?2:4):2)+");";
    }
    unsigned imm=(w>>16)&127;
    if(imm<8) return {};
    unsigned es=std::bit_width(imm)-4;
    auto left=to_string(imm-(8u<<es)),right=to_string((16u<<es)-imm),e=to_string(es);
    if(op==20 && !scalar && es<3) return "v_shll("+pair+left+", "+e+", "+to_string(u)+", "+half+");";
    if(op==10 && !u) return "v_shift("+pair+left+", "+e+", 0, "+lanes(es)+");";
    if(!op) return "v_shift("+pair+right+", "+e+", "+to_string(u?2:1)+", "+lanes(es)+");";
    if(es<3 && (op==18 || op==19 || (u && (op==16 || op==17)))) {
        auto params=pair+right+", "+e+", "+to_string(op&1)+", "+to_string(!(u && op>=18))+", "+to_string(!u);
        return scalar?"v_qshrn_s("+params+");":"v_qshrn("+params+", "+half+");";
    }
    return {};
}
}
