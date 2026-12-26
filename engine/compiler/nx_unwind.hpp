// SPDX-License-Identifier: GPL-3.0-or-later
// 参照 nxrecomp/eh.py。只接收 XC2 3.0.1 实际使用的帧编码，所有偏移以模块为基准。
#pragma once
#include <bit>
#include <cstdint>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>
namespace xc::compiler::unwind {
using Word=uint64_t;
inline void check(bool valid,const char* reason) {
    if(!valid) throw std::runtime_error(reason);
}
struct Reader {
    std::span<const uint8_t> bytes;
    Word pos,end;
    Reader(std::span<const uint8_t> data,Word at):bytes(data),pos(at),end(data.size()) {
        check(at<=end,"exception table offset");
    }
    Reader take(Word length) {
        check(length<=end-pos,"exception table truncated");
        auto part=*this;
        pos+=length;
        part.end=pos;
        return part;
    }
    Word fixed(unsigned width) {
        check(width && width<=8 && width<=end-pos,"bad fixed field");
        Word value=0;
        for(unsigned i=0;i<width;i++) value|=Word(bytes[pos++])<<(8*i);
        return value;
    }
    Word leb(bool sign=false) {
        Word value=0;
        for(unsigned shift=0;shift<64;shift+=7) {
            const auto v=fixed(1);
            if(shift==63) check(v==0 || v==(sign?127:1),"LEB128 overflow");
            value|=(v&127)<<shift;
            if(!(v&128)) {
                if(sign && (v&64) && shift<57) value|=~Word{0}<<(shift+7);
                return value;
            }
        }
        throw std::runtime_error("invalid LEB128");
    }
    Word relative(unsigned width) {
        const auto at=pos;
        auto v=fixed(width);
        if(width<8 && v>>(width*8-1)) v|=~Word{0}<<(width*8);
        auto target=at+v;
        check(target<bytes.size(),"invalid relative offset");
        return target;
    }
};
struct Common {
    bool keyB=false,lsda=false;
    Word program=0,end=0;
};
struct Frame {
    Word start,end,lsda,program,limit;
    Common common;
};
inline Common common(std::span<const uint8_t> data,Word offset) {
    Reader src(data,offset);
    auto rd=src.take(src.fixed(4));
    check(rd.fixed(4)==0 && rd.fixed(1)==1,"invalid CIE header");
    std::string kind;
    for(Word v;(v=rd.fixed(1));) {
        check(kind.size()<8,"invalid CIE augmentation");
        kind.push_back(char(v));
    }
    check(kind=="zR" || kind=="zRB" || kind=="zPLRB","unsupported CIE augmentation");
    check(rd.leb()==1 && rd.leb(true)==Word(-4) && rd.fixed(1)==30,"unsupported CIE alignment");
    auto extra=rd.take(rd.leb());
    if(kind=="zPLRB") {
        check(extra.fixed(1)==0x9c,"unsupported personality");
        extra.relative(8);
        check(extra.fixed(1)==0x1c,"unsupported LSDA");
    }
    check(extra.fixed(1)==0x1b && extra.pos==extra.end,"unsupported FDE encoding");
    return {kind.back()=='B',kind=="zPLRB",rd.pos,rd.end};
}
template<class Module>
std::vector<Frame> frames(const Module& image) {
    std::map<Word,Common> known;
    std::vector<Frame> out;
    for(auto [location,offset]:image.unwind_table()) {
        Reader src(image.image,offset);
        auto rd=src.take(src.fixed(4));
        auto back=rd.fixed(4);
        check(back>4 && back<=offset+4,"invalid CIE distance");
        auto key=offset+4-back;
        auto [it,inserted]=known.try_emplace(key);
        if(inserted) it->second=common(image.image,key);
        const auto& cie=it->second;
        auto first=rd.relative(4),size=rd.fixed(4);
        check(first==location && first<=image.h.size[0] && size<=image.h.size[0]-first &&
              !(first&3) && !(size&3),"FDE disagrees with text range");
        check(out.empty() || first>=out.back().start,"unsorted frame table");
        auto extra=rd.take(rd.leb());
        Word lsda=0;
        if(cie.lsda && extra.pos!=extra.end) lsda=extra.relative(8);
        check(extra.pos==extra.end,"invalid augmentation size");
        out.push_back({first,first+size,lsda,rd.pos,rd.end,cie});
    }
    return out;
}
}
