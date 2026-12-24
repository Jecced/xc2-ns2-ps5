// SPDX-License-Identifier: GPL-3.0-or-later
#include "module_bind.hpp"
#include <cassert>
#include <iostream>
#include <string>
struct Symbol {
    std::string name;
    uint8_t type;
    uint16_t shndx;
    uint64_t value;
    bool defined() const { return shndx!=0; }
};
template<size_t N> void check(unsigned i,const DynSym (&expected)[N]) {
    using namespace xc::boot;
    std::vector<uint8_t> header(256);
    assert(std::cin.read((char*)header.data(),256));
    assert(compatible(i,header));
    header[64]^=1;
    assert(!compatible(i,header));
    std::vector<Symbol> symbols(N);
    for(auto& s:symbols) {
        assert(std::cin.read((char*)&s.type,1));
        assert(std::cin.read((char*)&s.shndx,2));
        assert(std::cin.read((char*)&s.value,8));
        assert(std::getline(std::cin,s.name,'\0'));
    }
    const auto& spec=profiles[i];
    FnEntry fn{};
    NxModule nx{spec.name,i,spec.base,spec.base+4,&fn,1,expected,int(N)};
    Module m;
    assert(m.bind(nx,symbols));
    assert(m.nx.syms!=nx.syms);
    assert(!m.bind(nx,symbols));
    nx.syms=nullptr;
    Module stripped;
    assert(stripped.bind(nx,symbols));
    symbols.pop_back();
    assert(!Module{}.bind(nx,symbols));
    std::cout<<spec.name<<" "<<N<<std::endl;
}
