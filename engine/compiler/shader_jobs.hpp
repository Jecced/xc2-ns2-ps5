// SPDX-License-Identifier: GPL-3.0-or-later
// 固定工作线程以复用线程局部 shaderc 编译器。主线程按原顺序取回结果及对应输入。
#pragma once
#include "spirv.hpp"
#include "ordered_jobs.hpp"
#include <array>
namespace xc::compiler {
struct ShaderJob {
    uint64_t id;
    std::array<uint8_t,216> control;
    std::vector<uint8_t> data;
    unsigned stage=0;
    VulkanTrial result;
};
class ShaderJobs {
    OrderedJobs<ShaderJob,3> pool;
public:
    explicit ShaderJobs(unsigned count) : pool(count) {}
    bool empty() const {return pool.empty();}
    bool full() const {return pool.full();}
    void submit(ShaderJob job) {
        if(full() || job.data.empty() || job.data.size()>1048576)
            throw std::invalid_argument("shader queue or input bound");
        pool.submit([job=std::move(job)]() mutable {
            auto ir=translate(job.data,job.control);
            job.stage=ir.stage;
            if(ir.error.empty()) job.result=vulkan(ir,job.data);
            else {
                job.result={};
                job.result.error="lowering: "+ir.error;
            }
            return std::move(job);
        });
    }
    ShaderJob take() {return pool.take();}
};
}
