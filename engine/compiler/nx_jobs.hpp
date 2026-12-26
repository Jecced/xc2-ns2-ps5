// SPDX-License-Identifier: GPL-3.0-or-later
// 限制同时驻留的 Clang 实例。试验模式释放产物，正式启动按提交顺序保留对象。
#pragma once
#include "clang.hpp"
#include "nx_flow.hpp"
#include "nx_products.hpp"
#include <chrono>
#include <deque>
#include <future>
#include <stdexcept>
namespace xc::compiler {
class NativeJobs {
    using Clock=std::chrono::steady_clock;
    struct Result {std::vector<char> object;bool hit;};
    std::string root,prefix;
    unsigned limit;
    NativeProducts* products;
    std::deque<std::future<Result>> pending;
    void accept(Result r) {
        bytes+=r.object.size();
        hits+=r.hit;
        if(products) products->append(std::move(r.object));
    }
    void drain_one() {
        auto item=std::move(pending.front());
        pending.pop_front();
        accept(item.get());
    }
public:
    size_t units=0,hits=0,bytes=0;
    double blocked=0;
    NativeJobs(std::string dir,std::string header,unsigned jobs,NativeProducts* output=nullptr):
        root(std::move(dir)),prefix(std::move(header)),limit(jobs),products(output) {
        if(!jobs || jobs>3) throw std::invalid_argument("worker count outside [1,3]");
        prefix+=nx::returnHelpers;
    }
    NativeJobs(const NativeJobs&)=delete;
    NativeJobs& operator=(const NativeJobs&)=delete;
    void submit(std::string source) {
        if(products) products->check();
        auto start=Clock::now();
        if(pending.size()>=limit) drain_one();
        auto compile=[this,id=units++,code=std::move(source)] {
            std::string error;
            std::vector<char> object;
            bool hit=false;
            const auto path=root+"/part-"+std::to_string(id)+(products?".nxobj":".trial");
            if(!(products && products->fresh ? fresh_cpp20(path,prefix+code,object,error) :
                 cached_cpp20(path,prefix+code,object,error,hit)))
                throw std::runtime_error("compilation failed: "+error.substr(0,800));
            return Result{std::move(object),hit};
        };
        if(limit==1) accept(compile());
        else pending.emplace_back(std::async(std::launch::async,std::move(compile)));
        blocked+=std::chrono::duration<double>(Clock::now()-start).count();
    }
    void finish() {
        auto start=Clock::now();
        while(!pending.empty()) drain_one();
        blocked+=std::chrono::duration<double>(Clock::now()-start).count();
    }
};
}
