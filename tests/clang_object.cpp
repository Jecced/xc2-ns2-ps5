// SPDX-License-Identifier: GPL-3.0-or-later
#include "clang.hpp"
#include <cassert>
#include <cstdio>
#include <unistd.h>
int main() {
    std::string error;
    std::vector<char> a,b;
    const char* source="unsigned long probe(unsigned long x){return x*3+1;}";
    assert(xc::compiler::object(source,a,error));
    assert(!xc::compiler::object("#include \"/etc/passwd\"\n",b,error));
    assert(!error.empty() && b.empty());
    assert(xc::compiler::object(source,b,error) && a==b && error.empty());
    std::printf("compiler: identical PS5 objects %zu bytes\n",a.size());
    const char* cpp=R"(consteval int size(){return 42;}
        extern "C" int probe(){return size();})";
    using namespace xc::compiler;
    assert(object_cpp20(cpp,b,error) && !b.empty());
    assert(!object(cpp,b,error) && b.empty());
    assert(!object_cpp20("#include \"/etc/passwd\"\n",b,error) && b.empty());
    char tmp[]="test-cpp20-XXXXXX";
    assert(mkdtemp(tmp));
    auto file=std::string(tmp)+"/object";
    bool hit=false;
    assert(cached(file,source,b,error,hit) && !hit && a==b);
    assert(cached_cpp20(file,source,b,error,hit) && !hit && a!=b);
    auto prior=b;
    assert(cached_cpp20(file,source,b,error,hit) && hit && b==prior);
    assert(cached(file,source,b,error,hit) && !hit && a==b);
    assert(!unlink(file.c_str()) && !rmdir(tmp));
    std::puts("C++20 and C11 isolated cache passed");
}
