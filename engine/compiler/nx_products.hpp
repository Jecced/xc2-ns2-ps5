// SPDX-License-Identifier: GPL-3.0-or-later
// 编译线程只生成目标文件，按提交顺序交给主线程。未验证的文件没有执行入口。
#pragma once
#include "clang.hpp"
#include <atomic>
#include <stdexcept>
#include <utility>
namespace xc::compiler {
struct NativeProducts {
    std::atomic<unsigned>& progress;
    const std::atomic<unsigned>& stop;
    const unsigned total;
    const bool fresh;
    size_t bytes=0;
    std::vector<std::vector<char>> objects;
    NativeProducts(std::atomic<unsigned>& done,const std::atomic<unsigned>& cancel,unsigned count,bool reset=false)
        :progress(done),stop(cancel),total(count),fresh(reset) {
        if(!total || total>4096) throw std::invalid_argument("invalid object count");
        objects.reserve(count);
    }
    void check() const {
        if(stop.load()) throw std::runtime_error("compilation cancelled");
    }
    void append(std::vector<char> object) {
        check();
        if(object.size()<64 || object.size()>(64u<<20) || bytes+object.size()>(256u<<20) ||
           objects.size()>=total) throw std::runtime_error("invalid object set");
        bytes+=object.size();
        objects.emplace_back(std::move(object));
        progress.store(unsigned(objects.size()*94/total));
    }
    std::array<uint8_t,32> digest() const {
        if(objects.size()!=total) throw std::runtime_error("incomplete object set");
        std::vector<uint8_t> hashes;
        hashes.reserve(total*32);
        for(const auto& part:objects) {
            check();
            auto hash=source_digest({reinterpret_cast<const uint8_t*>(part.data()),part.size()});
            hashes.insert(hashes.end(),hash.begin(),hash.end());
        }
        return source_digest(hashes);
    }
};
}
