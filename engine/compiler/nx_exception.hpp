// SPDX-License-Identifier: GPL-3.0-or-later
// 对应 nxrecomp/eh.py、ehtables.py 的 3.0.1 调用点表。未知类型过滤和多动作链拒绝加载。
#pragma once
#include "nx_cfi.hpp"
namespace xc::compiler::unwind {
struct Calls {
    std::vector<NxCallSite> sites;
    std::vector<NxAction> actions;
    std::vector<Word> types;
    std::vector<int32_t> symbols;
    void append(std::span<const uint8_t> data,Word base,const Frame& frame) {
        if(!frame.lsda) return;
        Reader rd(data,frame.lsda);
        check(rd.fixed(1)==255,"unsupported landing pad base");
        auto encoding=rd.fixed(1);
        check(encoding==255 || encoding==0x9c,"unsupported type encoding");
        Word typeEnd=0;
        if(encoding!=255) {
            auto size=rd.leb();
            check(size>=8 && size<=rd.end-rd.pos,"invalid type table");
            typeEnd=rd.pos+size;
        }
        check(rd.fixed(1)==1,"unsupported call site encoding");
        auto list=rd.take(rd.leb());
        const auto length=frame.end-frame.start;
        bool catchAll=false;
        Word prev=0;
        while(list.pos<list.end) {
            auto at=list.leb(),size=list.leb(),pad=list.leb(),action=list.leb();
            check(at>=prev && at<=length && size<=length-at && (!pad || pad<length) &&
                  !((at|size|pad)&3),"invalid call site range");
            check(action<=1 && (!action || (pad && typeEnd)),"unexpected action");
            prev=at+size;
            check(sites.size()<1000000 && actions.size()<1000000,"exception table limit");
            sites.push_back({base+frame.start+at,size,pad?base+frame.start+pad:0,
                             action?uint32_t(actions.size()+1):0});
            catchAll|=action!=0;
        }
        if(catchAll) {
            check(rd.leb(true)==1 && rd.leb(true)==0 && rd.pos<=typeEnd-8,"unsupported filter chain");
            Reader slot(data,typeEnd-8);
            check(slot.fixed(8)==0,"typed exception requires relocation");
            actions.push_back({1,0});
            types.push_back(0);
            symbols.push_back(-1);
        }
    }
};
// 所有者与模块同寿命，构造结束后只给调用方提供只读视图。
class ExceptionTable {
    Cfi rules;
    Calls calls;
    std::vector<NxFde> descriptors;
public:
    template<class Module>
    ExceptionTable(const Module& image,Word base) {
        auto records=frames(image);
        descriptors.reserve(records.size());
        for(const auto& frame:records) {
            const auto row=rules.rows.size(),site=calls.sites.size(),type=calls.types.size();
            rules.append(image.image,base,frame);
            calls.append(image.image,base,frame);
            descriptors.push_back({base+frame.start,base+frame.end,uint32_t(row),uint32_t(rules.rows.size()-row),
                uint32_t(site),uint32_t(calls.sites.size()-site),uint32_t(type)});
        }
    }
    ExceptionTable(const ExceptionTable&)=delete;
    ExceptionTable& operator=(const ExceptionTable&)=delete;
    const Cfi& cfi() const {return rules;}
    const Calls& exceptions() const {return calls;}
    NxEh view() const & {
        return {descriptors.data(),int(descriptors.size()),rules.rows.data(),rules.saved.data(),calls.sites.data(),
                calls.actions.data(),calls.types.data(),calls.symbols.data(),nullptr};
    }
    NxEh view() const && = delete;
};
}
