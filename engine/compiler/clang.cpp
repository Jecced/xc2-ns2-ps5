// SPDX-License-Identifier: GPL-3.0-or-later
// 参考 Savage Wind ps5-v0.2.1 的进程内编译。输入仅限本程序生成的无外部包含 C 源码。
#include "clang.hpp"
#include <clang/CodeGen/CodeGenAction.h>
#include <clang/Frontend/CompilerInstance.h>
#include <clang/Frontend/TextDiagnosticPrinter.h>
#include <clang/Lex/PreprocessorOptions.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/VirtualFileSystem.h>
#include <mutex>

namespace xc::compiler {
static bool compile_unit(const std::string& code,std::vector<char>& out,std::string& why,bool cpp,Codegen mode=Codegen::standard) {
    out.clear();
    why.clear();
    if (code.empty() || code.size()>32*1024*1024 || code.find('\0')!=code.npos) {
        why="invalid unit";
        return false;
    }
    static std::once_flag initialized;
    std::call_once(initialized, [] {
        LLVMInitializeX86TargetInfo();
        LLVMInitializeX86Target();
        LLVMInitializeX86TargetMC();
        LLVMInitializeX86AsmPrinter();
        LLVMInitializeX86AsmParser();
    });
    llvm::raw_string_ostream diagnostics(why);
    clang::CompilerInstance cc;
    cc.createDiagnostics(new clang::TextDiagnosticPrinter(diagnostics, new clang::DiagnosticOptions()));
    auto opts=std::make_shared<clang::CompilerInvocation>();
    std::vector<const char*> args={"-triple","x86_64-sie-ps5","-emit-obj","-target-cpu","x86-64-v3",
        "-mrelocation-model","pic","-pic-level","2","-ffunction-sections","-fdata-sections",
        "-fno-plt","-funwind-tables=2","-femulated-tls","-fvisibility=hidden",
        "-fdenormal-fp-math=ieee","-fgnuc-version=4.2.1","-fdeclspec",cpp?"-std=c++20":"-std=gnu11",
        mode==Codegen::optimized?"-O2":"-O1","-Wno-unused-label","-ferror-limit","5","-x",cpp?"c++":"c",cpp?"/xc/unit.cpp":"/xc/unit.c"};
    // 来宾整数加减乘按位宽回绕，避免优化器将跨越有符号边界的路径当作不可达。
    if(cpp) args.push_back("-fwrapv");
    if (!clang::CompilerInvocation::CreateFromArgs(*opts,args,cc.getDiagnostics())) return false;
    opts->getFrontendOpts().DisableFree=false;
    opts->getCodeGenOpts().DisableFree=false;
    cc.setInvocation(opts);
    auto fs=llvm::makeIntrusiveRefCnt<llvm::vfs::InMemoryFileSystem>();
    if (!fs->addFile(cpp?"/xc/unit.cpp":"/xc/unit.c",0,llvm::MemoryBuffer::getMemBufferCopy(code))) return false;
    cc.createFileManager(fs);
    llvm::SmallVector<char,0> bytes;
    cc.setOutputStream(std::make_unique<llvm::raw_svector_ostream>(bytes));
    clang::EmitObjAction action;
    if (!cc.ExecuteAction(action) || bytes.size()<64 ||
        std::memcmp(bytes.data(),"\x7f" "ELF\x02\x01",6) ||
        bytes[16]!=1 || bytes[17]!=0 || bytes[18]!=62 || bytes[19]!=0) return false;
    out.assign(bytes.begin(),bytes.end());
    return true;
}
bool object(const std::string& code,std::vector<char>& out,std::string& why) {
    return compile_unit(code,out,why,false);
}
bool object_cpp20(const std::string& code,std::vector<char>& out,std::string& why) {
    return compile_unit(code,out,why,true);
}
}

#include <llvm/Support/SHA256.h>
#include <llvm/Config/llvm-config.h>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
namespace xc::compiler {
std::array<uint8_t,32> source_digest(std::span<const uint8_t> data) {
    llvm::SHA256 h;
    h.update(llvm::StringRef(reinterpret_cast<const char*>(data.data()),data.size()));
    return h.final();
}
namespace {
using Hash=std::array<uint8_t,32>;
struct Header { Hash source,content; };
static_assert(sizeof(Header)==64);
Hash digest(const std::vector<char>& out) {
    llvm::SHA256 h;
    h.update(llvm::StringRef(out.data(),out.size()));
    return h.final();
}
bool load(const std::string& path,const Hash& key,std::vector<char>& out) {
    const int fd=open(path.c_str(),O_RDONLY|O_NOFOLLOW);
    if(fd<0) return false;
    struct Close {int fd;~Close(){close(fd);}} guard{fd};
    struct stat s{};
    if(fstat(fd,&s) || !S_ISREG(s.st_mode) || s.st_size<128 || s.st_size>64*1024*1024) return false;
    Header header;
    if(read(fd,&header,sizeof header)!=sizeof header || header.source!=key) return false;
    out.resize(size_t(s.st_size)-sizeof header);
    for(size_t n=0;n<out.size();) {
        auto count=read(fd,out.data()+n,out.size()-n);
        if(count<=0) return false;
        n+=count;
    }
    return !std::memcmp(out.data(),"\x7f" "ELF\x02\x01",6) &&
        out[16]==1 && !out[17] && out[18]==62 && !out[19] && header.content==digest(out);
}
}
static bool cached_unit(const std::string& path,const std::string& code,std::vector<char>& out,std::string& why,bool& hit,bool cpp,bool fresh=false,Codegen mode=Codegen::standard) {
    hit=false;
    why.clear();
    out.clear();
    llvm::SHA256 h;
    h.update(llvm::StringRef(cpp?"xc2-trial-x64-ps5-cpp20-v2-wrap-" LLVM_VERSION_STRING:
                                  "xc2-trial-x64-ps5-v1-" LLVM_VERSION_STRING));
    // 标准档沿用原键，只让真正切换了优化等级的对象失效。
    if(mode==Codegen::optimized) h.update(llvm::StringRef("opt2-v1:"));
    h.update(llvm::StringRef(code));
    const auto key=h.final();
    if(!fresh && load(path,key,out)) {hit=true; return true;}
    if(!compile_unit(code,out,why,cpp,mode)) return false;
    const Header head{key,digest(out)};
    std::string tmp=path+".part.XXXXXX";
    int fd=mkstemp(tmp.data());
    if(fd<0) {why="temporary object";return false;}
    FILE* f=fdopen(fd,"wb");
    if(!f) {close(fd);unlink(tmp.c_str());why="object stream";return false;}
    bool ok=std::fwrite(&head,1,sizeof head,f)==sizeof head &&
            std::fwrite(out.data(),1,out.size(),f)==out.size() && !std::fflush(f) && !fsync(fd);
    if(std::fclose(f) || !ok || std::rename(tmp.c_str(),path.c_str())) {
        unlink(tmp.c_str());
        why="commit object";return false;
    }
    return true;
}
bool cached(const std::string& path,const std::string& code,std::vector<char>& out,std::string& why,bool& hit) {
    return cached_unit(path,code,out,why,hit,false);
}
bool cached_cpp20(const std::string& path,const std::string& code,std::vector<char>& out,std::string& why,bool& hit,Codegen mode) {
    return cached_unit(path,code,out,why,hit,true,false,mode);
}
bool fresh_cpp20(const std::string& path,const std::string& code,std::vector<char>& out,std::string& why,Codegen mode) {
    bool hit=false;
    return cached_unit(path,code,out,why,hit,true,true,mode);
}
}
