// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "block_crc.hpp"
#include "pack.hpp"
#include "zstd.h"
#include <algorithm>

namespace xc::pack {
class ChunkReader {
    using U=uint64_t;
    using Buffer=std::vector<uint8_t>;
    static bool decode(int fd,const Entry& e,U i,Buffer& out) {
        if (!e.chunks || i>=e.chunks->size() || i*chunk_size>=e.size) return false;
        const auto& c=(*e.chunks)[i];
        const auto size=std::min(chunk_size,e.size-i*chunk_size);
        if (!c.stored || c.stored>size || c.offset>e.stored || c.stored>e.stored-c.offset)
            return false;
        out.resize(size);
        if (c.stored==size) {
            if (!fetch(fd,e.offset+c.offset,out.data(),size)) return false;
        } else {
            Buffer in(c.stored);
            if (!fetch(fd,e.offset+c.offset,in.data(),in.size()) ||
                ZSTD_getFrameContentSize(in.data(),in.size())!=size ||
                ZSTD_findFrameCompressedSize(in.data(),in.size())!=in.size() ||
                ZSTD_decompress(out.data(),size,in.data(),in.size())!=size) return false;
        }
        return block_crc(out.data(),out.size())==c.crc;
    }
public:
    bool read(int fd,const Entry& e,U pos,void* out,size_t len) {
        if (pos>e.size || len>e.size-pos || (!out && len)) return false;
        auto* dst=static_cast<uint8_t*>(out);
        Buffer data;
        while (len) {
            if (!decode(fd,e,pos/chunk_size,data)) return false;
            const auto start=pos%chunk_size;
            size_t n=std::min(len,data.size()-start);
            std::memcpy(dst,data.data()+start,n);
            dst+=n; pos+=n; len-=n;
        }
        return true;
    }
};
}
