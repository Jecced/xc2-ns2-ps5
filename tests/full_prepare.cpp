// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/full_prepare.hpp"
#include <cassert>
#include <sstream>
#include <iostream>
using namespace xc::ps5::full;
int main(int argc,char** argv) {
    std::string rows="hash\tresources\n0000000000000001\tx\n0000000000000002\ty\n0000000000000003\t\n0000000000000004\tz\n";
    auto valid=[&](std::string value,std::vector<Program> v) {
        std::istringstream input(value);
        return plan(input,v,2,4,1) && v.size()==3 && v.front().vs==4 && !v.front().fs;
    };
    std::vector<Program> pairs{{1,2,0},{1,3,0}};
    assert(valid(rows,pairs));
    assert(!valid(rows,{{1,2,0},{1,2,0}}));
    assert(!valid(rows,{{1,2,0},{1,3,5}}));
    assert(!valid(rows,{{1,2,0},{1,3,4}}));
    assert(!valid(rows,{{0,2,0},{1,3,0}}));
    assert(!valid(rows+"0000000000000001\t\n",pairs));
    assert(!valid(rows.substr(1),pairs));
    assert(!valid(rows.replace(rows.find("4\t"),1,"q"),pairs));
    std::istringstream a(std::string(168,'x')),b(std::string(168,'y')),c("short"),d(std::string(169,'x'));
    std::istringstream e(std::string(168,'x'));
    const auto code=schema(a,"A");
    assert(code && code!=schema(e,"B") && code!=schema(b,"A") && !schema(c,"A") && !schema(d,"A"));
    if(argc==2) {
        std::vector<Program> v;
        assert(read(argv[1],v) && v.size()==jobs);
        std::cout << "groups=" << groups << " unpaired=" << singles << " modules=" << modules << "\n";
    }
}
