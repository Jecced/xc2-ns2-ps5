// SPDX-License-Identifier: GPL-3.0-or-later
// 在链接器销毁内部符号表前核对每项的类型和范围。只有登记表才能把地址交给引擎。
#pragma once
#include "nx_tables.hpp"
#include <gamecode_link.h>
#include <algorithm>
#include <charconv>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
namespace xc::compiler::nx {
class NativeImage {
    struct Allocation {
        GameLinkAllocator allocator;
        GameLinkImage image{};
        ~Allocation() {
            gamecode_link_free_metadata(&image);
            if(image.rw) allocator.release(allocator.context,image.rw,image.size);
        }
    } memory;
    struct Extent {
        uintptr_t address=0;
        size_t bytes=0;
        template<class T> std::span<const T> read() const {
            if(!address || address%alignof(T) || !bytes || bytes%sizeof(T) || bytes/sizeof(T)>65536)
                throw std::runtime_error("invalid native table extent");
            return {reinterpret_cast<const T*>(address),bytes/sizeof(T)};
        }
    };
    struct Record {Extent abi,ordinary,pads;};
    std::array<Record,std::size(boot::profiles)> records{};
    std::vector<std::pair<uint64_t,uintptr_t>> symbols;
    size_t entries=0;

    static uint64_t parse(std::string_view name) {
        if(name.size()<3 || name[1]!='_' || (name[0]!='f' && name[0]!='u') || name[2]=='0') return 0;
        uint64_t value=0;
        const char* end=name.data()+name.size();
        const auto result=std::from_chars(name.data()+2,end,value,16);
        if(result.ec!=std::errc{} || result.ptr!=end || (value&3) || value>=(1ULL<<39)) return 0;
        // 来宾入口按四字节对齐，最低位仅用于区分恢复函数。
        return value | uint64_t(name[0]=='u');
    }
    bool add(std::string_view name,uintptr_t address,size_t size,bool code) {
        if(code) {
            const auto key=parse(name);
            if(!key || symbols.size()>=2*110631) return false;
            symbols.emplace_back(key,address);
            entries+=!(key&1);
            return true;
        }
        if(name.empty() || name.back()<'0' || size_t(name.back()-'0')>=records.size()) return false;
        auto& m=records[name.back()-'0'];
        name.remove_suffix(1);
        auto* slot=name=="xc_native_abi_" ? &m.abi :
                   name=="xc_native_fns_" ? &m.ordinary :
                   name=="xc_native_resume_" ? &m.pads : nullptr;
        if(!slot || slot->address) return false;
        *slot={address,size};
        return true;
    }
    static int visit(void* p,const char* name,uintptr_t address,size_t bytes,int code) noexcept {
        try {return static_cast<NativeImage*>(p)->add(name,address,bytes,code);}
        catch(...) {return 0;}
    }
public:
    NativeImage(const NativeImage&)=delete;
    NativeImage& operator=(const NativeImage&)=delete;
    NativeImage(std::span<const GameLinkObject> input,std::span<const GameExport> exports,GameLinkAllocator alloc)
        :memory{alloc} {
        if(input.empty() || input.size()>4096 || !alloc.allocate || !alloc.release)
            throw std::invalid_argument("invalid linker input");
        for(const auto& item:exports)
            if(!item.name || !item.address) throw std::invalid_argument("invalid export");
        char error[256]{};
        symbols.reserve(110631+1967);
        if(!xc_gamecode_link(visit,this,input.data(),input.size(),exports.data(),exports.size(),
                             &memory.allocator,&memory.image,error,sizeof error))
            throw std::runtime_error(std::string("native link failed: ")+error);
        // 重定位后不再需要原镜像副本。仍持有链接器分配的视图，直到引擎退出。
        gamecode_link_free_metadata(&memory.image);
        std::sort(symbols.begin(),symbols.end());
        for(size_t i=1;i<symbols.size();++i)
            if(symbols[i-1].first==symbols[i].first) throw std::runtime_error("duplicate native key");
    }
    uintptr_t resolve(std::string_view name) const {
        const auto key=parse(name);
        auto it=std::lower_bound(symbols.begin(),symbols.end(),key,
                                 [](const auto& pair,uint64_t id){return pair.first<id;});
        return it!=symbols.end() && it->first==key ? it->second : 0;
    }
    LinkedTables tables(unsigned i) const & {
        const auto& m=records.at(i);
        const auto abi=m.abi.read<uint32_t>();
        if(abi.size()!=1 || abi[0]!=NXRECOMP_ABI_VERSION) throw std::runtime_error("invalid linked ABI");
        return {abi[0],m.ordinary.read<FnEntry>(),
                m.pads.address?m.pads.read<NxResume>():std::span<const NxResume>{}};
    }
    LinkedTables tables(unsigned i) const && = delete;
    struct Layout {
        size_t data,got,total;
        static constexpr size_t page=16384;
        bool valid() const {
            return data && data<=got && got<=total && data%page==0 && got%page==0;
        }
    };
    Layout layout() const {
        const auto& m=memory.image;
        if(m.text_size>m.size || m.rodata_size>m.size-m.text_size)
            throw std::runtime_error("invalid code extent");
        Layout layout{m.text_size+m.rodata_size,m.got_offset,m.size};
        if(!layout.valid() || m.data_size>layout.got-layout.data ||
           m.bss_size>layout.got-layout.data-m.data_size)
            throw std::runtime_error("invalid data extent");
        return layout;
    }
    size_t functions() const {return entries;}
    size_t resumes() const {return symbols.size()-entries;}
    size_t bytes() const {return memory.image.size;}
};
}
