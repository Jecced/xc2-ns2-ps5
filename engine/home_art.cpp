// SPDX-License-Identifier: GPL-3.0-or-later
// 仅从玩家自己的 3.0.1 归档读取无字标题美术，输出到个人目录。
#include "home_art.hpp"
#include "package.hpp"
#include "tegra_tiling.h"
#include "astc2bc7.h"
#define MINIZ_NO_STDIO
#define MINIZ_NO_ARCHIVE_APIS
#define MINIZ_NO_ARCHIVE_WRITING_APIS
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include "miniz.h"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace xc::art {
namespace {
using Bytes=std::vector<uint8_t>;
using Image=std::vector<uint32_t>;
constexpr unsigned w=2560,h=1440;
constexpr size_t dds_size=148+3840*2160;
// BC3 颜色按 RGB565 展开，透明度独立插值。
inline void decode(const uint8_t* b,uint32_t* dst) {
    unsigned alpha[8]={b[0],b[1]},color[4]={};
    const int steps=b[0]>b[1]?7:5;
    alpha[7]=255;
    for(int i=1;i<steps;i++) alpha[i+1]=((steps-i)*alpha[0]+i*alpha[1])/steps;
    for(int i=0;i<2;++i){
        unsigned v=b[8+2*i]+256*b[9+2*i];
        color[i]=(v>>11)*255/31 | (((v>>5)&63)*255/63)<<8 | ((v&31)*255/31)<<16;
    }
    for(int s=0;s<24;s+=8){
        unsigned v=(color[0]>>s)&255,w=(color[1]>>s)&255;
        color[2]|=((2*v+w)/3)<<s;
        color[3]|=((v+2*w)/3)<<s;
    }
    uint64_t bits=0;
    for(int i=0;i<6;i++) bits|=uint64_t(b[2+i])<<(8*i);
    for(int j=0;j<16;++j)
        dst[j]=color[(b[12+j/4]>>(2*(j%4)))&3] | alpha[(bits>>(3*j))&7]<<24;
}

bool read_art(Image& image) {
    // 固定到增强版 3.0.1，完整核对记录名、压缩头、布局和纹理描述。
    constexpr uint64_t pos=9582678704ull;
    const auto& tree=pack::catalog().images.at(0);
    uint32_t header[12]{};
    if (!pack::read(tree,"bf2.ard",pos,header,sizeof header) ||
        header[0]!=0x31636278 || header[1]!=1 || header[2]!=3940352 ||
        header[3]!=1044958 || header[4]!=0x3386604b ||
        std::memcmp(header+5,"mnu001_titlebg.wilay",21)) return false;
    Bytes src(header[3]),raw(header[2]);
    mz_ulong len=raw.size();
    constexpr uint32_t desc[]={0x3c0000,4096,w,h,1,1,68,1,10001,0x4d49424c};
    if (!pack::read(tree,"bf2.ard",pos+sizeof header,src.data(),src.size()) ||
        mz_uncompress(raw.data(),&len,src.data(),src.size())!=MZ_OK || len!=raw.size() ||
        std::memcmp(raw.data(),"LAHD",4) ||
        std::memcmp(raw.data()+len-sizeof desc,desc,sizeof desc)) return false;
    tegra::TextureDesc texture{w,h,1,1,1,4,4,16,16};
    const auto layout=tegra::compute_layout(texture);
    Bytes blocks(w*h);
    if (!layout.valid || layout.tiled_size!=desc[0] || layout.linear_size!=blocks.size() ||
        !tegra::untile(texture,layout,raw.data()+4096,blocks.data())) return false;
    image.resize(w*h);
    for(unsigned y=0;y<h;y+=4) for(unsigned x=0;x<w;x+=4) {
        uint32_t pixel[16];
        decode(blocks.data()+y*w+x*4,pixel);
        for(unsigned j=0;j<4;j++) std::memcpy(&image[(y+j)*w+x],pixel+j*4,16);
    }
    return true;
}

// 避开标题图左右的透明边，保留主角和远景。图标只取双主角，背景不叠加版本字样。
Image crop(const Image& src,int dx,int dy,int left,int top,int width,int height) {
    Image out(dx*dy);
    for(int y=0;y<dy;y++) {
        const double v=top+(y+.5)*height/dy-.5;
        int j=int(v);
        for(int x=0;x<dx;x++) {
            double u=left+(x+.5)*width/dx-.5;
            int i=int(u);
            auto* p=&src[j*w+i];
            uint32_t c=0xff000000;
            for(unsigned s=0;s<24;s+=8) {
                auto row=[&](unsigned k) {
                    return ((p[k]>>s)&255)*(1-(u-i))+((p[k+1]>>s)&255)*(u-i);
                };
                c|=uint32_t(row(0)*(1-(v-j))+row(w)*(v-j)+.5)<<s;
            }
            out[y*dx+x]=c;
        }
    }
    return out;
}
bool save(const std::string& path,const void* bytes,size_t size) {
    auto tmp=path+".part-"+std::to_string(getpid());
    int fd=open(tmp.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
    if(fd<0) return false;
    size_t i=0;
    while(i<size) {
        ssize_t n=write(fd,static_cast<const uint8_t*>(bytes)+i,size-i);
        if(n<0 && errno==EINTR) continue;
        if(n<=0) break;
        i+=n;
    }
    bool ok=i==size && fsync(fd)==0;
    if(close(fd)==0 && ok && !std::rename(tmp.c_str(),path.c_str())) return true;
    unlink(tmp.c_str());
    return false;
}
struct Record {
    Id id;
    uint32_t schema,png_size,png_crc,dds_crc;
};
bool valid(const std::string& path,size_t size,uint32_t crc) {
    int fd=open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0) return false;
    struct stat s{};
    bool ok=!fstat(fd,&s) && S_ISREG(s.st_mode) && size_t(s.st_size)==size;
    uint32_t got=0;
    std::array<uint8_t,32768> buf;
    for(size_t i=0;ok && i<size;i+=buf.size()) {
        auto n=std::min(buf.size(),size-i);
        ok=pack::fetch(fd,i,buf.data(),n);
        if(ok) got=mz_crc32(got,buf.data(),n);
    }
    close(fd);
    return ok && got==crc;
}
}
bool ready(const std::string& dir,const Id& id) {
    Record r{};
    int fd=open((dir+"/art-v1.bin").c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0) return false;
    struct stat st{};
    bool ok=!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_size==sizeof r && pack::fetch(fd,0,&r,sizeof r);
    close(fd);
    return ok && r.schema==1 && r.id==id && r.png_size>32 && r.png_size<(2u<<20) &&
        valid(dir+"/icon0.png",r.png_size,r.png_crc) &&
        valid(dir+"/pic0.dds",dds_size,r.dds_crc) && valid(dir+"/pic1.dds",dds_size,r.dds_crc);
}
bool build(const std::string& dir,const Id& id,std::atomic<unsigned>& progress,const std::atomic<unsigned>& stop) {
    struct stat st{};
    if(stop || (mkdir(dir.c_str(),0700) && errno!=EEXIST) ||
       lstat(dir.c_str(),&st) || !S_ISDIR(st.st_mode)) return false;
    Image image;
    if(!read_art(image) || stop) return false;
    progress=1;
    auto icon=crop(image,512,512,350,240,1152,1152);
    size_t len=0;
    std::unique_ptr<void,decltype(&mz_free)> png(tdefl_write_image_to_png_file_in_memory(
        icon.data(),512,512,4,&len),mz_free);
    if(!png || !len || len>=2u<<20 || stop) return false;
    progress=2;
    auto bg=crop(image,3840,2160,272,264,2016,1134);
    Bytes dds(dds_size);
    uint32_t head[37]={0x20534444,124,0xa1007,2160,3840,3840*2160,1,1};
    head[19]=32; head[20]=4; head[21]=0x30315844; head[27]=0x1000;
    head[32]=98; head[33]=3; head[35]=1;
    std::memcpy(dds.data(),head,sizeof head);
    for(unsigned y=0;y<2160;y+=120) {
        if(stop || a2b_encode_bc7(3840,120,reinterpret_cast<uint8_t*>(bg.data()+y*3840),nullptr,
                dds.data()+148+y*3840,120*3840,nullptr)!=A2B_OK) return false;
        ++progress;
    }
    Record r{id,1,uint32_t(len),uint32_t(mz_crc32(0,static_cast<uint8_t*>(png.get()),len)),
             uint32_t(mz_crc32(0,dds.data(),dds.size()))};
    if(stop || !save(dir+"/icon0.png",png.get(),len) || !save(dir+"/pic0.dds",dds.data(),dds.size()) ||
       !save(dir+"/pic1.dds",dds.data(),dds.size()) || !save(dir+"/art-v1.bin",&r,sizeof r)) return false;
    progress=21;
    return ready(dir,id);
}
}
