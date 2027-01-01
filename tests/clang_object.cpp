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
    // 第一片主动等待第四片，确认后面的任务能先执行，结果仍按提交顺序返回。
    for(auto count:{0u,maxNativeWorkers+1}) {
        try {open_native_workers(count,[](unsigned){assert(false);}); assert(false);}
        catch(const std::invalid_argument&) {}
        try {OrderedJobs<int,maxNativeWorkers> invalid(count); assert(false);}
        catch(const std::invalid_argument&) {}
    }
    {
        std::vector<unsigned> attempts;
        assert(open_native_workers(7,[&](unsigned n) {
            attempts.push_back(n);
            if(n>3) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
        })==3 && (attempts==std::vector<unsigned>{7,5,3}));
        assert(open_native_workers(2,[](unsigned) {
            throw std::system_error(std::make_error_code(std::errc::not_enough_memory));
        })==1);
        try {
            open_native_workers(7,[](unsigned){throw std::system_error(std::make_error_code(std::errc::invalid_argument));});
            assert(false);
        } catch(const std::system_error& e){assert(e.code()==std::errc::invalid_argument);}
    }
    {
        std::promise<void> release;
        auto future=release.get_future();
        OrderedJobs<int,maxNativeWorkers> ordered(2);
        ordered.submit([&]{return future.wait_for(std::chrono::seconds(5))==std::future_status::ready?1:0;});
        ordered.submit([]()->int{throw std::runtime_error("expected");});
        ordered.submit([]{return 3;});
        ordered.submit([&]{release.set_value();return 4;});
        assert(ordered.full());
        try {ordered.submit([]{return 5;}); assert(false);} catch(const std::invalid_argument&) {}
        assert(ordered.take()==1);
        try {ordered.take(); assert(false);} catch(const std::runtime_error&) {}
        assert(ordered.take()==3 && ordered.take()==4 && ordered.empty());
        try {ordered.take(); assert(false);} catch(const std::logic_error&) {}
    }
    assert(object_cpp20(cpp,b,error) && !b.empty());
    assert(!object(cpp,b,error) && b.empty());
    assert(!object_cpp20("#include \"/etc/passwd\"\n",b,error) && b.empty());
    char tmp[]="test-cpp20-XXXXXX";
    assert(mkdtemp(tmp));
    auto file=std::string(tmp)+"/object";
    bool hit=false;
    assert(cached(file,source,b,error,hit) && !hit && a==b);
    assert(cached_cpp20(file,source,b,error,hit) && !hit && a!=b);
#if XC_MAIN_O2
    static_assert(unit_codegen(0)==Codegen::optimized && unit_codegen(44)==Codegen::optimized);
#else
    static_assert(unit_codegen(0)==Codegen::standard && unit_codegen(44)==Codegen::standard);
#endif
    static_assert(unit_codegen(45)==Codegen::standard && unit_codegen(96)==Codegen::standard);
    auto prior=b;
    assert(cached_cpp20(file,source,b,error,hit,Codegen::optimized) && !hit);
    auto optimized=b;
    assert(cached_cpp20(file,source,b,error,hit,Codegen::optimized) && hit && b==optimized);
    assert(fresh_cpp20(file,source,b,error,Codegen::optimized) && b==optimized);
    assert(cached_cpp20(file,source,b,error,hit) && !hit && b==prior);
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
    std::atomic<unsigned> progress{},stop{};
    std::array<uint8_t,32> expected{};
    for(unsigned pass=0;pass<4;++pass) {
        NativeProducts products(progress,stop,3,pass==3);
        NativeJobs jobs(tmp,header,pass==0?1:pass==3?maxNativeWorkers:3,&products);
        jobs.submit("int alpha(){return 1;}");
        jobs.submit("int beta(){return 2;}");
        jobs.submit("int gamma(){return 3;}");
        jobs.finish();
        assert(jobs.hits==(pass==1 || pass==2?3u:0u));
        assert(products.bytes==jobs.bytes && products.objects.size()==3 && progress==94);
        if(!pass) expected=products.digest();
        assert(products.digest()==expected);
        std::swap(products.objects[0],products.objects[1]);
        assert(products.digest()!=expected);
        products.objects.pop_back();
        try { products.digest(); assert(false); } catch(const std::runtime_error&) {}
    }
    stop=1;
    NativeProducts cancelled(progress,stop,1);
    NativeJobs jobs(tmp,header,1,&cancelled);
    try { jobs.submit("int unused;"); assert(false); } catch(const std::runtime_error&) {}
    assert(!jobs.units);
    for(int i=0;i<3;i++) assert(!unlink((std::string(tmp)+"/part-"+std::to_string(i)+".nxobj").c_str()));
    assert(!rmdir(tmp));
    std::puts("partition persistence and partial rebuild passed");
}
