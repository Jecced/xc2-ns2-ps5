// SPDX-License-Identifier: GPL-3.0-or-later
#include "nx_resume.hpp"
#include <cassert>
#include <iostream>
int main() {
    using xc::compiler::nx::ResumeBody;
    std::set<uint64_t> labels;
    std::map<uint64_t,uint64_t> owners{{0x1004,0x1000},{0x1008,0x1000},{0x1014,0x1010}};
    ResumeBody catches(0x1000,0x1010,owners,true,labels);
    assert((labels==std::set<uint64_t>{0x1004,0x1008}));
    ResumeBody cleanup(0x1010,0x1020,owners,false,labels);
    ResumeBody plain(0x1020,0x1030,owners,false,labels);
    assert(plain.dispatch.empty() && plain.wrapper.empty());
    owners[0x1008]=0x1004;
    try {ResumeBody invalid(0x1000,0x1010,owners,true,labels);return 1;}
    catch(const std::runtime_error&) {}
    std::cout<<"extern \"C\" "<<catches.declaration<<catches.dispatch
        <<"if(c->x[0]) raise_test(); c->x[1]=1; return;\n"
        <<"L_1004: c->x[1]=2; return;\nL_1008: c->x[1]=3; return;\n}\n"<<catches.wrapper
        <<"extern \"C\" "<<cleanup.declaration<<cleanup.dispatch
        <<"c->x[1]=4; return;\nL_1014: c->x[1]=5; return;\n}\n"<<cleanup.wrapper;
}
