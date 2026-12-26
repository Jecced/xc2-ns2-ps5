// SPDX-License-Identifier: GPL-3.0-or-later
// 仅从玩家自己的 3.0.1 归档读取包尾图标、标题和底图，输出到个人目录。
#include "home_icon.hpp"
#include "home_art.hpp"
#include "cache_lifecycle.hpp"
#include <cstdlib>
#include "package.hpp"
#include "tegra_tiling.h"
#include "astc2bc7.h"
#define MINIZ_NO_STDIO
#define MINIZ_NO_ARCHIVE_APIS
#define MINIZ_NO_ARCHIVE_WRITING_APIS
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include "miniz.h"
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_SIMD
#define STBI_MAX_DIMENSIONS 1024
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace xc::art {
namespace {
using Bytes=std::vector<uint8_t>;
using Image=std::vector<uint32_t>;
constexpr uint32_t schema=3;
struct Texture {
    uint64_t pos;
    const char* name;
    uint32_t packed,check,decoded,tiled,w,h;
};
constexpr Texture background{9582678704ull,"mnu001_titlebg.wilay",1044958,0x3386604b,3940352,3932160,2560,1440};
constexpr Texture title{9585081136ull,"mnu001_titlelogo_us.wilay",223817,0x7f340295,1564672,1556480,1520,680};
constexpr auto header=[] {
    std::array<uint32_t,37> head{0x20534444,124,0xa1007,height,width,width*height,1,1};
    head[19]=32; head[20]=4; head[21]=0x30315844; head[27]=0x1000;
    head[32]=98; head[33]=3; head[35]=1;
    return head;
}();
static_assert(sizeof header==dds_header_size);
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

// 3.0.1 的底图与标题距离很近。这段 Zstd 块可以不带前文独立解码，
// 首屏不需要先从头走到约 9.58 GB。偏移相对条目，与原包名字和目录无关。
// 其他压缩布局或未通过检验时，仍由正常读取器提供这两张图。
Bytes preview(const std::atomic<unsigned>& stop) {
    const auto& tree=pack::catalog().images.at(0);
    const auto it=tree.find("bf2.ard");
    if (it==tree.end() || it->second.tag!=0xa5d29cc43a37616dull ||
        it->second.size!=15100697168ull || it->second.stored!=13303556449ull) return {};
    constexpr pack::Segment section{8029799929ull,8058986474ull,9554370560ull};
    Bytes bytes(title.pos+48+title.packed-background.pos);
    if (!pack::read_section(it->second,section,background.pos,bytes.data(),bytes.size(),stop) ||
        mz_crc32(0,bytes.data(),bytes.size())!=0xa7ee3702u) return {};
    return bytes;
}

bool read_art(const Texture& tex,Image& image,const Bytes& section) {
    // 固定到增强版 3.0.1，完整核对记录名、压缩头、布局和纹理描述。
    const auto& [pos,name,packed,check,decoded,tiled,w,h]=tex;
    const auto& tree=pack::catalog().images.at(0);
    auto read=[&](uint64_t at,void* dst,size_t n) {
        if(section.empty()) return pack::read(tree,"bf2.ard",at,dst,n);
        if(at<background.pos || at-background.pos>section.size() ||
           n>section.size()-(at-background.pos)) return false;
        std::memcpy(dst,section.data()+(at-background.pos),n);
        return true;
    };
    uint32_t header[12]{};
    if (!read(pos,header,sizeof header) ||
        header[0]!=0x31636278 || header[1]!=1 || header[2]!=decoded ||
        header[3]!=packed || header[4]!=check || std::strlen(name)>=28 ||
        std::memcmp(header+5,name,std::strlen(name)+1)) return false;
    Bytes src(header[3]),raw(header[2]);
    mz_ulong len=raw.size();
    const uint32_t desc[]={tiled,4096,w,h,1,1,68,1,10001,0x4d49424c};
    if (!read(pos+sizeof header,src.data(),src.size()) ||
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

// 在预乘透明度后进行双线性缩放，颜色通道顺序为 RGBA。
Image resize(const Image& src,int w,int h,int dx,int dy) {
    Image out(dx*dy);
    for(int y=0;y<dy;y++) {
        const double v=std::clamp((y+.5)*h/dy-.5,0.,h-1.);
        const int j=int(v),next=std::min(j+1,h-1);
        for(int x=0;x<dx;x++) {
            const double u=std::clamp((x+.5)*w/dx-.5,0.,w-1.);
            const int i=int(u),right=std::min(i+1,w-1);
            const uint32_t p[]={src[j*w+i],src[j*w+right],src[next*w+i],src[next*w+right]};
            const double a=u-i,b=v-j;
            double weights[]={(1-a)*(1-b),a*(1-b),(1-a)*b,a*b};
            double alpha=0;
            for(int k=0;k<4;k++) alpha+=weights[k]*=p[k]>>24;
            if(alpha<.5) continue;
            uint32_t c=uint32_t(alpha+.5)<<24;
            for(unsigned s=0;s<24;s+=8) {
                double n=0;
                for(int k=0;k<4;k++) n+=weights[k]*((p[k]>>s)&255);
                c|=uint32_t(n/alpha+.5)<<s;
            }
            out[y*dx+x]=c;
        }
    }
    return out;
}

Image official_icon() {
    Bytes metadata;
    if(!pack::read_metadata(metadata)) return {};
    auto bytes=icon_jpeg(metadata);
    int w=0,h=0,n=0;
    if(bytes.empty() || !stbi_info_from_memory(bytes.data(),int(bytes.size()),&w,&h,&n) ||
       w!=h || w<128 || w>1024 || n!=3) return {};
    std::unique_ptr<stbi_uc,decltype(&stbi_image_free)> rgba(
        stbi_load_from_memory(bytes.data(),int(bytes.size()),&w,&h,&n,4),stbi_image_free);
    if(!rgba || w!=h || w<128 || w>1024) return {};
    Image image(w*h);
    std::memcpy(image.data(),rgba.get(),w*h*4);
    return resize(image,w,h,512,512);
}

void blend(uint32_t& dst,uint32_t src,unsigned alpha) {
    if(!alpha) return;
    uint32_t c=0xff000000;
    for(unsigned s=0;s<24;s+=8) {
        const auto v=((dst>>s)&255)*(255-alpha)+((src>>s)&255)*alpha;
        c|=((v+127)/255)<<s;
    }
    dst=c;
}

void add_logo(Image& bg,const Image& logo) {
    // PS5 桌面的游戏栏占用上方四分之一。标题保持纹理原尺寸，和读条共用一张封面。
    constexpr int x0=2004,y0=540,lw=title.w,lh=title.h,pad=78,sw=lw+pad*2,sh=lh+pad*2;
    static_assert(x0>=1920 && x0+lw<=3648 && y0>=540 && y0+lh+pad+15<=1440);
    static_assert(x0>=pad && y0>=pad && x0+lw+pad<=3840 && y0+lh+pad+15<=2160);
    const Image& label=logo;
    Bytes shadow(sw*sh),tmp(sw*sh);
    for(int y=0;y<lh;++y) for(int x=0;x<lw;++x)
        shadow[(y+pad)*sw+x+pad]=label[y*lw+x]>>24;
    auto blur=[](const Bytes& in,Bytes& out,int start,int stride,int n) {
        constexpr int r=25;
        int sum=0;
        for(int i=-r;i<n;i++) {
            if(i+r<n) sum+=in[start+(i+r)*stride];
            if(i>r) sum-=in[start+(i-r-1)*stride];
            if(i>=0) out[start+i*stride]=uint8_t((sum+r)/(2*r+1));
        }
    };
    for(int pass=0;pass<3;++pass) {
        for(int y=0;y<sh;y++) blur(shadow,tmp,y*sw,1,sw);
        for(int x=0;x<sw;x++) blur(tmp,shadow,x,sw,sh);
    }
    for(int y=0;y<sh;++y) for(int x=0;x<sw;++x)
        blend(bg[(y0+15-pad+y)*3840+x0-pad+x],0x442610,shadow[y*sw+x]*3/5);
    for(int y=0;y<lh;++y) for(int x=0;x<lw;++x) {
        const auto c=label[y*lw+x];
        blend(bg[(y0+y)*3840+x0+x],c,c>>24);
    }
}

// 避开标题图左右的透明边，保留主角和远景。
Image crop(const Image& src,int dx,int dy,int left,int top,int width,int height) {
    constexpr int w=background.w;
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
    auto tmp=path+".part.XXXXXX";
    int fd=mkstemp(tmp.data());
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
bool valid(const std::string& path,size_t size,uint32_t crc,Bytes* cover=nullptr) {
    int fd=open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0) return false;
    struct stat s{};
    bool ok=!fstat(fd,&s) && S_ISREG(s.st_mode) && size_t(s.st_size)==size;
    uint32_t got=0;
    if(ok && cover) {
        try { cover->resize(size); }
        catch(...) { cover=nullptr; }
    }
    std::array<uint8_t,32768> buf;
    for(size_t i=0;ok && i<size;i+=buf.size()) {
        auto n=std::min(buf.size(),size-i);
        auto* dst=cover ? cover->data()+i : buf.data();
        ok=pack::fetch(fd,i,dst,n);
        if(ok && !i && size==dds_size) ok=!std::memcmp(dst,header.data(),dds_header_size);
        if(ok) got=mz_crc32(got,dst,n);
    }
    close(fd);
    return ok && got==crc;
}
}
bool ready(const std::string& dir,const Id& id,Bytes* cover) {
    if(cover) cover->clear();
    if(!cache::Directory(dir)) return false;
    Record r{};
    int fd=open((dir+"/art-v1.bin").c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0) return false;
    struct stat st{};
    bool ok=!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_size==sizeof r && pack::fetch(fd,0,&r,sizeof r);
    close(fd);
    ok=ok && r.schema==schema && r.id==id && r.png_size>32 && r.png_size<(2u<<20) &&
        valid(dir+"/icon0.png",r.png_size,r.png_crc) &&
        valid(dir+"/pic1.dds",dds_size,r.dds_crc) && valid(dir+"/pic0.dds",dds_size,r.dds_crc,cover);
    if(!ok && cover) Bytes().swap(*cover);
    if(ok) cache::discard_temporary(dir,[](std::string_view name) {
        return name=="icon0.png" || name=="pic0.dds" || name=="pic1.dds" || name=="art-v1.bin";
    });
    return ok;
}
bool build(const std::string& dir,const Id& id,std::atomic<unsigned>& progress,
           const std::atomic<unsigned>& stop,Bytes* cover) {
    struct stat st{};
    if(stop || (mkdir(dir.c_str(),0700) && errno!=EEXIST) ||
       lstat(dir.c_str(),&st) || !S_ISDIR(st.st_mode) || !cache::Directory(dir)) return false;
    Bytes section;
    try { section=preview(stop); } catch(const std::bad_alloc&) {}
    Image image;
    if(stop || !read_art(background,image,section) || stop) return false;
    progress=1;
    auto icon=official_icon();
    if(icon.empty()) icon=crop(image,512,512,350,240,1152,1152);
    size_t len=0;
    std::unique_ptr<void,decltype(&mz_free)> png(tdefl_write_image_to_png_file_in_memory(
        icon.data(),512,512,4,&len),mz_free);
    if(!png || !len || len>=2u<<20 || stop) return false;
    progress=2;
    auto bg=crop(image,3840,2160,272,264,2016,1134);
    Image().swap(image);
    {
        Image logo;
        if(!read_art(title,logo,section) || stop) return false;
        Bytes().swap(section);
        add_logo(bg,logo);
    }
    Bytes dds(dds_size);
    std::memcpy(dds.data(),header.data(),dds_header_size);
    for(unsigned y=0;y<2160;y+=120) {
        if(stop || a2b_encode_bc7(3840,120,reinterpret_cast<uint8_t*>(bg.data()+y*3840),nullptr,
                dds.data()+dds_header_size+y*3840,120*3840,nullptr)!=A2B_OK) return false;
        ++progress;
    }
    Record r{id,schema,uint32_t(len),uint32_t(mz_crc32(0,static_cast<uint8_t*>(png.get()),len)),
             uint32_t(mz_crc32(0,dds.data(),dds.size()))};
    if(stop || !save(dir+"/icon0.png",png.get(),len) || !save(dir+"/pic0.dds",dds.data(),dds.size()) ||
       !save(dir+"/pic1.dds",dds.data(),dds.size()) || !save(dir+"/art-v1.bin",&r,sizeof r)) return false;
    progress=21;
    return ready(dir,id,cover);
}

// 只操作带有打包标记的新安装。没有标记的旧版、自定义素材和其他标题不参与。
// 标记会在系统接受重新登记后改名。中断后可从生成缓存补齐，不把写盘等同于登记。
Result install(const std::string& sys,const std::string& src,const Id& id,Register reg) {
    auto pending=sys+"/xc2-art.pending";
    struct stat s{};
    if(lstat(sys.c_str(),&s) || !S_ISDIR(s.st_mode)) return Result::unavailable;
    struct Marker { char magic[8]; uint32_t meta_size,meta_crc,icon_size,icon_crc; } m{};
    auto load=[](const std::string& path,void* data,size_t n) {
        int f=open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
        if(f<0) return false;
        struct stat st{};
        auto ok=!fstat(f,&st) && S_ISREG(st.st_mode) && size_t(st.st_size)==n && pack::fetch(f,0,data,n);
        close(f);
        return ok;
    };
    if(lstat(pending.c_str(),&s)) return errno==ENOENT?Result::unmanaged:Result::unavailable;
    Record r{};
    if(!load(pending,&m,sizeof m) || std::memcmp(m.magic,"XC2HOME1",8) ||
       m.meta_size==0 || m.meta_size>65536 || m.icon_size==0 || m.icon_size>(2u<<20) ||
       !valid(sys+"/param.json",m.meta_size,m.meta_crc) || !reg ||
       !load(src+"/art-v1.bin",&r,sizeof r) || !ready(src,id)) return Result::invalid;
    const char* names[]={"/pic0.dds","/pic1.dds","/icon0.png"};
    const uint32_t sizes[]={dds_size,dds_size,r.png_size},checks[]={r.dds_crc,r.dds_crc,r.png_crc};
    bool replace[3]{};
    for(int i=0;i<3;i++) {
        const auto target=sys+names[i];
        if(valid(target,sizes[i],checks[i])) continue;
        bool missing=lstat(target.c_str(),&s)!=0 && errno==ENOENT;
        if(i==2?!valid(target,m.icon_size,m.icon_crc):!missing) return Result::custom;
        replace[i]=true;
    }
    for(int i=0;i<3;i++) if(replace[i]) {
        Bytes data(sizes[i]);
        if(!load(src+names[i],data.data(),data.size()) ||
           mz_crc32(0,data.data(),data.size())!=checks[i] ||
           !save(sys+names[i],data.data(),data.size()) ||
           !valid(sys+names[i],sizes[i],checks[i])) return Result::unavailable;
    }
    if(reg()!=0) return Result::declined;
    if(std::rename(pending.c_str(),(sys+"/xc2-art.done").c_str())) return Result::unavailable;
    return Result::registered;
}
}
