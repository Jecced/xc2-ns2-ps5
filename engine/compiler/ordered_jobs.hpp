// SPDX-License-Identifier: GPL-3.0-or-later
// 单个生产者提交和收取任务。工作线程可乱序完成，写入缓存清单时仍保持输入顺序。
#pragma once
#include <condition_variable>
#include <deque>
#include <future>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>
namespace xc::compiler {
template<class T,unsigned Max>
class OrderedJobs {
    using Task=std::packaged_task<T()>;
    std::deque<Task> queue;
    std::deque<std::future<T>> results;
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
    explicit OrderedJobs(unsigned count) {
        if(!count || count>Max) throw std::invalid_argument("worker count outside limit");
        pool.reserve(count);
        try {
            while(pool.size()<count) pool.emplace_back([this]{worker();});
        } catch(...) {stop();throw;}
    }
    OrderedJobs(const OrderedJobs&)=delete;
    OrderedJobs& operator=(const OrderedJobs&)=delete;
    ~OrderedJobs() {stop();}
    bool empty() const {return results.empty();}
    bool full() const {return results.size()>=2*pool.size();}
    template<class F> void submit(F&& fn) {
        if(full()) throw std::invalid_argument("queue full");
        Task task(std::forward<F>(fn));
        results.push_back(task.get_future());
        try {
            std::lock_guard guard(lock);
            queue.push_back(std::move(task));
        } catch(...) {results.pop_back();throw;}
        ready.notify_one();
    }
    T take() {
        if(empty()) throw std::logic_error("empty queue");
        auto item=std::move(results.front());
        results.pop_front();
        return item.get();
    }
};
}
