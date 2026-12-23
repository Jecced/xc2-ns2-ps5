// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pack.hpp"
#include <memory>

namespace xc::pack {
class Reader {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    // 输入描述符由调用者管理。临时文件只存放稀疏的历史窗口。
    Reader(int fd,const std::string& scratch);
    ~Reader();
    bool read(const Entry& e,uint64_t pos,void* out,size_t len);
    uint64_t scratch_bytes() const;
};
}
