// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "lift.hpp"
#include "clang.hpp"
#include <stdexcept>


extern "C" const char xc_header_begin[],xc_header_end[];
namespace xc::compiler {
// 仅离线诊断编译产物，不挂入 NxModule，不执行任何候选代码。
struct Trial {
    std::vector<std::vector<char>> objects;
    static void compile(void* user,const std::string& path,const std::string& source) {
        auto& self=*static_cast<Trial*>(user);
        std::string unit(xc_header_begin,size_t(uintptr_t(xc_header_end)-uintptr_t(xc_header_begin)));
        if(source.find("#include")!=source.npos) throw std::runtime_error("unexpected include");
        unit.append(source);
        std::vector<char> objectBytes;
        std::string error;
        if(!object(unit,objectBytes,error)) throw std::runtime_error(path+" "+error.substr(0,600));
        self.objects.push_back(std::move(objectBytes));
    }
};
}
