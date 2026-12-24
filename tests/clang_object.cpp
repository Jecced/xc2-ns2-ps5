// SPDX-License-Identifier: GPL-3.0-or-later
#include "clang.hpp"
#include <cassert>
#include <cstdio>
int main() {
    std::string error;
    std::vector<char> a,b;
    const char* source="unsigned long probe(unsigned long x){return x*3+1;}";
    assert(xc::compiler::object(source,a,error));
    assert(!xc::compiler::object("#include \"/etc/passwd\"\n",b,error));
    assert(!error.empty() && b.empty());
    assert(xc::compiler::object(source,b,error) && a==b && error.empty());
    std::printf("compiler: identical PS5 objects %zu bytes\n",a.size());
}
