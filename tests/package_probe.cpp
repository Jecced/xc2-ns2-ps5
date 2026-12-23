// SPDX-License-Identifier: GPL-3.0-or-later
// 在主机和 PS5 上比较相同的读包样本。只输出数量、样本校验值与临时索引大小。
#include "package.hpp"
#include <algorithm>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
#include <vector>

using namespace xc::pack;
static int check(const std::string& path,FILE* out) {
    if (!mount(path) || !active() || image(path+"#bad") || !image(path)) return 1;
    uint64_t hash=14695981039346656037ull;
    unsigned reads=0;
    auto digest=[&](const std::vector<uint8_t>& bytes) {
        for (auto v:bytes) { hash^=v; hash*=1099511628211ull; }
        ++reads;
    };
    std::vector<uint8_t> buf;
    for (const auto& pair:catalog().modules) {
        if (!module(pair.first,buf)) return 2;
        digest(buf);
    }
    for (const auto& [id,tree]:catalog().images) {
        if (tree.empty() || (id && image(addon(id))!=&tree)) return 3;
        for (auto it:{tree.begin(),std::prev(tree.end())}) {
            auto& e=it->second;
            buf.resize(std::min<uint64_t>(e.size,65536));
            if (!read(tree,it->first,0,buf.data(),buf.size())) return 4;
            digest(buf);
        }
    }
    auto& main=catalog().images.at(0);
    const bool chunks=bool(main.at("bf2.ard").chunks);
    if (path.ends_with(".xc2pack")!=chunks) return 10;
    std::fprintf(out,"source=%s\n",chunks?"XC2Pack":"NUP");
    buf.resize(196609);
    for (auto off:{40u,19u,1u,34u}) {
        if (!read(main,"bf2.ard",uint64_t(off)<<20,buf.data(),buf.size())) return 5;
        digest(buf);
    }
    std::fprintf(out,"modules=%zu images=%zu samples=%u hash=%016llx history=%llu\n",
        catalog().modules.size(),catalog().images.size(),reads,
        (unsigned long long)hash,(unsigned long long)history());
    return main.at("bf2.ard").codec==1 && !history()?6:0;
}
int main(int argc,char** argv) {
#ifdef XC_PROBE_FILE
    int fd=open(XC_PROBE_FILE,O_WRONLY|O_CREAT|O_EXCL,0600);
    if (fd<0) return 7;
    FILE* out=fdopen(fd,"w");
    if (!out) { close(fd); return 8; }
    std::string path=XC_PROBE_INPUT;
#else
    if (argc!=2) return 9;
    FILE* out=stdout;
    std::string path=argv[1];
#endif
    std::fprintf(out,"begin\n");
    std::fflush(out);
    int rc=check(path,out);
    std::fprintf(out,"result=%d\n",rc);
    std::fclose(out);
    return rc;
}
