// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "package.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <istream>

namespace xc::pack {
// 导航、按钮识别与色阶模块在来宾 RomFS 以外直接使用资源。包模式下禁止回落到宿主目录。
class ArchiveBuffer final: public std::streambuf {
    const Tree* tree=nullptr;
    std::string key;
    std::vector<char> block;
    int64_t end=0,limit=0;
    int64_t position() const { return end-(gptr()?egptr()-gptr():0); }
protected:
    int_type underflow() override {
        if (!tree || end>=limit) return traits_type::eof();
        if (block.empty()) block.resize(64*1024);
        const size_t count=std::min<int64_t>(limit-end,block.size());
        if (!xc::pack::read(*tree,key,end,block.data(),count)) return traits_type::eof();
        end+=count;
        setg(block.data(),block.data(),block.data()+count);
        return traits_type::to_int_type(*gptr());
    }
    pos_type seekoff(off_type delta,std::ios_base::seekdir dir,std::ios_base::openmode mode) override {
        if (!(mode&std::ios::in) || !tree) return pos_type(-1);
        const int64_t base=dir==std::ios::beg?0:dir==std::ios::cur?position():limit;
        if (delta < -base || delta > limit-base) return pos_type(-1);
        const int64_t pos=base+delta;
        if (gptr() && pos<=end && pos>=end-(egptr()-eback())) {
            setg(eback(),egptr()-(end-pos),egptr());
        } else {
            end=pos;
            setg(nullptr,nullptr,nullptr);
        }
        return pos_type(pos);
    }
    pos_type seekpos(pos_type pos,std::ios_base::openmode mode) override {
        return seekoff(off_type(pos),std::ios::beg,mode);
    }
public:
    bool open(const std::filesystem::path& path,std::ios::openmode mode) {
        key=path.filename().string();
        if (key!="bf2.arh" && key!="bf2.ard") return false;
        tree=image(source());
        if (!tree) return false;
        auto it=tree->find(key);
        if (it==tree->end()) return false;
        limit=it->second.size;
        end=(mode&std::ios::ate)?limit:0;
        return true;
    }
};
class ArchiveInput final: public std::istream {
    ArchiveBuffer package;
    std::filebuf file;
public:
    ArchiveInput(const std::filesystem::path& path,std::ios::openmode mode):std::istream(nullptr) {
        if (active()) {
            if (package.open(path,mode)) rdbuf(&package);
        } else if (file.open(path,mode|std::ios::in)) rdbuf(&file);
    }
};
}
