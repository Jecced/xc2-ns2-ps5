// SPDX-License-Identifier: GPL-3.0-or-later
// 加载时把每片放入进程持有的缓冲区。整套校验通过后直接用这些缓冲区，不再按路径重读。
#pragma once
#include "native_session.hpp"
#include "nx_archive.hpp"
#include "nx_inputs.hpp"
#include "nx_build_id.hpp"
#include "cache_lifecycle.hpp"
namespace xc::compiler {
class NativeCache {
    static void retire(const std::string& root) {
        cache::discard_temporary(root,[](std::string_view name){
            if(!name.ends_with(".nxobj")) return false;
            name.remove_suffix(6);
            unsigned index;
            if(name.starts_with("part-")) return cache::number(name.substr(5),index) && index<releaseUnits;
            for(const auto& item:boot::profiles) if(name==item.name) return true;
            return false;
        });
    }
    static bool load_one(const std::string& path,NativeProducts& products) {
        int fd=open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
        if(fd<0) return false;
        struct Close {int fd;~Close(){close(fd);}} cleanup{fd};
        struct stat st{};
        if(fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size<128 || st.st_size>(64u<<20)) return false;
        // 头部只用于增量编译。完整复用核对实际对象的集合，不能用文件自报的摘要证明自身可信。
        std::vector<char> object(size_t(st.st_size)-64);
        if(!pack::fetch(fd,64,object.data(),object.size())) return false;
        products.append(std::move(object));
        return true;
    }
    static bool read(const std::string& root,NativeProducts& products) {
        for(unsigned n=0;n<releaseUnits;++n) {
            products.check();
            if(!load_one(root+"/part-"+std::to_string(n)+".nxobj",products)) return false;
        }
        for(const auto& profile:boot::profiles)
            if(!load_one(root+"/"+profile.name+".nxobj",products)) return false;
        return products.digest()==releaseObjects;
    }
public:
    static void ensure_directory(const std::string& directory) {
        struct stat st{};
        if(directory.empty() || (mkdir(directory.c_str(),0700) && errno!=EEXIST) ||
            lstat(directory.c_str(),&st) || !S_ISDIR(st.st_mode) || !cache::Directory(directory))
            throw std::runtime_error("cannot open native cache directory");
    }
    static constexpr unsigned count=releaseUnits+std::size(boot::profiles);
    unsigned hits=0;
    bool direct=false;
    bool repaired=false;
    std::vector<std::vector<char>> objects;
    void prepare(const NativeInputs& raw,const std::string& directory,const std::string& header,
                 std::atomic<unsigned>& progress,const std::atomic<unsigned>& stop,unsigned workers,
                 std::atomic<bool>* inputsReady=nullptr) {
        if(!objects.empty() || !same_modules(raw)) throw std::runtime_error("invalid program input");
        ensure_directory(directory);
        // 后续 CPU 工作只访问已验证的内存映像和独立对象文件。
        if(inputsReady && !stop) inputsReady->store(true);
        {
            NativeProducts products(progress,stop,count);
            if(read(directory,products)) {
                hits=count;
                direct=true;
                retire(directory);
                objects=std::move(products.objects);
                return;
            }
        }
        // 丢失部分文件时，先用同源的旧片补齐。整套结果不符，强制从已验证的模块重编。
        xc::boot::mark_rebuilding();
        for(bool fresh:{false,true}) {
            progress=0;
            NativeProducts products(progress,stop,count,fresh);
            auto stats=compile_archive(directory,header,workers,&products,&raw);
            if(!stats.complete() || stats.units!=releaseUnits)
                throw std::runtime_error("incomplete native program");
            hits=unsigned(stats.hits+stats.reusedTables);
            if(products.digest()==releaseObjects) {
                repaired=fresh;
                retire(directory);
                objects=std::move(products.objects);
                return;
            }
            if(!hits) break;
        }
        throw std::runtime_error("native program digest mismatch");
    }
};
}
