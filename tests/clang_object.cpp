// SPDX-License-Identifier: GPL-3.0-or-later
#include "clang.hpp"
#include "nx_layout_cache.hpp"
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
    assert(!unlink(file.c_str()));
    std::puts("C++20 and C11 isolated cache passed");
    const std::string header="using uint64_t=unsigned long;\n";
    const std::array<uint8_t,64> id{1};
    ShardLayout priorMap{{8,16},{20}};
    assert(LayoutCache::save(file,id,priorMap));
    ShardLayout loaded;
    assert(!LayoutCache::load(file,{},loaded));
    assert(LayoutCache::load(file,id,loaded) && loaded.ends==priorMap.ends && loaded.missing==priorMap.missing);
    assert(!LayoutCache::save(file,id,{{4,4},{}}));
    assert(!LayoutCache::save(file,id,{{4},{7}}));
    for(unsigned n=0;n<3;n++) {
        NativeJobs jobs(tmp,header,1);
        NativePartition parts(jobs,64,&loaded);
        parts.append(4,n==0?"int a(){return 1;}":"int a(){return 22222222;} /* larger function */");
        parts.append(8,"int b(){return 2;}");
        parts.append(12,"int c(){return 3;}");
        parts.append(16,"int d(){return 4;}");
        if(n) parts.append(20,"int e(){return 5;}");
        parts.finish();
        assert(parts.ends==loaded.ends && parts.added==unsigned(n!=0));
        assert(jobs.units==(n?3u:2u) && jobs.hits==(n==0?0u:n==1?1u:3u));
    }
    int fd=open(file.c_str(),O_WRONLY);
    assert(fd>=0 && pwrite(fd,"x",1,80)==1 && !close(fd));
    assert(!LayoutCache::load(file,id,loaded) && loaded.ends.empty() && loaded.missing.empty());
    assert(!unlink(file.c_str()));
    assert(LayoutCache::save(file,id,{{4},{}}) && LayoutCache::load(file,id,loaded) && loaded.missing.empty());
    assert(!unlink(file.c_str()));
    for(int i=0;i<3;i++) assert(!unlink((std::string(tmp)+"/part-"+std::to_string(i)+".trial").c_str()));
    assert(!rmdir(tmp));
    std::puts("partition persistence and partial rebuild passed");
}
