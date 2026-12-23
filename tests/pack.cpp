// SPDX-License-Identifier: GPL-3.0-or-later
#include "pack.hpp"
#include <cassert>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
int main(int argc,char** argv) {
    assert(argc==2);
    int fd=open(argv[1],O_RDONLY);
    xc::pack::Index index;
    assert(fd>=0 && xc::pack::parse(fd,index));
    size_t files=0, compressed=0;
    for (auto& [id,tree]:index.images) {
        std::printf("image %016llx files %zu\n",(unsigned long long)id,tree.size());
        for (auto& [name,f]:tree) { ++files; compressed+=f.codec; }
    }
    std::printf("modules %zu, resources %zu, compressed %zu\n",index.modules.size(),files,compressed);
    assert(index.images.at(0).at("bf2.ard").size>0);
    assert(!xc::pack::parse(-1,index) && index.images.count(0));
    close(fd);
}
