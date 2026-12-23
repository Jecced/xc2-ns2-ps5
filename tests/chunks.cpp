// SPDX-License-Identifier: GPL-3.0-or-later
#include "seek.hpp"
#include "block_crc.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <thread>
#include <unistd.h>

int main() {
    using namespace xc::pack;
    constexpr size_t total=4*chunk_size+113;
    std::vector<uint8_t> data(total);
    for (size_t i=0;i<total;++i) data[i]=uint8_t(i*41+(i>>18)*7);
    auto file=std::tmpfile();
    assert(file && std::fwrite(data.data(),1,total,file)==total && std::fflush(file)==0);
    auto table=std::make_shared<Chunks>();
    for (size_t i=0;i<total;i+=chunk_size) {
        auto n=uint32_t(std::min<size_t>(chunk_size,total-i));
        table->push_back({i,n,block_crc(data.data()+i,n)});
    }
    Entry e{total,0,total,2,1,table};
    {
        Reader reader(fileno(file),"");
        auto check=[&](size_t pos,size_t n) {
            std::vector<uint8_t> b(n);
            assert(reader.grouped(e,pos,b.data(),n));
            assert(std::equal(b.begin(),b.end(),data.begin()+pos));
        };
        std::thread a(check,chunk_size-19,3*chunk_size+97);
        std::thread b(check,chunk_size,chunk_size);
        check(total-113,113);
        check(0,total);
        a.join();
        b.join();
        uint8_t byte{};
        assert(reader.read(e,total,nullptr,0) && !reader.read(e,total,&byte,1));
        assert(!reader.read(e,UINT64_MAX,&byte,1));
        auto damaged=std::make_shared<Chunks>(*table);
        e.chunks=damaged;
        damaged->front().crc^=1;
        assert(!reader.read(e,0,&byte,1));
        assert(reader.scratch_bytes()==0);
    }
    std::fclose(file);
    std::puts("并发读取、跨块、尾块、越界和分块数据校验通过");
}
