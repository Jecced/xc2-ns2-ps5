// SPDX-License-Identifier: GPL-3.0-or-later
#include "shader_sources.hpp"
#include <cstdio>
#include <openssl/sha.h>
extern "C" int LZ4_decompress_safe(const char*,char*,int,int);
namespace nxrt {
bool xc_lz4(const uint8_t* src,size_t size,uint8_t* dst,size_t count) {
    return LZ4_decompress_safe((const char*)src,(char*)dst,size,count)==int(count);
}
namespace nvn::be {
std::string shader_hash(const uint8_t* p,uint32_t n) {
    unsigned char hash[20]; SHA1(p,n,hash);
    char key[17];
    for(int i=0;i<8;i++) std::sprintf(key+i*2,"%02x",hash[i]);
    return key;
}
}
}
