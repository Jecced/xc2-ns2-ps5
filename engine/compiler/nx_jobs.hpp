// SPDX-License-Identifier: GPL-3.0-or-later
// 限制同时驻留的 Clang 实例。试验模式释放产物，正式启动按提交顺序保留对象。
#pragma once
#include "clang.hpp"
#include "nx_flow.hpp"
#include "nx_products.hpp"
#include "ordered_jobs.hpp"
#include <chrono>
#include <memory>
#include <stdexcept>
#include <system_error>
namespace xc::compiler {
inline constexpr unsigned maxNativeWorkers=7;
// 主机有八个常驻堆，给另外两个并行的着色器任务留出余量。
inline constexpr unsigned titleWorkers=6;

// 3.0.1 的前 45 片只含主模块。第 45 号分片开始混入 SDK，
// 对它启用 O2 会生成运行时链接器不接收的 COMDAT 分组。
constexpr Codegen unit_codegen(size_t index) {
#if XC_MAIN_O2
    return index<45 ? Codegen::optimized : Codegen::standard;
#else
    (void)index;
    return Codegen::standard;
#endif
}

// 只在创建空队列时降并发。已经交给编译器的工作不能静默重试。
template<class Open>
unsigned open_native_workers(unsigned count,Open start) {
    if(!count || count>maxNativeWorkers) throw std::invalid_argument("worker count outside limit");
    while(count>1) {
        try {
            start(count);
            return count;
        } catch(const std::system_error& e) {
            if(e.code()!=std::errc::resource_unavailable_try_again &&
               e.code()!=std::errc::not_enough_memory) throw;
            count=count>2?count-2:1;
        }
    }
    return 1;
}

class NativeJobs {
    using Clock=std::chrono::steady_clock;
    struct Result {std::vector<char> object;bool hit;};
    std::string root,prefix;
    unsigned limit;
    NativeProducts* products;
    // 队列析构必须早于工作线程会访问的目录、头文件和 products 指针。
    using Pool=OrderedJobs<Result,maxNativeWorkers>;
    std::unique_ptr<Pool> pool;
    void accept(Result r) {
        bytes+=r.object.size();
        hits+=r.hit;
        if(products) products->append(std::move(r.object));
    }
public:
    size_t units=0,hits=0,bytes=0;
    double blocked=0;
    NativeJobs(std::string dir,std::string header,unsigned jobs,NativeProducts* output=nullptr):
        root(std::move(dir)),prefix(std::move(header)),limit(jobs),products(output) {
        prefix+=nx::returnHelpers;
        limit=open_native_workers(jobs,[this](unsigned n){pool=std::make_unique<Pool>(n);});
    }
    NativeJobs(const NativeJobs&)=delete;
    NativeJobs& operator=(const NativeJobs&)=delete;
    void submit(std::string source) {
        if(products) products->check();
        auto start=Clock::now();
        if(limit!=1 && !pool) throw std::logic_error("submitting to finished queue");
        if(pool && pool->full()) accept(pool->take());
        auto compile=[this,id=units++,code=std::move(source)] {
            if(products) products->check();
            std::string error;
            std::vector<char> object;
            bool hit=false;
            const auto path=root+"/part-"+std::to_string(id)+(products?".nxobj":".trial");
            if(!(products && products->fresh ? fresh_cpp20(path,prefix+code,object,error,unit_codegen(id)) :
                 cached_cpp20(path,prefix+code,object,error,hit,unit_codegen(id))))
                throw std::runtime_error("compilation failed: "+error.substr(0,800));
            return Result{std::move(object),hit};
        };
        if(limit==1) accept(compile());
        else pool->submit(std::move(compile));
        blocked+=std::chrono::duration<double>(Clock::now()-start).count();
    }
    void finish() {
        auto start=Clock::now();
        if(pool) {
            while(!pool->empty()) accept(pool->take());
            pool.reset();
        }
        blocked+=std::chrono::duration<double>(Clock::now()-start).count();
    }
};
}
