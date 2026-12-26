// SPDX-License-Identifier: GPL-3.0-or-later
// 固定工作线程以复用线程局部 shaderc 编译器。主线程按原顺序取回结果及对应输入。
#pragma once
#include "spirv.hpp"
#include <array>
#include <condition_variable>
#include <deque>
#include <future>
#include <mutex>
#include <stdexcept>
#include <thread>
namespace xc::compiler {
struct ShaderJob {
    uint64_t id;
    std::array<uint8_t,216> control;
    std::vector<uint8_t> data;
    unsigned stage=0;
    VulkanTrial result;
};
class ShaderJobs {
    using Task=std::packaged_task<ShaderJob()>;
    std::deque<Task> queue;
    std::deque<std::future<ShaderJob>> results;
    std::mutex lock;
    std::condition_variable ready;
    bool stopping=false;
    std::vector<std::thread> pool;
    void worker() {
        for(;;) {
            Task task;
            {
                std::unique_lock guard(lock);
                ready.wait(guard,[this]{return stopping || !queue.empty();});
                if(stopping) return;
                task=std::move(queue.front());
                queue.pop_front();
            }
            task();
        }
    }
    void stop() {
        {
            std::lock_guard guard(lock);
            stopping=true;
        }
        ready.notify_all();
        for(auto& thread:pool) thread.join();
    }
public:
    explicit ShaderJobs(unsigned count) {
        if(!count || count>3) throw std::invalid_argument("invalid shader workers");
        pool.reserve(count);
        try {
            while(pool.size()<count) pool.emplace_back([this]{worker();});
        } catch(...) {stop();throw;}
    }
    ~ShaderJobs() {stop();}
    bool empty() const {return results.empty();}
    bool full() const {return results.size()>=2*pool.size();}
    void submit(ShaderJob job) {
        if(full() || job.data.empty() || job.data.size()>1048576)
            throw std::invalid_argument("shader queue or input bound");
        Task task([job=std::move(job)]() mutable {
            auto ir=translate(job.data,job.control);
            job.stage=ir.stage;
            if(ir.error.empty()) job.result=vulkan(ir,job.data);
            else {
                job.result={};
                job.result.error="lowering: "+ir.error;
            }
            return std::move(job);
        });
        results.push_back(task.get_future());
        {
            std::lock_guard guard(lock);
            queue.push_back(std::move(task));
        }
        ready.notify_one();
    }
    ShaderJob take() {
        if(empty()) throw std::logic_error("empty shader queue");
        auto item=std::move(results.front());
        results.pop_front();
        return item.get();
    }
};
}
